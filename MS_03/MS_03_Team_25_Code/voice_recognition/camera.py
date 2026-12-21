"""Camera autopilot, part 1: the phone camera and what it sees.

Saying "camera" opens a laptop page with a QR code. Any phone on the hotspot
scans it and opens https://<laptop>:8766/ (a web page, nothing to install).
The page streams the phone's camera to this laptop as JPEG frames, and OpenCV
looks for the printed ArUco markers (web/markers.html):

    4 small ones on the board (ids 0-3)   -> where the board is, so the phone
                                             may be hand-held and a bit tilted
    1 big one on the car's roof (id 7)    -> car position (~1 cm) and heading

From the board markers it also builds a top-down picture of the board, finds the
black tape in it and traces the route from the car to the GAME OVER box.
autopilot.py then drives the car along that route.

Board frame: centimetres, origin at the board's top-left corner (the GAME OVER
end), x to the right, y down the board. Angles in radians, clockwise = positive
(so a right turn makes the heading bigger).

    python camera.py --markers     # writes web/markers.html and markers.pdf (printable sheet)
"""
import datetime
import ipaddress
import json
import math
import os
import shutil
import ssl
import subprocess
import threading
import time
import urllib.parse
from collections import deque
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import cv2
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
WEB_DIR = os.path.join(HERE, "web")
CALIB_FILE = os.path.join(HERE, "camera_calib.json")   # learned marker 0 + last track (git-ignored)
CERT_DIR = os.path.join(HERE, "cert")                  # self-signed HTTPS certificate (git-ignored)

# ---- the board (measured 2026-12-21)
BOARD_W_CM = 80.5
BOARD_H_CM = 120.0

# ---- printed markers (sizes as on web/markers.html when printed at 100 %)
ARUCO_DICT = cv2.aruco.DICT_4X4_50
CORNER_MARKER_CM = 4.5         # black square of a board marker
CORNER_TILE_CM = 6.1           # the paper square you cut out (marker + white edge)
CAR_MARKER_ID = 7
CAR_MARKER_CM = 7.0
CAR_TILE_CM = 8.6
CAR_MARKER_HEIGHT_CM = 9.0     # MEASURE: from the board up to the car's roof (where the marker is)
CAMERA_FOV_DEG = 68.0          # phone main camera, across the long side of the video

# Where each board marker's centre is. 1-3 sit flush in their corners. 0 (top
# left) can't, the GAME OVER box is there: it goes under the box, and its real
# position is learned from 1-3 the first time all four are in view.
_HALF = CORNER_TILE_CM / 2
CORNER_CENTERS = {1: (BOARD_W_CM - _HALF, _HALF),
                  2: (BOARD_W_CM - _HALF, BOARD_H_CM - _HALF),
                  3: (_HALF, BOARD_H_CM - _HALF)}
LEARNED_ID = 0

# ---- top-down picture and tape finding
PX_PER_CM = 5                  # top-down picture: 403 x 600 px
EDGE_IGNORE_CM = 1.0           # board edge (frayed cardboard, shadows)
TAPE_OPEN_CM = 2.5             # dark things thinner than this are drawings, not tape
TAPE_CLOSE_CM = 1.2            # fills seams and the GAME OVER letters
CAR_MASK_CM = 17.0             # around the car marker: the car hides the tape
TRACE_STEP_CM = 1.0

POSE_HISTORY_S = 0.6
LOCK_LOST_S = 0.5              # no board / car in view this long = lost


def log(msg):
    print(f"[camera] {msg}", flush=True)


def wrap(a):
    """Angle to -pi..pi."""
    return (a + math.pi) % (2 * math.pi) - math.pi


# ---------------------------------------------------------------- vision

class Vision:
    """Turns phone frames into: board lock, car pose, top-down picture, track.
    process() runs in the phone server's threads, everything else reads the
    results, so all state sits behind one lock."""

    def __init__(self):
        params = cv2.aruco.DetectorParameters()
        params.cornerRefinementMethod = cv2.aruco.CORNER_REFINE_SUBPIX
        self.detector = cv2.aruco.ArucoDetector(cv2.aruco.getPredefinedDictionary(ARUCO_DICT), params)
        self.lock = threading.Lock()
        self.new_pose = threading.Condition(self.lock)
        self.frame_id = 0
        self.frame = None              # last frame (BGR) and what was found in it
        self.found = {}
        self.top = None                # last top-down picture
        self.H = None                  # board cm -> image px
        self.board_t = 0.0             # last time the board was locked
        self.board_err = {}            # marker id -> fit error (cm)
        self.car = None                # {"t", "x", "y", "th", "img"} last car sighting
        self.history = deque()         # (t, x, y, th)
        self.track = None              # [[x, y], ...] board cm, car end first
        self.track_info = {}
        self.frames = deque()          # receive times, for fps
        self.phone_t = 0.0
        self._jpeg_cache = {}
        self.learned0 = None           # 4x2 board cm of marker 0
        self._calib_dirty_t = 0.0
        self._load_calib()

    # ---- calibration file
    def _load_calib(self):
        try:
            with open(CALIB_FILE, encoding="utf-8") as f:
                data = json.load(f)
            if data.get("marker0"):
                self.learned0 = np.array(data["marker0"], np.float64).reshape(4, 2)
            if data.get("track"):
                self.track = [list(map(float, p)) for p in data["track"]]
                self.track_info = data.get("track_info", {})
                self.track_info["from_file"] = True
        except (OSError, ValueError, TypeError):
            pass

    def _save_calib(self):
        data = {"marker0": self.learned0.tolist() if self.learned0 is not None else None,
                "track": self.track, "track_info": {k: v for k, v in self.track_info.items() if k != "from_file"}}
        try:
            with open(CALIB_FILE, "w", encoding="utf-8") as f:
                json.dump(data, f, indent=1)
        except OSError as e:
            log(f"could not save {CALIB_FILE}: {e}")

    # ---- geometry helpers
    @staticmethod
    def _marker_square(cx, cy, size):
        h = size / 2   # ArUco corner order: top-left, top-right, bottom-right, bottom-left
        return np.array([[cx - h, cy - h], [cx + h, cy - h], [cx + h, cy + h], [cx - h, cy + h]], np.float64)

    def _board_points(self, mid):
        if mid in CORNER_CENTERS:
            return self._marker_square(*CORNER_CENTERS[mid], CORNER_MARKER_CM)
        if mid == LEARNED_ID:
            return self.learned0
        return None

    @staticmethod
    def _camera_matrix(w, h):
        f = (max(w, h) / 2) / math.tan(math.radians(CAMERA_FOV_DEG) / 2)
        return np.array([[f, 0, w / 2], [0, f, h / 2], [0, 0, 1]], np.float64)

    # ---- one frame
    def process(self, jpeg, t_recv):
        """Called for every phone frame. Returns the overlay the phone draws."""
        img = cv2.imdecode(np.frombuffer(jpeg, np.uint8), cv2.IMREAD_COLOR)
        if img is None:
            return {"ok": False, "msg": "bad picture"}
        h, w = img.shape[:2]
        gray = cv2.cvtColor(img, cv2.COLOR_BGR2GRAY)
        corners, ids, _ = self.detector.detectMarkers(gray)
        found = {}
        if ids is not None:
            for c, i in zip(corners, ids.flatten()):
                found[int(i)] = c.reshape(4, 2).astype(np.float64)

        with self.lock:
            self.frames.append(t_recv)
            while self.frames and t_recv - self.frames[0] > 2.0:
                self.frames.popleft()
            self.phone_t = t_recv
            self._learn_marker0(found, self._camera_matrix(w, h))

            used = [m for m in sorted(found) if self._board_points(m) is not None]
            H = car = cam_pose = None
            if len(used) >= 2:
                obj = np.vstack([self._board_points(m) for m in used])
                imgp = np.vstack([found[m] for m in used])
                K = self._camera_matrix(w, h)
                cam_pose = self._camera_pose(obj, imgp, K)
                if len(used) >= 3:      # markers all round the board: fit the board directly
                    H, _ = cv2.findHomography(obj, imgp)
                elif cam_pose is not None:   # only 2 in view: the camera pose is better constrained
                    R, t, _ = cam_pose
                    H = K @ np.column_stack([R[:, 0], R[:, 1], t])
                    H = H / H[2, 2]
            if H is not None:
                back = cv2.perspectiveTransform(imgp.reshape(-1, 1, 2), np.linalg.inv(H)).reshape(-1, 2)
                err = np.linalg.norm(back - obj, axis=1)
                self.board_err = {m: round(float(err[4 * k:4 * k + 4].mean()), 2) for k, m in enumerate(used)}
                self.H, self.board_t = H, t_recv
                if CAR_MARKER_ID in found and cam_pose is not None:
                    car = self._car_pose(found[CAR_MARKER_ID], cam_pose, K)
                    if car is not None:
                        car["t"], car["img"] = t_recv, found[CAR_MARKER_ID].tolist()
                        self.car = car
                        self.history.append((t_recv, car["x"], car["y"], car["th"]))
                S = np.diag([1.0 / PX_PER_CM, 1.0 / PX_PER_CM, 1.0])
                self.top = cv2.warpPerspective(img, H @ S, (round(BOARD_W_CM * PX_PER_CM), round(BOARD_H_CM * PX_PER_CM)),
                                               flags=cv2.INTER_LINEAR | cv2.WARP_INVERSE_MAP)
            while self.history and t_recv - self.history[0][0] > POSE_HISTORY_S:
                self.history.popleft()
            self.frame, self.found = img, found
            self.frame_id += 1
            self._jpeg_cache.clear()
            self.new_pose.notify_all()
            return self._overlay(w, h, H, car, found)

    def _learn_marker0(self, found, K):
        """Marker 0 sits wherever it fits under the GAME OVER box: measure it from 1-3.
        (Through the camera pose: a homography from three markers in an L shape is
        loose at the fourth corner, ~0.5 cm in tests.)"""
        if LEARNED_ID not in found or not all(m in found for m in CORNER_CENTERS):
            return
        obj = np.vstack([self._board_points(m) for m in CORNER_CENTERS])
        imgp = np.vstack([found[m] for m in CORNER_CENTERS])
        cam_pose = self._camera_pose(obj, imgp, K)
        if cam_pose is None:
            return
        p0 = self._lift(found[LEARNED_ID], cam_pose, K, 0.0)
        if p0 is None:
            return
        side = np.linalg.norm(p0[1] - p0[0])
        if not 0.6 * CORNER_MARKER_CM < side < 1.5 * CORNER_MARKER_CM:
            return                      # a bad view, don't learn from it
        first = self.learned0 is None
        self.learned0 = p0 if first else 0.9 * self.learned0 + 0.1 * p0
        now = time.monotonic()
        if first or now - self._calib_dirty_t > 10.0:
            self._calib_dirty_t = now
            self._save_calib()
            if first:
                log(f"learned where marker 0 is: centre ({p0[:, 0].mean():.1f}, {p0[:, 1].mean():.1f}) cm")

    @staticmethod
    def _camera_pose(obj, imgp, K):
        """Phone camera pose from board points: (R, t, C), C = camera position in the
        board frame (z points into the board, so C[2] < 0 above it). SQPNP: IPPE was
        ~1 degree off in tests, which moves the car marker by ~1 cm."""
        obj3 = np.hstack([obj, np.zeros((len(obj), 1))])
        ok, rvec, tvec = cv2.solvePnP(obj3, imgp, K, None, flags=cv2.SOLVEPNP_SQPNP)
        if not ok:
            return None
        R = cv2.Rodrigues(rvec)[0]
        t = tvec.ravel()
        C = -R.T @ t
        return (R, t, C) if C[2] < 0 else None

    @staticmethod
    def _lift(img_pts, cam_pose, K, height):
        """Image points -> board xy of the points that are `height` cm above the board."""
        R, _, C = cam_pose
        rays = (R.T @ np.linalg.inv(K) @ np.hstack([img_pts, np.ones((len(img_pts), 1))]).T).T
        s = (-height - C[2]) / rays[:, 2]
        if np.any(s <= 0):
            return None
        return C[:2] + rays[:, :2] * s[:, None]

    def _car_pose(self, img_corners, cam_pose, K):
        """The car marker is CAR_MARKER_HEIGHT_CM above the board, so it can't go
        through the board homography (that would be off by a few cm away from the
        middle of the picture). Instead each marker corner's ray from the camera is
        cut with the plane at the roof's height."""
        pts = self._lift(img_corners, cam_pose, K, CAR_MARKER_HEIGHT_CM)
        if pts is None:
            return None
        C = cam_pose[2]
        centre = pts.mean(axis=0)
        up = (pts[0] + pts[1]) / 2 - (pts[2] + pts[3]) / 2   # marker top = car front
        return {"x": float(centre[0]), "y": float(centre[1]), "th": math.atan2(up[1], up[0]),
                "cam_height": round(float(-C[2]), 1)}

    def _overlay(self, w, h, H, car, found):
        """What the phone draws on its video (in this frame's pixels)."""
        out = {"ok": True, "w": w, "h": h, "markers": sorted(found), "board": H is not None,
               "car": car is not None}
        if H is None:
            return out
        def proj(pts):
            return cv2.perspectiveTransform(np.array(pts, np.float64).reshape(-1, 1, 2), H).reshape(-1, 2).round(1).tolist()
        out["outline"] = proj([[0, 0], [BOARD_W_CM, 0], [BOARD_W_CM, BOARD_H_CM], [0, BOARD_H_CM]])
        if self.track:
            out["route"] = proj(self.track)
        if car is not None:
            out["car_box"] = found[CAR_MARKER_ID].round(1).tolist()
        return out

    # ---- for the autopilot
    def pose(self):
        """Latest car pose with speed, or None. Speeds from the last ~0.3 s."""
        with self.lock:
            return self._pose_locked()

    def _pose_locked(self):
        if self.car is None:
            return None
        p = dict(self.car)
        p.pop("img", None)
        p["vx"] = p["vy"] = p["w"] = 0.0
        hist = list(self.history)
        if len(hist) >= 2:
            last = hist[-1]
            old = next((e for e in hist if last[0] - e[0] <= 0.35), hist[0])
            dt = last[0] - old[0]
            if dt > 0.05:
                p["vx"] = (last[1] - old[1]) / dt
                p["vy"] = (last[2] - old[2]) / dt
                p["w"] = wrap(last[3] - old[3]) / dt
        return p

    def wait_pose(self, after_t, timeout):
        """Block until a car pose seen after time after_t (or timeout). Returns it or None."""
        end = time.monotonic() + timeout
        with self.lock:
            while self.car is None or self.car["t"] <= after_t:
                left = end - time.monotonic()
                if left <= 0:
                    return None
                self.new_pose.wait(left)
            return self._pose_locked()

    # ---- track
    def detect_track(self):
        """Find the tape in the top-down picture and trace it from the car to the end.
        Returns (ok, message)."""
        with self.lock:
            top = None if self.top is None else self.top.copy()
            car = dict(self.car) if self.car else None
            fresh = self.car is not None and self.board_t - self.car["t"] < LOCK_LOST_S
            quads = [self._marker_square(*CORNER_CENTERS[m], CORNER_TILE_CM) for m in CORNER_CENTERS]
            if self.learned0 is not None:
                c = self.learned0.mean(axis=0)
                quads.append(self._marker_square(c[0], c[1], CORNER_TILE_CM))
        if top is None:
            return False, "the board isn't in view (need 2+ board markers)"
        if car is None or not fresh:
            return False, "the car marker isn't in view: put the car at START"
        try:
            route, info = trace_track(top, (car["x"], car["y"]), car["th"], quads)
        except TrackError as e:
            return False, str(e)
        with self.lock:
            self.track, self.track_info = route, info
            self._jpeg_cache.clear()
            self._save_calib()
        turns = len(route) - 2
        msg = f"found the track: {turns + 1} straights, {turns} turns, tape {info['tape_cm']:.1f} cm wide"
        log(msg)
        return True, msg

    # ---- for the laptop page
    def snapshot(self):
        now = time.monotonic()
        with self.lock:
            fps = (len(self.frames) - 1) / (self.frames[-1] - self.frames[0]) if len(self.frames) > 2 else 0.0
            car = self._pose_locked()
            return {
                "phone": self.phone_t > 0 and now - self.phone_t < 2.0,
                "phone_ever": self.phone_t > 0,
                "fps": round(fps, 1),
                "frame": self.frame_id,
                "markers": sorted(self.found),
                "board": now - self.board_t < LOCK_LOST_S,
                "board_err": self.board_err,
                "marker0_learned": self.learned0 is not None,
                "car": ({"x": round(car["x"], 1), "y": round(car["y"], 1), "th": round(math.degrees(car["th"]), 1),
                         "speed": round(math.hypot(car["vx"], car["vy"]), 1), "cam_height": car.get("cam_height"),
                         "fresh": now - car["t"] < LOCK_LOST_S} if car else None),
                "track": self.track,
                "track_info": self.track_info,
                "board_cm": [BOARD_W_CM, BOARD_H_CM],
            }

    def jpeg(self, which):
        """'top' (top-down board) or 'view' (camera picture with the overlay), cached per frame."""
        with self.lock:
            if which in self._jpeg_cache:
                return self._jpeg_cache[which]
            if which == "top":
                if self.top is None:
                    return None
                img = self.top
            else:
                if self.frame is None:
                    return None
                img = self._annotated()
            ok, buf = cv2.imencode(".jpg", img, [cv2.IMWRITE_JPEG_QUALITY, 80])
            data = buf.tobytes() if ok else None
            self._jpeg_cache[which] = data
            return data

    def _annotated(self):
        img = self.frame.copy()
        scale = 640 / max(img.shape[:2])
        for mid, c in self.found.items():
            colour = (255, 200, 0) if mid == CAR_MARKER_ID else (80, 220, 80)
            cv2.polylines(img, [c.astype(np.int32)], True, colour, 4)
        if self.H is not None and time.monotonic() - self.board_t < LOCK_LOST_S:
            def proj(pts):
                return cv2.perspectiveTransform(np.array(pts, np.float64).reshape(-1, 1, 2), self.H).astype(np.int32)
            cv2.polylines(img, [proj([[0, 0], [BOARD_W_CM, 0], [BOARD_W_CM, BOARD_H_CM], [0, BOARD_H_CM]])],
                          True, (80, 220, 80), 3)
            if self.track:
                cv2.polylines(img, [proj(self.track)], False, (255, 220, 60), 6)
        return cv2.resize(img, None, fx=scale, fy=scale, interpolation=cv2.INTER_AREA)


# ---------------------------------------------------------------- track tracing

class TrackError(Exception):
    pass


def tape_mask(top, car_xy, quads):
    """Dark tape pixels of the top-down picture (1 = tape), and the area to trust."""
    S = PX_PER_CM
    gray = cv2.cvtColor(top, cv2.COLOR_BGR2GRAY)
    valid = np.zeros_like(gray, np.uint8)
    m = round(EDGE_IGNORE_CM * S)
    valid[m:-m, m:-m] = 1
    for q in quads:                                   # the printed markers are black too
        cv2.fillConvexPoly(valid, (q * S).round().astype(np.int32), 0)
    hidden = np.zeros_like(gray, np.uint8)
    cv2.circle(hidden, (round(car_xy[0] * S), round(car_xy[1] * S)), round(CAR_MASK_CM * S), 1, -1)
    valid[hidden == 1] = 0
    vals = gray[valid == 1]
    if vals.size < 1000:
        raise TrackError("not enough of the board in view")
    otsu, _ = cv2.threshold(vals.reshape(-1, 1), 0, 255, cv2.THRESH_BINARY + cv2.THRESH_OTSU)
    thr = min(otsu, 0.6 * float(np.median(vals)))     # black paper, not shadows
    dark = ((gray < thr) & (valid == 1)).astype(np.uint8)
    def disk(cm):
        k = max(3, round(cm * S) | 1)
        return cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (k, k))
    dark = cv2.morphologyEx(dark, cv2.MORPH_CLOSE, disk(TAPE_CLOSE_CM))
    dark = cv2.morphologyEx(dark, cv2.MORPH_OPEN, disk(TAPE_OPEN_CM))
    return dark, hidden, float(thr)


def trace_track(top, car_xy, car_th, quads):
    """Walk along the tape like a line-follower would, starting at the car and
    going the way it faces. At the end of a strip, look left and right: one
    branch = a turn, none or both (the GAME OVER box) = the end.
    Returns ([[x, y], ...] start, corners..., end) in board cm, and info."""
    S = PX_PER_CM
    dark, hidden, thr = tape_mask(top, car_xy, quads)
    hpx, wpx = dark.shape

    def at(p, img):
        x, y = round(p[0] * S), round(p[1] * S)
        return 0 <= x < wpx and 0 <= y < hpx and img[y, x] == 1

    def section(p, d, reach=12.0):
        """Tape run across the walking direction at p: (offset of its centre, width) or None."""
        n = np.array([-d[1], d[0]])
        offs = np.arange(-reach, reach + 0.01, 0.5)
        on = [at(p + n * o, dark) for o in offs]
        runs, start = [], None
        for k, v in enumerate(on + [False]):
            if v and start is None:
                start = k
            elif not v and start is not None:
                runs.append((offs[start], offs[k - 1]))
                start = None
        if not runs:
            return None
        a, b = min(runs, key=lambda r: 0 if r[0] <= 0 <= r[1] else min(abs(r[0]), abs(r[1])))
        return (a + b) / 2, b - a + 0.5

    dirs = [np.array(v, float) for v in ((1, 0), (0, 1), (-1, 0), (0, -1))]
    d = max(dirs, key=lambda v: v @ np.array([math.cos(car_th), math.sin(car_th)]))
    p = np.array(car_xy, float)

    # under the car the tape is hidden: go straight until it shows
    for _ in range(round(2 * CAR_MASK_CM / TRACE_STEP_CM)):
        if not at(p, hidden):
            break
        p = p + d * TRACE_STEP_CM
    sec = section(p, d)
    if sec is None:
        raise TrackError("no tape in front of the car: is it on the black line, facing along it?")

    segments = [[]]                 # tape centres seen on each straight
    seg_dirs = [d]
    widths = []
    for _ in range(round(4 * (BOARD_W_CM + BOARD_H_CM) / TRACE_STEP_CM)):
        sec = section(p, d)
        w = float(np.median(widths)) if widths else 7.0
        if sec is not None and sec[1] < 1.6 * w:      # normal strip: follow its middle
            n = np.array([-d[1], d[0]])
            centre = p + n * sec[0]
            segments[-1].append(centre)
            if 3.0 < sec[1] < 15.0:
                widths.append(sec[1])
            p = p + n * sec[0] * 0.5
        nxt = p + d * TRACE_STEP_CM
        if at(nxt, dark) or at(nxt, hidden):
            p = nxt
            continue
        # end of this strip: p is at its far edge, the corner is half a tape width back
        corner = p - d * (w / 2)
        arms = []
        for nd in (np.array([-d[1], d[0]]), np.array([d[1], -d[0]])):
            if all(at(corner + nd * (w / 2 + k), dark) for k in (3.0, 6.0, 9.0)):
                arms.append(nd)
        if len(arms) != 1:
            break                   # dead end, or the wide GAME OVER box: the finish
        if len(segments[-1]) < 3:
            raise TrackError("the trace got lost at a corner (lighting? glare on the tape?)")
        d = arms[0]
        segments.append([])
        seg_dirs.append(d)
        p = corner + d * (w / 2 + 1.0)
    else:
        raise TrackError("the trace went round in circles")

    if len(segments) < 2 and len(segments[0]) < 5:
        raise TrackError("tape too short")
    # each straight: a line through its centres; corners where neighbours meet
    lines = []
    for pts, sd in zip(segments, seg_dirs):
        pts = np.array(pts)
        if len(pts) == 0:
            raise TrackError("an empty straight")
        direction = sd
        if len(pts) >= 10:          # hand-laid tape is a little slanted: use its real direction
            _, _, vt = np.linalg.svd(pts - pts.mean(axis=0))
            fit = vt[0] if vt[0] @ sd > 0 else -vt[0]
            if fit @ sd > math.cos(math.radians(10)):
                direction = fit
        lines.append((pts.mean(axis=0), direction, pts))
    route = []
    c0, d0, _ = lines[0]
    s0 = (np.array(car_xy) - c0) @ d0
    route.append(c0 + d0 * s0)
    for (ca, da, _), (cb, db, _) in zip(lines, lines[1:]):
        # ca + da*t = cb + db*u
        A = np.array([da, -db]).T
        t, _ = np.linalg.solve(A, cb - ca)
        route.append(ca + da * t)
    cl, dl, ptsl = lines[-1]
    s_end = max((ptsl - cl) @ dl)
    route.append(cl + dl * max(s_end, (p - cl) @ dl))
    route = [[round(float(v), 2) for v in q] for q in route]
    info = {"tape_cm": round(float(np.median(widths)) if widths else 0.0, 1), "threshold": round(thr),
            "turns": len(route) - 2}
    return route, info


# ---------------------------------------------------------------- phone server (HTTPS)

def ensure_certificate(ips):
    """Self-signed certificate for the phone page: phones only allow the camera
    on https pages. The phone shows a warning once ("not private"), then works."""
    os.makedirs(CERT_DIR, exist_ok=True)
    cert, key = os.path.join(CERT_DIR, "cert.pem"), os.path.join(CERT_DIR, "key.pem")
    if os.path.isfile(cert) and os.path.isfile(key):
        return cert, key
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import rsa
    from cryptography.x509.oid import NameOID

    pk = rsa.generate_private_key(public_exponent=65537, key_size=2048)
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "voice car camera")])
    now = datetime.datetime.now(datetime.timezone.utc)
    alt = [x509.DNSName("localhost")] + [x509.IPAddress(ipaddress.ip_address(ip)) for ip in ips]
    c = (x509.CertificateBuilder().subject_name(name).issuer_name(name).public_key(pk.public_key())
         .serial_number(x509.random_serial_number()).not_valid_before(now - datetime.timedelta(days=1))
         .not_valid_after(now + datetime.timedelta(days=825))
         .add_extension(x509.SubjectAlternativeName(alt), critical=False)
         .sign(pk, hashes.SHA256()))
    with open(key, "wb") as f:
        f.write(pk.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.TraditionalOpenSSL,
                                 serialization.NoEncryption()))
    with open(cert, "wb") as f:
        f.write(c.public_bytes(serialization.Encoding.PEM))
    return cert, key


class PhoneServer:
    """https://<laptop>:<port>/?k=<key>: the phone's camera page, and where it posts frames.
    The key (in the QR code) keeps other phones on the hotspot from driving the car."""

    def __init__(self, vision, port, key, ips, on_action, ap_status):
        self.vision = vision
        self.port = port
        self.key = key
        self.on_action = on_action        # (action) -> (ok, msg): "autopilot" / "stop" / "rescan"
        self.ap_status = ap_status        # () -> short autopilot status for the phone
        cert, keyfile = ensure_certificate(ips)
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(cert, keyfile)
        self.server = ThreadingHTTPServer(("0.0.0.0", port), self._handler())
        self.server.daemon_threads = True
        self.server.socket = ctx.wrap_socket(self.server.socket, server_side=True)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def _handler(self):
        srv = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def _send(self, code, body, ctype):
                self.send_response(code)
                self.send_header("Content-Type", ctype)
                self.send_header("Cache-Control", "no-store")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def _key_ok(self):
                q = urllib.parse.parse_qs(urllib.parse.urlsplit(self.path).query)
                return q.get("k", [""])[0] == srv.key

            def do_GET(self):
                path = urllib.parse.urlsplit(self.path).path
                if path in ("/", "/cam"):
                    with open(os.path.join(WEB_DIR, "phone.html"), "rb") as f:
                        self._send(200, f.read(), "text/html; charset=utf-8")
                else:
                    self._send(404, b"not found", "text/plain")

            def do_POST(self):
                path = urllib.parse.urlsplit(self.path).path
                if not self._key_ok():
                    self._send(403, b'{"ok":false,"msg":"old link: scan the QR code again"}', "application/json")
                    return
                n = int(self.headers.get("Content-Length", 0))
                if n <= 0 or n > 4_000_000:
                    self._send(400, b"{}", "application/json")
                    return
                body = self.rfile.read(n)
                if path == "/frame":
                    out = srv.vision.process(body, time.monotonic())
                    out["ap"] = srv.ap_status()
                elif path == "/action":
                    try:
                        ok, msg = srv.on_action(json.loads(body).get("action", ""))
                    except (ValueError, AttributeError):
                        ok, msg = False, "bad request"
                    out = {"ok": ok, "msg": msg}
                else:
                    self._send(404, b"{}", "application/json")
                    return
                self._send(200, json.dumps(out).encode(), "application/json")

        return Handler


def qr_svg(text):
    import segno
    return segno.make(text, error="m").svg_inline(scale=10, border=2, dark="#0b0d12", light="#ffffff", omitsize=True)


# ---------------------------------------------------------------- printable marker sheet

def marker_svg(mid, size_mm, x_mm, y_mm):
    """One ArUco marker as crisp SVG squares (6 x 6 cells incl. its black border)."""
    bits = cv2.aruco.generateImageMarker(cv2.aruco.getPredefinedDictionary(ARUCO_DICT), mid, 6)
    cell = size_mm / 6
    rects = [f'<rect x="{x_mm + c * cell:.3f}" y="{y_mm + r * cell:.3f}" width="{cell + 0.02:.3f}" height="{cell + 0.02:.3f}"/>'
             for r in range(6) for c in range(6) if bits[r, c] < 128]
    return "".join(rects)


def write_marker_sheet():
    """web/markers.html: one A4 page with the 5 markers and what to do with each.
    Also markers.pdf next to this file, if Edge/Chrome can print it."""
    tiles = [  # id, marker mm, tile mm, title, how
        (CAR_MARKER_ID, CAR_MARKER_CM * 10, CAR_TILE_CM * 10, "CAR",
         "Tape flat on the car's roof, in the middle, arrow pointing to the car's FRONT."),
        (1, CORNER_MARKER_CM * 10, CORNER_TILE_CM * 10, "1 · TOP-RIGHT corner",
         "Top-right corner of the board (GAME OVER end). Two edges flush with the board edges."),
        (2, CORNER_MARKER_CM * 10, CORNER_TILE_CM * 10, "2 · BOTTOM-RIGHT corner",
         "Bottom-right corner (START end). Two edges flush with the board edges."),
        (3, CORNER_MARKER_CM * 10, CORNER_TILE_CM * 10, "3 · BOTTOM-LEFT corner",
         "Bottom-left corner. Two edges flush with the board edges."),
        (0, CORNER_MARKER_CM * 10, CORNER_TILE_CM * 10, "0 · TOP-LEFT, under GAME OVER",
         "Left edge of the board, just below the GAME OVER box. It finds its own position."),
    ]
    blocks = []
    for mid, msize, tsize, title, how in tiles:
        m = (tsize - msize) / 2
        arrow_y = m / 2 + 0.2
        svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{tsize}mm" height="{tsize}mm" viewBox="0 0 {tsize} {tsize}">'
               f'<rect x="0" y="0" width="{tsize}" height="{tsize}" fill="#fff" stroke="#888" stroke-width="0.3" stroke-dasharray="2 1.5"/>'
               f'<g fill="#000">{marker_svg(mid, msize, m, m)}</g>'
               f'<path d="M {tsize / 2 - 2.2} {arrow_y + 1.6} L {tsize / 2} {arrow_y - 1.4} L {tsize / 2 + 2.2} {arrow_y + 1.6} Z" fill="#c00"/>'
               f'</svg>')
        up = "car front" if mid == CAR_MARKER_ID else "GAME OVER end"
        blocks.append(f'<div class="tile" style="width:{tsize}mm"><div class="t">{title}</div>{svg}'
                      f'<div class="h">{how}<br><b>Red arrow → {up}.</b></div></div>')
    html = f"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>Voice Car · camera markers (print at 100 %)</title>
<style>
@page {{ size: A4; margin: 9mm; }}
body {{ font-family: Segoe UI, Arial, sans-serif; margin: 0; color: #111; }}
h1 {{ font-size: 15pt; margin: 0 0 1mm; }}
p.n {{ font-size: 9pt; margin: 0 0 3mm; color: #333; }}
.grid {{ display: flex; flex-wrap: wrap; gap: 6mm 4mm; }}
.tile .t {{ font-weight: 700; font-size: 9.5pt; margin-bottom: 1mm; white-space: nowrap; }}
.tile .h {{ font-size: 7.5pt; line-height: 1.3; margin-top: 1mm; color: #222; }}
.tile svg {{ display: block; }}
</style></head><body>
<h1>Voice Car · camera autopilot markers</h1>
<p class="n">Print on plain A4 at <b>100 % / actual size</b> (not “fit to page”). Cut each square along its dashed line,
keeping the white edge round the black pattern. Tape them flat: no wrinkles, no shiny tape over the black squares.</p>
<div class="grid">{''.join(blocks)}</div>
</body></html>"""
    path = os.path.join(WEB_DIR, "markers.html")
    with open(path, "w", encoding="utf-8") as f:
        f.write(html)
    print(f"wrote {path}")
    browser = None
    for c in (r"%ProgramFiles(x86)%\Microsoft\Edge\Application\msedge.exe",
              r"%ProgramFiles%\Microsoft\Edge\Application\msedge.exe",
              r"%ProgramFiles%\Google\Chrome\Application\chrome.exe"):
        if os.path.isfile(os.path.expandvars(c)):
            browser = os.path.expandvars(c)
            break
    browser = browser or shutil.which("msedge") or shutil.which("chrome")
    if browser:
        pdf = os.path.join(HERE, "markers.pdf")
        subprocess.run([browser, "--headless", "--disable-gpu", "--no-pdf-header-footer",
                        f"--print-to-pdf={pdf}", "file:///" + path.replace("\\", "/")],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)
        if os.path.isfile(pdf):
            print(f"wrote {pdf}")


if __name__ == "__main__":
    import sys
    if "--markers" in sys.argv:
        write_marker_sheet()
    else:
        print(__doc__)
