"""Camera autopilot, part 2: drives the car along the traced track.

The car has no wheel sensors, so nothing it does is exact; the phone camera
closes the loop instead. Per straight of the track:

    1. line up    pivot on the spot (left wheels one way, right wheels the other)
                  in short pulses until the heading is within ALIGN_TOL_DEG.
                  It learns how many degrees one millisecond of pivot gives.
    2. drive      stream MOVE commands (~12 per second) that steer towards a
                  point LOOKAHEAD_CM ahead on the tape (pure pursuit), slowing
                  down before the corner. It stops early by the distance the car
                  covers during the camera delay, and learns how far it coasts.
    3. check      after stopping, look again: too short -> a small creep forward.
    then the next straight starts with the turn (step 1 again). The last
    straight drives on until the car's limit switch hits the GAME OVER box and
    the car reports WON.

Every MOVE runs for at most MOVE_MS, so if the laptop, the phone or the WiFi
goes quiet the car stops by itself. "stop" (voice), the button, or a lost car
marker / camera also stop it.
"""
import math
import secrets
import threading
import time
from collections import deque

import numpy as np

import camera

# ---- driving (calibrate on the real car; can be changed live: type "ap <name> <value>")
TUNE = {
    "cruise": 36,          # % both sides on a straight (the voice game uses 33)
    "approach": 30,        # % in the last APPROACH_CM before a corner
    "approach_cm": 20,
    "lookahead_cm": 15,    # pure pursuit: aim this far ahead on the tape
    "steer_gain": 0.8,     # % wheel difference per degree of heading error
    "steer_max": 16,       # %
    "pivot": 70,           # % for a pivot turn (one side backwards)
    "pivot_fine": 60,      # % for small heading fixes
    "align_tol_deg": 3.5,
    "corner_tol_cm": 2.0,
    "latency_s": 0.15,     # phone picture -> laptop -> car: how old a pose is when it acts
}
MOVE_MS = 300              # each MOVE runs this long unless a newer one replaces it (car caps at 500)
MOVE_MAX_MS = 500          # = MOVE_MAX_MS in include/config.h
SEND_EVERY_S = 0.07
SETTLE_S = 0.30            # after stopping: let the car (and the picture) settle before measuring
LOST_S = 0.40              # no fresh car pose this long while driving: stop and wait
END_OVERRUN_CM = 15        # last straight: this far past the end without WON = give up
RUN_TIMEOUT_S = 180


def log(msg):
    print(f"[autopilot] {msg}", flush=True)


def deg(a):
    return math.degrees(a)


def clamp(v, lo, hi):
    return max(lo, min(hi, v))


class _Stop(Exception):
    """End of the run: reason in args[0]."""


class _Won(Exception):
    pass


class Autopilot:
    """One run at a time, in its own thread. link needs: state, link_up,
    send_unreliable(msg), send_reliable(msg)."""

    def __init__(self, vision, link, stats=None):
        self.vision = vision
        self.link = link
        self.stats = stats
        self.lock = threading.Lock()
        self.thread = None
        self.cancel_evt = threading.Event()
        self.cancel_reason = ""
        self.learn = {"pivot_rate": 0.22, "pivot_rate_fine": 0.12, "stop_lead": 2.0, "creep_speed": 15.0}
        self.status = {"phase": "off", "step": "", "msg": "Say “autopilot” when the track is found."}
        self.trail = deque(maxlen=600)
        self.t_start = 0.0
        self.t_still = 0.0
        self.last_send = 0.0

    # ---- control from outside
    @property
    def running(self):
        return self.thread is not None and self.thread.is_alive()

    def start(self):
        """Returns (ok, message)."""
        if self.running:
            return False, "the autopilot is already driving"
        if self.link is None:
            return False, "no car (offline mode)"
        if not self.link.link_up:
            return False, "the car isn't connected"
        state = self.link.state
        if state in ("INERT", "LISTEN"):
            return False, "press the button and say “go car” first"
        if state == "WON":
            return False, "this game is over: press the button for a new one"
        if state in ("FORWARD", "TURNING"):     # take over from a voice command
            self.link.send_reliable("CMD stop 100")
            end = time.monotonic() + 1.5
            while self.link.state != "IDLE" and time.monotonic() < end:
                time.sleep(0.05)
            if self.link.state != "IDLE":
                return False, "couldn't stop the car"
        snap = self.vision.snapshot()
        if not snap["board"]:
            return False, "the camera can't see the board markers"
        if not snap["car"] or not snap["car"]["fresh"]:
            return False, "the camera can't see the car marker"
        if not snap["track"]:
            ok, msg = self.vision.detect_track()
            if not ok:
                return False, msg
        self.cancel_evt.clear()
        self.cancel_reason = ""
        self.trail.clear()
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()
        return True, "autopilot engaged"

    def cancel(self, reason):
        if self.running:
            self.cancel_reason = reason
            self.cancel_evt.set()
            self._halt()

    def snapshot(self):
        with self.lock:
            s = dict(self.status)
            s["running"] = self.running
            s["learn"] = {k: round(v, 3) for k, v in self.learn.items()}
            s["tune"] = dict(TUNE)
            s["trail"] = [[round(x, 1), round(y, 1)] for x, y in self.trail]
            if self.running:
                s["elapsed"] = round(time.monotonic() - self.t_start, 1)
            return s

    def short_status(self):
        with self.lock:
            return {"running": self.running, "phase": self.status["phase"], "step": self.status["step"],
                    "msg": self.status["msg"]}

    def set_tune(self, name, value):
        if name not in TUNE:
            return False, "settings: " + ", ".join(TUNE)
        TUNE[name] = type(TUNE[name])(value)
        return True, f"{name} = {TUNE[name]}"

    # ---- helpers
    def _set(self, **kw):
        with self.lock:
            self.status.update(kw)

    def _move(self, left, right, ms):
        left, right = int(round(clamp(left, -100, 100))), int(round(clamp(right, -100, 100)))
        self.link.send_unreliable(f"MOVE {left} {right} {int(clamp(ms, 0, MOVE_MAX_MS))}")
        self.last_send = time.monotonic()

    def _halt(self):
        for _ in range(2):      # unacknowledged: say it twice
            self.link.send_unreliable("MOVE 0 0 0")
        self.t_still = time.monotonic()

    def _check(self):
        if self.cancel_evt.is_set():
            raise _Stop(self.cancel_reason or "stopped")
        state = self.link.state
        if state == "WON":
            raise _Won()
        if state in ("INERT", "LISTEN"):
            raise _Stop("the button was pressed")
        if state in ("FORWARD", "TURNING"):
            raise _Stop("a voice command took over")
        if not self.link.link_up:
            raise _Stop("lost the WiFi link to the car")
        if time.monotonic() - self.t_start > RUN_TIMEOUT_S:
            raise _Stop("took too long")

    def _sleep(self, s):
        end = time.monotonic() + s
        while True:
            self._check()
            left = end - time.monotonic()
            if left <= 0:
                return
            self.cancel_evt.wait(min(left, 0.05))

    def _pose_after(self, t, moving):
        """Next car pose newer than t. If none comes for LOST_S: stop the car and
        wait for the camera (the run goes on when it sees the car again)."""
        p = self.vision.wait_pose(t, LOST_S)
        if p is None:
            if moving:
                self._halt()
            prev = self.status.get("phase")
            self._set(phase="lost", msg="Can't see the car marker: car stopped, waiting for the camera…")
            log("lost the car in the picture, waiting")
            while p is None:
                self._check()
                p = self.vision.wait_pose(t, 0.2)
            self._set(phase=prev, msg="")
            log("car back in view")
            if moving:
                raise _Resume()
        self.trail.append((p["x"], p["y"]))
        return p

    def _settled_pose(self):
        """Average of two poses taken after the car came to rest."""
        ready = self.t_still + SETTLE_S
        self._sleep(max(0.0, ready - time.monotonic()))
        a = self._pose_after(ready + TUNE["latency_s"] * 0.5, moving=False)
        b = self._pose_after(a["t"], moving=False)
        th = math.atan2(math.sin(a["th"]) + math.sin(b["th"]), math.cos(a["th"]) + math.cos(b["th"]))
        return {"x": (a["x"] + b["x"]) / 2, "y": (a["y"] + b["y"]) / 2, "th": th, "t": b["t"]}

    # ---- the run
    def _run(self):
        self.t_start = time.monotonic()
        self.t_still = 0.0
        route = [np.array(p, float) for p in self.vision.track]
        segs = list(zip(route, route[1:]))
        n_turns = len(segs) - 1
        if self.stats:
            self.stats.autopilot_run()
        self._set(phase="plan", step="Planning", msg=f"{len(segs)} straights, {n_turns} turns", result="",
                  seg=0, segs=len(segs), s_rem=None, lat=None, err_deg=None)
        log(f"engaged: {len(segs)} straights, {n_turns} turns")
        try:
            p = self._pose_after(0.0, moving=False)
            i = self._nearest_segment(segs, p)
            first = i
            while i < len(segs):
                a, b = segs[i]
                heading = self._seg_heading((a, b))
                if i == first:
                    label = "Lining up"
                else:
                    turn = deg(math.atan2(math.sin(heading - self._seg_heading(segs[i - 1])),
                                          math.cos(heading - self._seg_heading(segs[i - 1]))))
                    label = f"Turn {i}/{n_turns}: {'right' if turn > 0 else 'left'}"
                self._set(seg=i)
                self._align(heading, label)
                while True:
                    try:
                        self._follow(i, a, b, last=i == len(segs) - 1, n=len(segs))
                        break
                    except _Resume:
                        self._align(heading, "Lining up again")
                i += 1
            raise _Stop("the track ended without the limit switch")
        except _Won:
            t = time.monotonic() - self.t_start
            self._set(phase="won", step="Finished", msg=f"Hit the GAME OVER switch in {t:.1f} s", result="won")
            log(f"WON in {t:.1f} s")
        except _Stop as e:
            self._halt()
            self._set(phase="stopped", step="Stopped", msg=str(e.args[0]), result="stopped")
            log(f"stopped: {e.args[0]}")
        except Exception as e:   # never leave the car driving on a bug
            self._halt()
            self._set(phase="stopped", step="Error", msg=f"error: {e}", result="error")
            log(f"error: {e!r}")
            raise

    @staticmethod
    def _seg_heading(seg):
        a, b = seg
        return math.atan2(b[1] - a[1], b[0] - a[0])

    @staticmethod
    def _nearest_segment(segs, p):
        """The straight the car is on (closest to it), so a run can start mid-track."""
        q = np.array([p["x"], p["y"]])
        best, best_d = 0, float("inf")
        for k, (a, b) in enumerate(segs):
            ab = b - a
            s = clamp(float((q - a) @ ab / (ab @ ab)), 0.0, 1.0)
            d = float(np.linalg.norm(a + ab * s - q))
            if s >= 0.98 and k + 1 < len(segs):
                d += 3.0         # at a corner: prefer the next straight
            if d < best_d:
                best, best_d = k, d
        return best

    def _align(self, goal, label):
        p = self._settled_pose()
        for _ in range(10):
            err = deg(math.atan2(math.sin(goal - p["th"]), math.cos(goal - p["th"])))
            self._set(phase="turn", step=label, err_deg=round(err, 1),
                      msg=f"heading off by {err:+.1f}°")
            if abs(err) <= TUNE["align_tol_deg"]:
                return
            fine = abs(err) < 20
            key = "pivot_rate_fine" if fine else "pivot_rate"
            ms = clamp(abs(err) / self.learn[key], 30, MOVE_MAX_MS)
            pct = TUNE["pivot_fine"] if fine else TUNE["pivot"]
            sgn = 1 if err > 0 else -1          # + = clockwise = right: left wheels forward
            self._move(sgn * pct, -sgn * pct, ms)
            self._sleep(ms / 1000)
            self.t_still = time.monotonic()
            p2 = self._settled_pose()
            done = deg(math.atan2(math.sin(p2["th"] - p["th"]), math.cos(p2["th"] - p["th"]))) * sgn
            if done > 1.0:
                self.learn[key] = clamp(0.5 * self.learn[key] + 0.5 * done / ms, 0.02, 2.0)
            p = p2
        log(f"{label}: heading still off after 10 tries, going on")

    def _follow(self, i, a, b, last, n):
        ab = b - a
        length = float(np.linalg.norm(ab))
        u = ab / length
        creeps = 0
        t_last = 0.0
        label = "Final straight → GAME OVER" if last else f"Straight {i + 1}/{n}"
        self._set(phase="drive", step=label, msg="")
        while True:
            self._check()
            p = self._pose_after(t_last, moving=True)
            t_last = p["t"]
            ahead = TUNE["latency_s"] + (time.monotonic() - p["t"])
            q = np.array([p["x"] + p["vx"] * ahead, p["y"] + p["vy"] * ahead])
            th = p["th"] + p["w"] * ahead
            rel = q - a
            s = float(rel @ u)
            s_rem = length - s
            lat = float(u[0] * rel[1] - u[1] * rel[0])       # + = right of the tape's middle
            speed = math.hypot(p["vx"], p["vy"])
            self._set(s_rem=round(s_rem, 1), lat=round(lat, 1), speed=round(speed, 1),
                      target=[round(float(v), 1) for v in (b if not last else a + u * (length + 10))])

            if last:
                if s_rem < -END_OVERRUN_CM:
                    self._halt()
                    raise _Stop("drove past the end of the tape but the limit switch didn't click")
            elif s_rem <= self.learn["stop_lead"]:
                self._halt()
                p = self._settled_pose()
                s_final = length - float((np.array([p["x"], p["y"]]) - a) @ u)
                if creeps == 0:      # learn how far it coasts after a stop
                    self.learn["stop_lead"] = clamp(self.learn["stop_lead"] - 0.5 * s_final, -4.0, 15.0)
                if s_final > TUNE["corner_tol_cm"] and creeps < 3:
                    creeps += 1
                    self._set(phase="drive", step=label, msg=f"{s_final:.1f} cm short: creeping")
                    ms = clamp(s_final / self.learn["creep_speed"] * 1000, 60, 400)
                    self._move(TUNE["approach"], TUNE["approach"], ms)
                    self._sleep(ms / 1000)
                    self.t_still = time.monotonic()
                    p2 = self._settled_pose()
                    moved = float((np.array([p2["x"], p2["y"]]) - np.array([p["x"], p["y"]])) @ u)
                    if moved > 0.3:
                        self.learn["creep_speed"] = clamp(0.5 * self.learn["creep_speed"] + 0.5 * moved / (ms / 1000), 3, 60)
                    t_last = p2["t"]
                    if length - float((np.array([p2["x"], p2["y"]]) - a) @ u) <= TUNE["corner_tol_cm"]:
                        return
                    continue
                return

            near = not last and s_rem < TUNE["approach_cm"]
            base = TUNE["approach"] if near else TUNE["cruise"]
            target = a + u * (clamp(s, 0.0, length if not last else length + 50) + TUNE["lookahead_cm"])
            want = math.atan2(target[1] - q[1], target[0] - q[0])
            err = deg(math.atan2(math.sin(want - th), math.cos(want - th)))
            steer = clamp(TUNE["steer_gain"] * err, -TUNE["steer_max"], TUNE["steer_max"])
            # outer wheels speed up more than inner ones slow down: low duty can stall a TT motor
            left = base + (0.6 * steer if steer > 0 else 0.4 * steer)
            right = base - (0.4 * steer if steer > 0 else 0.6 * steer)
            self._move(left, right, MOVE_MS)
            self._set(err_deg=round(err, 1))


class _Resume(Exception):
    """The car was lost and found again while driving: line up again, then go on."""


class CameraAutopilot:
    """Everything voice_bridge needs: vision + phone server + autopilot + QR code."""

    def __init__(self, link, port, ips_func, stats=None):
        self.vision = camera.Vision()
        self.ap = Autopilot(self.vision, link, stats)
        self.link = link
        self.port = port
        self.ips_func = ips_func
        self.key = secrets.token_urlsafe(6)
        self._qr = ("", "")
        self.last_action = {"msg": "", "t": 0.0}
        self.phone = camera.PhoneServer(self.vision, port, self.key, ips_func(), self.action, self.ap.short_status)

    def laptop_ip(self):
        ips = self.ips_func()
        car = self.link.addr[0] if self.link is not None and self.link.addr else ""
        same = [ip for ip in ips if car and ip.rsplit(".", 1)[0] == car.rsplit(".", 1)[0]]
        hotspot = [ip for ip in ips if ip.startswith("172.20.10.")]
        return (same or hotspot or ips or ["127.0.0.1"])[0]

    def url(self):
        return f"https://{self.laptop_ip()}:{self.port}/?k={self.key}"

    def qr(self):
        url = self.url()
        if self._qr[0] != url:
            self._qr = (url, camera.qr_svg(url))
        return self._qr[1]

    def action(self, name):
        """From the phone, the laptop page, voice or the keyboard."""
        if name == "autopilot":
            ok, msg = self.ap.start()
        elif name == "stop":
            self.ap.cancel("stopped by the player")
            ok, msg = True, "stopped"
        elif name == "rescan":
            if self.ap.running:
                ok, msg = False, "not while driving"
            else:
                ok, msg = self.vision.detect_track()
        else:
            ok, msg = False, "unknown action"
        self.last_action = {"msg": msg, "ok": ok, "t": time.monotonic()}
        log(msg)
        return ok, msg

    def snapshot(self):
        snap = self.vision.snapshot()
        snap["ap"] = self.ap.snapshot()
        snap["url"] = self.url()
        snap["last_action"] = (self.last_action if time.monotonic() - self.last_action["t"] < 6 else None)
        return snap
