"""Voice bridge for the Team 25 voice car (CSEN701 MS3).

Laptop mic -> Vosk (offline, grammar limited to our commands) -> UDP to the Pico W.
The car and the laptop are both on the phone's hotspot; the laptop finds the car
by itself (broadcast + asking every address of the hotspot network).

    python voice_bridge.py --list-mics
    python voice_bridge.py --offline            # just test recognition, no car needed
    python voice_bridge.py                      # laptop and car on the same hotspot

Saying "tutorial" or "dashboard" pops up a page on this laptop (how to play +
leaderboard / live stats). Those two words never go to the car.

Camera autopilot (camera.py + autopilot.py): saying "camera" opens a page with a
QR code; a phone scans it and streams its camera to this laptop, which finds the
printed markers (web/markers.html) and the black tape. Saying "autopilot" then
drives the car through the maze by itself. "stop", the button or any voice
command takes over again. Typed: camera, ap, ap stop, ap scan, ap <setting> <value>.

Calibration: type "speed 56", "left 650", "right 700", "turn 700" (both) or "tune"
in this terminal while it runs. The car uses the value until it reboots and
answers with all its current values; put the final ones in include/config.h.

Protocol:
    laptop -> pico   CMD <word> <score> <seq>  |  TUNE <what> <value> <seq>  |  PING <seq>
                     MOVE <left%> <right%> <ms>  (autopilot, unacknowledged, ~12 a second)
    pico -> laptop   ACK <seq>  |  PONG <seq> team25-car  |  STATE <name>  |  STATUS ...  |  TUNE ...  |  ERR ...
"""
import argparse
import json
import math
import os
import queue
import random
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse
import webbrowser
from collections import OrderedDict, deque
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import sounddevice as sd
from vosk import KaldiRecognizer, Model, SetLogLevel

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_MODEL = os.path.join(HERE, "models", "vosk-model-small-en-us-0.15")
WEB_DIR = os.path.join(HERE, "web")
LEADERBOARD_FILE = os.path.join(HERE, "leaderboard.json")

# phrase the recognizer may return -> command name
PHRASES = {
    "go car": "go_car",
    "forward": "forward",
    "left": "left",
    "right": "right",
    "stop": "stop",
    "tutorial": "tutorial",
    "dashboard": "dashboard",
    "domain expansion": "domain_expansion",
    "camera": "camera",
    "autopilot": "autopilot",
}
GRAMMAR = list(PHRASES) + ["[unk]"]

# Laptop-only words: they open a page here and are never sent to the car.
# Long words on purpose: "help" is close to "left", "stats" starts like "stop".
LOCAL_PAGES = {"tutorial": "help", "dashboard": "dashboard", "camera": "camera"}
AUTOPILOT_CMD = "autopilot"          # laptop-only: start the camera autopilot
CAR_CMDS = ("go_car", "forward", "left", "right", "stop", "unknown")

# Easter egg, not mentioned anywhere on screen: "domain expansion" plays a random clip
SECRET_CMD = "domain_expansion"
SECRET_DIR = os.path.join(os.path.dirname(HERE), "Secert_Folder")
SECRET_TYPES = (".mp4", ".mkv", ".mov", ".avi", ".webm", ".mp3", ".wav", ".m4a")

# Words the full-vocabulary recognizer must hear for a command to be accepted.
# The grammar recognizer forces sound-alikes onto commands (light -> right,
# for -> forward, top -> stop, go far -> go car), the free one doesn't.
CONFIRM = {
    "forward": {"forward", "forwards", "foreword"},
    "left": {"left"},
    "right": {"right"},
    "tutorial": {"tutorial", "tutorials"},
    "dashboard": {"dashboard", "dashboards"},
    "domain_expansion": {"domain", "domains", "expansion", "expansions"},
    "camera": {"camera", "cameras"},
    "autopilot": {"autopilot", "autopilots", "auto", "pilot"},
}
GO_WORDS = {"go", "goes", "car", "cars"}
GO_REJECT = {"far", "for", "four", "fart", "father"}

OVERLAP_S = 0.15        # slack when matching word times of the two recognizers
GO_TAIL_S = 0.40        # look this far after "go" for a "far"/"for"
VERIFY_WAIT_S = 0.60    # max wait for the free recognizer to finish the same words

SAMPLE_RATE = 16000
BLOCK_MS = 100

T0 = time.monotonic()


def log(msg):
    print(f"[{time.monotonic() - T0:7.2f}s] {msg}", flush=True)


# ---------------------------------------------------------------- recognition

def parse_words(words):
    """Turn the grammar recognizer's words into commands:
    [{"cmd", "conf", "start", "end"}], e.g. go + car -> go_car.

    In the first voice test (2026-12-08) "car" was often dropped, so a lone
    "go" also counts as go_car (the free recognizer still has to agree).
    """
    out = []
    i = 0
    while i < len(words):
        w = words[i]
        item = {"cmd": "unknown", "conf": w.get("conf", 1.0),
                "start": w.get("start", 0.0), "end": w.get("end", 0.0)}
        if w["word"] == "go" and i + 1 < len(words) and words[i + 1]["word"] == "car":
            nxt = words[i + 1]
            item.update(cmd="go_car", conf=min(item["conf"], nxt.get("conf", 1.0)),
                        end=nxt.get("end", item["end"]))
            i += 1
        elif w["word"] == "go":
            item["cmd"] = "go_car"
        elif w["word"] == "domain" and i + 1 < len(words) and words[i + 1]["word"] == "expansion":
            nxt = words[i + 1]
            item.update(cmd=SECRET_CMD, conf=min(item["conf"], nxt.get("conf", 1.0)),
                        end=nxt.get("end", item["end"]))
            i += 1
        elif w["word"] in PHRASES:
            item["cmd"] = PHRASES[w["word"]]
        out.append(item)
        i += 1
    return out


def agrees(cmd, heard):
    """Does the free transcript (list of words) back up this command?"""
    if cmd == "unknown":
        return bool(heard)          # real speech, not a cough or a bump
    if cmd == "go_car":
        return not (set(heard) & GO_REJECT) and bool(set(heard) & GO_WORDS)
    return bool(set(heard) & CONFIRM[cmd])


class Recognizer:
    """Two Vosk recognizers on the same audio.

    grammar: only our phrases + [unk]. Good at ignoring chatter, but forces
             near-misses onto a command.
    free:    full vocabulary. Tells sound-alikes apart, used to confirm.
    Both get identical audio from the start, so their word times line up.
    """

    def __init__(self, model_path, rate):
        SetLogLevel(-1)
        if not os.path.isdir(model_path):
            sys.exit(f"vosk model not found: {model_path} (see voice_recognition/README.md)")
        self.model = Model(model_path)
        self.rec = KaldiRecognizer(self.model, rate, json.dumps(GRAMMAR))
        self.rec.SetWords(True)
        self.partial = ""                 # grammar partial
        self.free = KaldiRecognizer(self.model, rate)
        self.free.SetWords(True)
        self.free_words = []              # recent finished words (with times)
        self.free_partial = ""

    def feed(self, data):
        """Feed one audio block. Returns ('final', cmds, text), ('partial', text) or None."""
        if self.free.AcceptWaveform(data):
            words = json.loads(self.free.Result()).get("result", [])
            self.free_words = (self.free_words + words)[-40:]
            self.free_partial = ""
        else:
            self.free_partial = json.loads(self.free.PartialResult()).get("partial", "")

        if self.rec.AcceptWaveform(data):
            res = json.loads(self.rec.Result())
            self.partial = ""
            text = res.get("text", "")
            if not text:
                return None
            return "final", parse_words(res.get("result", [])), text

        partial = json.loads(self.rec.PartialResult()).get("partial", "")
        if partial != self.partial:
            self.partial = partial
            if partial:
                return "partial", partial
        return None

    def check(self, c):
        """Free-recognizer verdict on a grammar command.
        Returns (True/False, heard text) or (None, "") if the free one isn't done yet."""
        end = c["end"] + (GO_TAIL_S if c["cmd"] == "go_car" else 0.0)
        heard = [w["word"] for w in self.free_words
                 if w["start"] < end + OVERLAP_S and w["end"] > c["start"] - OVERLAP_S]
        if not heard:
            return None, ""
        return agrees(c["cmd"], heard), " ".join(heard)

    def check_partial(self, cmd):
        """Fallback when the free recognizer hasn't finished: use its partial."""
        return agrees(cmd, self.free_partial.split()), f'partial "{self.free_partial}"'


# ---------------------------------------------------------------- udp link

def local_ipv4():
    """This laptop's IPv4 addresses (all adapters), without loopback/link-local."""
    ips = set()
    try:
        ips.update(i[4][0] for i in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET))
    except OSError:
        pass
    try:                                    # the adapter with the default route (sends nothing)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.connect(("8.8.8.8", 80))
            ips.add(s.getsockname()[0])
    except OSError:
        pass
    return sorted(ip for ip in ips if not ip.startswith(("127.", "169.254.")))


class CarLink:
    """UDP link to the car: reliable commands (seq + ACK + retries), heartbeat
    pings, car state. Finds the car's address on the hotspot by itself."""
    RESEND_S = 0.10
    MAX_TRIES = 5
    PING_S = 0.20
    LINK_TIMEOUT_S = 1.0
    FIND_EVERY_S = 1.0       # while the car isn't answering: broadcast a PING this often
    SWEEP_EVERY_S = 3.0      # ...and ask every address of the local networks this often
    REFIND_AFTER_S = 3.0     # car silent this long -> look for it again (it may have a new address)

    def __init__(self, host, port, stats):
        self.stats = stats
        self.port = port
        self.fixed = host is not None           # --host given: never search
        self.addr = (host, port) if host else None
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        self.sock.bind(("", 0))
        self.sock.settimeout(0.02)
        if hasattr(socket, "SIO_UDP_CONNRESET"):
            # Windows: an ICMP "port unreachable" (e.g. from the search) would
            # otherwise make the next recvfrom() fail with WinError 10054
            self.sock.ioctl(socket.SIO_UDP_CONNRESET, False)
        self.seq = 0
        self.pending = {}            # seq -> [msg, tries, next_send, first_send]
        self.lock = threading.Lock()
        self.last_pong = 0.0
        self.link_up = False
        self.state = "?"             # car state from STATE / STATUS lines
        self.started = time.monotonic()
        self.hinted = False
        self.running = True
        self.thread = threading.Thread(target=self._loop, daemon=True)
        self.thread.start()

    def _next_seq(self):
        with self.lock:
            self.seq += 1
            return self.seq

    def _raw_send(self, msg, addr=None):
        addr = addr or self.addr
        if addr is None:
            return                   # car not found yet
        try:
            self.sock.sendto(msg.encode(), addr)
        except OSError:
            pass                     # not on the hotspot yet, keep trying

    def _search(self, sweep):
        """Ask for the car on every local network. The car answers PONG from its address."""
        targets = {"255.255.255.255"}
        for ip in local_ipv4():
            base = ip.rsplit(".", 1)[0]
            targets.add(base + ".255")
            if sweep:                # some hotspots don't pass broadcasts between clients
                targets.update(f"{base}.{i}" for i in range(1, 255))
        for t in targets:
            self._raw_send("PING 0", (t, self.port))

    def send_unreliable(self, msg):
        """Autopilot MOVEs: a lost one is replaced by the next ~80 ms later."""
        self._raw_send(msg)

    def send_reliable(self, msg_no_seq):
        seq = self._next_seq()
        msg = f"{msg_no_seq} {seq}"
        now = time.monotonic()
        with self.lock:
            self.pending[seq] = [msg, 1, now + self.RESEND_S, now]
        self._raw_send(msg)
        return seq

    def _handle(self, line, src):
        parts = line.split()
        if not parts:
            return
        kind = parts[0]
        if kind == "PONG":
            if self.addr is None or (not self.fixed and src[0] != self.addr[0]):
                self.addr = (src[0], self.port)
                log(f"found the car at {src[0]}")
            if src[0] == self.addr[0]:
                self.last_pong = time.monotonic()
                if len(parts) >= 2 and parts[1].isdigit():
                    self.stats.pong(int(parts[1]))
        elif kind == "ACK" and len(parts) >= 2 and parts[1].isdigit():
            with self.lock:
                item = self.pending.pop(int(parts[1]), None)
            if item and not item[0].startswith("TUNE"):   # tuning isn't a voice command, keep it off the stats
                ms = (time.monotonic() - item[3]) * 1000
                log(f"  ack {parts[1]} ({ms:.0f} ms, try {item[1]})")
                self.stats.acked(int(parts[1]), ms, item[1])
        elif kind == "STATE" and len(parts) >= 2:
            log(f"CAR {line}")
            self._set_state(parts[1])
        elif kind == "STATUS":       # every 500 ms, too chatty to print
            for p in parts[1:]:
                if p.startswith("state="):
                    self._set_state(p[6:])
        elif kind in ("ERR", "TUNE"):
            log(f"CAR {line}")
        else:
            log(f"CAR ? {line}")

    def _set_state(self, s):
        if s != self.state:
            old, self.state = self.state, s
            self.stats.car_state(old, s)

    def _loop(self):
        next_ping = next_find = next_sweep = 0.0
        searching_logged = False
        while self.running:
            try:
                data, src = self.sock.recvfrom(256)
                self._handle(data.decode(errors="replace").strip(), src)
            except (socket.timeout, ConnectionResetError):
                pass
            except OSError:
                time.sleep(0.02)

            now = time.monotonic()
            up = now - self.last_pong < self.LINK_TIMEOUT_S

            if not self.fixed and not up and now - self.last_pong > self.REFIND_AFTER_S:
                if not searching_logged:
                    log("looking for the car on the hotspot...")
                    searching_logged = True
                if now >= next_find:
                    sweep = now >= next_sweep
                    self._search(sweep)
                    next_find = now + self.FIND_EVERY_S
                    if sweep:
                        next_sweep = now + self.SWEEP_EVERY_S
            elif up:
                searching_logged = False

            if now >= next_ping:
                seq = self._next_seq()
                if self.addr is not None:
                    self.stats.ping_sent(seq)
                self._raw_send(f"PING {seq}")
                next_ping = now + self.PING_S

            with self.lock:
                for seq, item in list(self.pending.items()):
                    if now < item[2]:
                        continue
                    if item[1] >= self.MAX_TRIES:
                        del self.pending[seq]
                        log(f"  NO ACK for '{item[0]}' after {self.MAX_TRIES} tries")
                        if not item[0].startswith("TUNE"):
                            self.stats.no_ack(seq)
                        continue
                    item[1] += 1
                    item[2] = now + self.RESEND_S
                    self._raw_send(item[0])
                    if not item[0].startswith("TUNE"):
                        self.stats.retry()

            if self.last_pong == 0.0 and not self.hinted and now - self.started > 5.0:
                self.hinted = True
                log("no answer from the car yet: is it powered (its Pico LED on = joined the hotspot), "
                    "and is this laptop on the same hotspot?")
            if up != self.link_up:
                self.link_up = up
                log("LINK UP" if up else "LINK DOWN (car off or out of hotspot range?)")
                self.stats.link(up, self.addr[0] if self.addr else "")

    def close(self):
        self.running = False
        self.thread.join(timeout=1)
        self.sock.close()


# ---------------------------------------------------------------- stats + leaderboard

class Stats:
    """Everything the web pages show. Written by the main loop and the link
    thread, read by the web server thread, so one lock around all of it.

    A run starts when the car leaves LISTEN for IDLE ("go car" accepted) and
    ends at WON. A button reset (back to INERT/LISTEN) throws the run away.
    """
    LOST_AFTER_S = 1.0        # a ping with no PONG after this long counts as lost

    def __init__(self, mode, thresholds):
        self.lock = threading.Lock()
        self.mode = mode                       # "car" or "offline"
        self.thresholds = thresholds           # {"all", "forward"}: drawn on the confidence chart
        self.on_win = None                     # called (outside the lock) when a run ends at WON
        self.counts = dict(sent=0, page=0, acked=0, retries=0, no_ack=0, low=0, rejected=0, ignored=0)
        self.events = deque(maxlen=40)         # recognition log, newest last
        self.n_events = 0
        self.ack_ms = deque(maxlen=30)
        self.early_acks = {}                   # seq -> ack text, for an ACK faster than the event
        self.pings = OrderedDict()             # seq -> [sent time, rtt ms or None]
        self.level_db = -90.0
        self.heard = ""
        self.state = "?"
        self.link_up = False
        self.car_addr = ""
        self.run = None                        # {"t0", "cmds"} while a run is on
        self.last_run = None                   # {"time_s", "cmds", "id"} of the last finished run
        self.board = self._load_board()

    # ---- leaderboard file
    @staticmethod
    def _load_board():
        try:
            with open(LEADERBOARD_FILE, encoding="utf-8") as f:
                board = json.load(f)
            return board if isinstance(board, list) else []
        except (OSError, ValueError):
            return []

    def _save_board(self):
        try:
            with open(LEADERBOARD_FILE, "w", encoding="utf-8") as f:
                json.dump(self.board, f, indent=1)
        except OSError as e:
            log(f"could not save the leaderboard: {e}")

    def set_name(self, entry_id, name):
        name = "".join(ch for ch in str(name) if ch.isprintable()).strip()[:16]
        with self.lock:
            for e in self.board:
                if e["id"] == entry_id:
                    e["name"] = name
                    self._save_board()
                    return True
        return False

    # ---- called by the link thread
    def car_state(self, old, new):
        won = False
        with self.lock:
            self.state = new
            if old == "LISTEN" and new == "IDLE":
                self.run = {"t0": time.monotonic(), "cmds": 0}
                self.last_run = None
            elif self.run and new == "WON":
                t = time.monotonic() - self.run["t0"]
                entry = {"id": max((e["id"] for e in self.board), default=0) + 1,
                         "name": "Autopilot" if self.run.get("autopilot") else "",
                         "time_s": round(t, 2), "cmds": self.run["cmds"],
                         "date": time.strftime("%Y-%m-%d %H:%M")}
                self.board.append(entry)
                self._save_board()
                self.last_run = {"time_s": entry["time_s"], "cmds": entry["cmds"], "id": entry["id"]}
                self.run = None
                won = True
            elif self.run and new in ("INERT", "LISTEN"):
                self.run = None
        if won:
            log(f"RUN FINISHED in {self.last_run['time_s']:.1f} s with {self.last_run['cmds']} commands")
            if self.on_win:
                self.on_win()

    def autopilot_run(self):
        """The camera autopilot is driving this run: it goes on the leaderboard as "Autopilot"."""
        with self.lock:
            if self.run:
                self.run["autopilot"] = True

    def link(self, up, addr):
        with self.lock:
            self.link_up, self.car_addr = up, addr

    def ping_sent(self, seq):
        with self.lock:
            self.pings[seq] = [time.monotonic(), None]
            while len(self.pings) > 150:
                self.pings.popitem(last=False)

    def pong(self, seq):
        with self.lock:
            p = self.pings.get(seq)
            if p and p[1] is None:
                p[1] = (time.monotonic() - p[0]) * 1000

    def _ack_text(self, seq, text):
        for e in self.events:
            if e["seq"] == seq:
                e["ack"] = text
                return
        if len(self.early_acks) > 50:    # ACKs for events already scrolled out
            self.early_acks.clear()
        self.early_acks[seq] = text      # ACK beat the main loop's event() call

    def acked(self, seq, ms, tries):
        with self.lock:
            self.counts["acked"] += 1
            self.ack_ms.append(ms)
            self._ack_text(seq, f"{ms:.0f} ms" + (f" (try {tries})" if tries > 1 else ""))

    def no_ack(self, seq):
        with self.lock:
            self.counts["no_ack"] += 1
            self._ack_text(seq, "no ACK")

    def retry(self):
        with self.lock:
            self.counts["retries"] += 1

    # ---- called by the main loop
    def level(self, rms):
        db = 20 * math.log10(max(rms, 1.0) / 32768)
        with self.lock:   # fast attack, slow release, like a VU meter
            self.level_db = db if db > self.level_db else max(db, self.level_db - 6)

    def heard_text(self, text):
        with self.lock:
            self.heard = text

    def event(self, cmd, conf, result, detail="", seq=None):
        """result: sent | page | low | rejected | ignored"""
        with self.lock:
            self.n_events += 1
            if result in self.counts:
                self.counts[result] += 1
            if result == "sent" and self.run and cmd in ("forward", "left", "right", "stop"):
                self.run["cmds"] += 1
            self.events.append({"id": self.n_events, "time": time.strftime("%H:%M:%S"),
                                "cmd": cmd, "conf": round(conf, 2), "result": result,
                                "detail": detail, "seq": seq, "ack": self.early_acks.pop(seq, None)})

    def snapshot(self):
        now = time.monotonic()
        with self.lock:
            done = [p for p in self.pings.values() if p[1] is not None or now - p[0] > self.LOST_AFTER_S]
            lost = sum(1 for p in done if p[1] is None)
            rtts = [round(p[1], 1) if p[1] is not None else None for p in done[-100:]]
            board = sorted(self.board, key=lambda e: e["time_s"])
            last = dict(self.last_run) if self.last_run else None
            if last:
                last["name"] = next((e["name"] for e in self.board if e["id"] == last["id"]), "")
            return {
                "mode": self.mode,
                "thresholds": self.thresholds,
                "state": self.state,
                "link": {"up": self.link_up, "addr": self.car_addr,
                         "rtt": next((r for r in reversed(rtts) if r is not None), None),
                         "loss": round(100 * lost / len(done), 1) if done else None,
                         "rtts": rtts},
                "mic_db": round(self.level_db, 1),
                "heard": self.heard,
                "counts": dict(self.counts),
                "ack_avg": round(sum(self.ack_ms) / len(self.ack_ms)) if self.ack_ms else None,
                "events": list(self.events),
                "run": ({"active": True, "elapsed": now - self.run["t0"], "cmds": self.run["cmds"]}
                        if self.run else {"active": False}),
                "last_run": last,
                "board": board[:10],
                "rank": (next(i for i, e in enumerate(board, 1) if e["id"] == self.last_run["id"])
                         if self.last_run else None),
            }


# ---------------------------------------------------------------- easter egg

_last_clip = None


def secret_clips():
    try:
        return sorted(f for f in os.listdir(SECRET_DIR) if f.lower().endswith(SECRET_TYPES))
    except OSError:
        return []


def play_secret_clip(web):
    """Play a random clip from Secert_Folder, never the same one twice in a row.
    Full screen in its own browser window when there is one, else the default player.
    Returns the clip's name, or None."""
    global _last_clip
    clips = secret_clips()
    if not clips:
        return None
    choices = [c for c in clips if c != _last_clip] or clips
    _last_clip = random.choice(choices)
    if web and web.browser:
        web.show_clip(_last_clip)
    elif sys.platform == "win32":
        os.startfile(os.path.join(SECRET_DIR, _last_clip))
    else:
        subprocess.Popen(["open" if sys.platform == "darwin" else "xdg-open",
                          os.path.join(SECRET_DIR, _last_clip)],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return _last_clip


# ---------------------------------------------------------------- pop-up pages

def find_app_browser():
    """Edge or Chrome, which can open a page as its own window (--app) with no tabs or address bar."""
    candidates = [
        r"%ProgramFiles(x86)%\Microsoft\Edge\Application\msedge.exe",
        r"%ProgramFiles%\Microsoft\Edge\Application\msedge.exe",
        r"%ProgramFiles%\Google\Chrome\Application\chrome.exe",
        r"%LocalAppData%\Google\Chrome\Application\chrome.exe",
    ]
    for c in candidates:
        p = os.path.expandvars(c)
        if os.path.isfile(p):
            return p
    for name in ("msedge", "google-chrome", "chromium", "chrome"):
        p = shutil.which(name)
        if p:
            return p
    return None


def maximize_window(title_part, timeout_s=6.0):
    """Windows only: maximize and raise the window whose title contains title_part
    as soon as it shows up. (Edge ignores --start-maximized when it is already running.)"""
    if sys.platform != "win32":
        return
    import ctypes
    from ctypes import wintypes
    user32 = ctypes.windll.user32
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def collect(hwnd, _):
        if user32.IsWindowVisible(hwnd):
            buf = ctypes.create_unicode_buffer(256)
            user32.GetWindowTextW(hwnd, buf, 256)
            if title_part in buf.value:
                found.append(hwnd)
        return True

    end = time.monotonic() + timeout_s
    while time.monotonic() < end:
        found.clear()
        user32.EnumWindows(collect, 0)
        new = [h for h in found if not user32.IsZoomed(h)]   # an older window may already be maximized
        if new:
            for h in new:
                user32.ShowWindow(h, 3)                      # SW_MAXIMIZE
                user32.SetForegroundWindow(h)
            return
        time.sleep(0.1)


class WebPages:
    """Serves web/ on localhost and pops the pages up as windows.

    Each pop-up gets a window number. A page asks for /api/state every few
    hundred ms and closes itself when a newer window of the same page exists,
    so saying "dashboard" twice gives one fresh window in front, not two.
    """
    FILES = {"/help": "help.html", "/dashboard": "dashboard.html", "/clip": "clip.html",
             "/camera": "camera.html", "/markers": "markers.html",
             "/style.css": "style.css", "/common.js": "common.js"}
    TITLES = {"help": "Voice Car · How to play", "dashboard": "Voice Car · Live dashboard",
              "camera": "Voice Car · Camera autopilot"}
    TYPES = {".html": "text/html", ".css": "text/css", ".js": "application/javascript",
             ".mp4": "video/mp4", ".webm": "video/webm", ".mkv": "video/x-matroska",
             ".mov": "video/quicktime", ".avi": "video/x-msvideo",
             ".mp3": "audio/mpeg", ".wav": "audio/wav", ".m4a": "audio/mp4"}
    # The clip window runs in its own browser profile, so it is a fresh browser
    # process that takes these flags: full screen, and sound without a click first.
    CLIP_PROFILE = os.path.join(tempfile.gettempdir(), "voicecar-clip-player")
    CLIP_FLAGS = ["--no-first-run", "--no-default-browser-check",
                  "--autoplay-policy=no-user-gesture-required", "--start-fullscreen"]

    def __init__(self, stats, port):
        self.stats = stats
        self.port = port
        self.windows = {"help": 0, "dashboard": 0, "clip": 0, "camera": 0}
        self.camera = None              # CameraAutopilot, set by main() when the camera is on
        self.link = None
        self.last_popup = {}
        self.browser = find_app_browser()
        self.server = ThreadingHTTPServer(("127.0.0.1", port), self._handler())
        self.server.daemon_threads = True
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def url(self, page):
        return f"http://127.0.0.1:{self.port}/{page}"

    def show(self, page):
        now = time.monotonic()
        if now - self.last_popup.get(page, 0.0) < 2.0:
            return                      # said twice in a row
        self.last_popup[page] = now
        self.windows[page] += 1
        url = f"{self.url(page)}?w={self.windows[page]}"
        if self.browser:
            subprocess.Popen([self.browser, f"--app={url}", "--start-maximized"],
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            threading.Thread(target=maximize_window, args=(self.TITLES[page],), daemon=True).start()
        else:
            webbrowser.open_new(url)

    def show_clip(self, name):
        """Full-screen window that plays the clip and closes itself at the end (or on Esc)."""
        self.windows["clip"] += 1
        url = f"{self.url('clip')}?w={self.windows['clip']}&name={urllib.parse.quote(name)}"
        subprocess.Popen([self.browser, f"--user-data-dir={self.CLIP_PROFILE}", *self.CLIP_FLAGS,
                          f"--app={url}"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def _handler(self):
        web = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *args):    # keep the console for the recognizer
                pass

            def _send(self, code, body, ctype):
                self.send_response(code)
                self.send_header("Content-Type", ctype + "; charset=utf-8")
                self.send_header("Cache-Control", "no-store")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def _send_clip(self, name):
                """A clip from Secert_Folder, with Range support (the video element seeks with it)."""
                if name not in secret_clips():     # only plain names from the folder
                    self._send(404, b"not found", "text/plain")
                    return
                path = os.path.join(SECRET_DIR, name)
                size = os.path.getsize(path)
                start, end = 0, size - 1
                rng = self.headers.get("Range", "")
                if rng.startswith("bytes="):
                    a, _, b = rng[6:].split(",")[0].partition("-")
                    try:
                        if a:
                            start, end = int(a), (int(b) if b else size - 1)
                        else:
                            start = max(size - int(b), 0)
                    except ValueError:
                        start, end = 0, size - 1
                    end = min(end, size - 1)
                    if start > end:
                        self.send_response(416)
                        self.send_header("Content-Range", f"bytes */{size}")
                        self.end_headers()
                        return
                    self.send_response(206)
                    self.send_header("Content-Range", f"bytes {start}-{end}/{size}")
                else:
                    self.send_response(200)
                self.send_header("Content-Type", web.TYPES.get(os.path.splitext(name)[1].lower(),
                                                               "application/octet-stream"))
                self.send_header("Accept-Ranges", "bytes")
                self.send_header("Content-Length", str(end - start + 1))
                self.end_headers()
                try:
                    with open(path, "rb") as f:
                        f.seek(start)
                        left = end - start + 1
                        while left > 0:
                            chunk = f.read(min(65536, left))
                            if not chunk:
                                break
                            self.wfile.write(chunk)
                            left -= len(chunk)
                except (ConnectionError, OSError):
                    pass                            # the player closed the request early

            def do_GET(self):
                path = self.path.split("?")[0]
                if path == "/":
                    path = "/help"
                if path.startswith("/secret/"):
                    self._send_clip(urllib.parse.unquote(path[len("/secret/"):]))
                    return
                if path == "/api/state":
                    snap = web.stats.snapshot()
                    snap["windows"] = dict(web.windows)
                    self._send(200, json.dumps(snap).encode(), "application/json")
                    return
                if path.startswith("/cam/") or path == "/api/vision":
                    self._camera_get(path)
                    return
                name = web.FILES.get(path)
                if name is None:
                    self._send(404, b"not found", "text/plain")
                    return
                with open(os.path.join(WEB_DIR, name), "rb") as f:
                    self._send(200, f.read(), web.TYPES[os.path.splitext(name)[1]])

            def _camera_get(self, path):
                cam = web.camera
                if cam is None:
                    self._send(503, b"camera autopilot is off (see the voice_bridge console)", "text/plain")
                elif path == "/api/vision":
                    with web.stats.lock:
                        state, link_up = web.stats.state, web.stats.link_up
                    snap = {"vision": cam.snapshot(), "state": state, "link_up": link_up,
                            "windows": dict(web.windows)}
                    self._send(200, json.dumps(snap).encode(), "application/json")
                elif path == "/cam/qr.svg":
                    self._send(200, cam.qr().encode(), "image/svg+xml")
                elif path in ("/cam/top.jpg", "/cam/view.jpg"):
                    data = cam.vision.jpeg("top" if path == "/cam/top.jpg" else "view")
                    if data is None:
                        self._send(404, b"no picture yet", "text/plain")
                    else:
                        self.send_response(200)
                        self.send_header("Content-Type", "image/jpeg")
                        self.send_header("Cache-Control", "no-store")
                        self.send_header("Content-Length", str(len(data)))
                        self.end_headers()
                        self.wfile.write(data)
                else:
                    self._send(404, b"not found", "text/plain")

            def do_POST(self):
                if self.path == "/api/camera":
                    try:
                        n = int(self.headers.get("Content-Length", 0))
                        action = json.loads(self.rfile.read(min(n, 1000))).get("action", "")
                    except (ValueError, AttributeError):
                        action = ""
                    if web.camera is None:
                        ok, msg = False, "camera autopilot is off"
                    else:
                        ok, msg = web.camera.action(action)
                    self._send(200, json.dumps({"ok": ok, "msg": msg}).encode(), "application/json")
                    return
                if self.path != "/api/name":
                    self._send(404, b"not found", "text/plain")
                    return
                try:
                    n = int(self.headers.get("Content-Length", 0))
                    body = json.loads(self.rfile.read(min(n, 1000)))
                    ok = web.stats.set_name(int(body["id"]), body["name"])
                except (ValueError, KeyError, TypeError):
                    ok = False
                self._send(200 if ok else 400, b"{}", "application/json")

        return Handler


# ---------------------------------------------------------------- main

TUNE_RANGES = {"speed": (1, 100), "left": (100, 3000), "right": (100, 3000), "turn": (100, 3000)}
TUNE_HELP = "type: speed <1-100>, left <ms>, right <ms>, turn <ms> (both turns), tune (show the values)"
CAM_HELP = ("camera: camera (open the page), ap (start the autopilot), ap stop, ap scan (trace the tape again), "
            "ap show, ap <setting> <value>")


def read_tune_commands(link, cam=None, web=None):
    """Calibration typed in this terminal -> TUNE over WiFi. The car keeps the value
    until it reboots and answers with all its current values. Also the camera
    autopilot's commands (CAM_HELP)."""
    while True:
        try:
            parts = input().lower().split()
        except (EOFError, OSError):
            return                   # no keyboard (e.g. started from a script)
        if not parts:
            continue
        if parts[0] in ("camera", "ap"):
            if cam is None:
                log("  the camera autopilot is off")
            elif parts == ["camera"]:
                if web:
                    web.show("camera")
                log(f"  phone link: {cam.url()}")
            elif parts == ["ap"]:
                cam.action("autopilot")
            elif parts == ["ap", "stop"]:
                cam.action("stop")
            elif parts == ["ap", "scan"]:
                cam.action("rescan")
            elif parts == ["ap", "show"]:
                snap = cam.ap.snapshot()
                log(f"  settings {snap['tune']}  learned {snap['learn']}")
            elif len(parts) == 3:
                try:
                    ok, msg = cam.ap.set_tune(parts[1], parts[2])
                except ValueError:
                    ok, msg = False, "not a number"
                log("  " + msg)
            else:
                log("  " + CAM_HELP)
            continue
        if link is None:
            continue
        if parts == ["tune"]:
            link.send_reliable("TUNE show 0")
        elif len(parts) == 2 and parts[0] in TUNE_RANGES and parts[1].isdigit():
            lo, hi = TUNE_RANGES[parts[0]]
            value = int(parts[1])
            if lo <= value <= hi:
                link.send_reliable(f"TUNE {parts[0]} {value}")
            else:
                log(f"  {parts[0]} must be {lo}..{hi}")
        else:
            log("  " + TUNE_HELP)
            if cam is not None:
                log("  " + CAM_HELP)


def list_mics():
    default_in = sd.default.device[0]
    for i, d in enumerate(sd.query_devices()):
        if d["max_input_channels"] > 0:
            mark = "*" if i == default_in else " "
            print(f"{mark} {i:3d}  {d['name']}  ({int(d['default_samplerate'])} Hz)")
    print("* = default. use --mic <number>")


def open_stream(device, audio_q):
    def callback(indata, frames, t, status):
        audio_q.put(bytes(indata))

    for rate in (SAMPLE_RATE, None):
        if rate is None:
            rate = int(sd.query_devices(device, "input")["default_samplerate"])
        try:
            stream = sd.RawInputStream(samplerate=rate, blocksize=rate * BLOCK_MS // 1000,
                                       device=device, dtype="int16", channels=1,
                                       callback=callback)
            return stream, rate
        except sd.PortAudioError:
            continue
    sys.exit("could not open the microphone, try another --mic")


class _WavStream:
    """Stands in for the mic stream: pushes the file in real time, then ends with None."""

    def __init__(self, path, audio_q):
        import wave
        self.wf = wave.open(path, "rb")
        if self.wf.getnchannels() != 1 or self.wf.getsampwidth() != 2:
            sys.exit("--wav needs a 16-bit mono file")
        self.rate = self.wf.getframerate()
        self.q = audio_q

    def _run(self):
        block = self.rate * BLOCK_MS // 1000
        while True:
            data = self.wf.readframes(block)
            if not data:
                break
            self.q.put(data)
            time.sleep(BLOCK_MS / 1000)
        self.q.put(b"\0" * self.rate)   # 1 s of silence so the last word is finalised
        self.q.put(None)

    def __enter__(self):
        threading.Thread(target=self._run, daemon=True).start()
        return self

    def __exit__(self, *exc):
        self.wf.close()


def wav_source(path, audio_q):
    s = _WavStream(path, audio_q)
    return s, s.rate


def rms_level(data):
    n = len(data) // 2
    if n == 0:
        return 0.0
    samples = struct.unpack(f"<{n}h", data)
    return math.sqrt(sum(s * s for s in samples) / n)


def main():
    ap = argparse.ArgumentParser(description="voice car: laptop speech recognition -> Pico W")
    ap.add_argument("--list-mics", action="store_true", help="list input devices and exit")
    ap.add_argument("--mic", type=int, default=None, help="input device number (see --list-mics)")
    ap.add_argument("--model", default=DEFAULT_MODEL, help="path to the vosk model folder")
    ap.add_argument("--threshold", type=float, default=0.60, help="min confidence to send a command")
    ap.add_argument("--forward-threshold", type=float, default=0.50,
                    help="min confidence for forward (it scores lower than the other words)")
    ap.add_argument("--host", default=None, help="car address (default: find it on the hotspot)")
    ap.add_argument("--port", type=int, default=4210, help="car UDP port")
    ap.add_argument("--offline", action="store_true", help="recognition only, don't talk to the car")
    ap.add_argument("--level", action="store_true", help="print the mic level every second")
    ap.add_argument("--wav", help="feed a 16-bit mono .wav file instead of the mic (for testing)")
    ap.add_argument("--web-port", type=int, default=8765, help="local port of the tutorial/dashboard pages")
    ap.add_argument("--no-web", action="store_true", help="no pages, no pop-ups")
    ap.add_argument("--cam-port", type=int, default=8766, help="https port the phone camera connects to")
    ap.add_argument("--no-camera", action="store_true", help="no camera autopilot")
    args = ap.parse_args()
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(errors="replace")    # Windows console: never die on a "°" or "→"

    if args.list_mics:
        list_mics()
        return

    audio_q = queue.Queue()
    if args.wav:
        stream, rate = wav_source(args.wav, audio_q)
        mic_name = f"file {os.path.basename(args.wav)}"
    else:
        stream, rate = open_stream(args.mic, audio_q)
        mic_name = sd.query_devices(args.mic if args.mic is not None else sd.default.device[0])["name"]
    rec = Recognizer(args.model, rate)
    stats = Stats("offline" if args.offline else "car",
                  {"all": args.threshold, "forward": args.forward_threshold})
    web = None
    if not args.no_web:
        try:
            web = WebPages(stats, args.web_port)
            stats.on_win = lambda: web.show("help")    # show the time and the leaderboard
        except OSError as e:
            log(f"pages off: port {args.web_port} busy ({e}); try --web-port")
    link = None if args.offline else CarLink(args.host, args.port, stats)
    cam = None
    if web and not args.no_camera:
        try:
            from autopilot import CameraAutopilot
            cam = CameraAutopilot(link, args.cam_port, local_ipv4, stats)
            web.camera = cam
        except ImportError as e:
            log(f"camera autopilot off: {e} (pip install -r requirements.txt)")
        except OSError as e:
            log(f"camera autopilot off: port {args.cam_port} busy ({e}); try --cam-port")

    where = "offline" if args.offline else (f"car at {args.host}:{args.port}" if args.host
                                             else f"car: searching the hotspot, port {args.port}")
    log(f"mic: {mic_name} @ {rate} Hz, threshold {args.threshold:.2f} "
        f"(forward {args.forward_threshold:.2f}), {where}")
    log("say: go car / forward / left / right / stop   (ctrl+c to quit)")
    if web:
        log(f'say "tutorial" for how to play + leaderboard ({web.url("help")}), '
            f'"dashboard" for live stats ({web.url("dashboard")})')
    if cam:
        log(f'say "camera" for the camera autopilot (phone link {cam.url()}), then "autopilot"')
    if link:
        log("calibration: " + TUNE_HELP)
    if link or cam:
        threading.Thread(target=read_tune_commands, args=(link, cam, web), daemon=True).start()

    stop_sent = False         # stop already sent from a partial in this utterance
    last_sent = ("", 0.0)
    pending = []              # (command, deadline) waiting for the free recognizer to agree
    level_peak, next_level = 0.0, time.monotonic() + 1

    def car_listening():
        """Is the car waiting for "go car"? Then any other speech is a wrong phrase (3 beeps)."""
        return link is not None and link.state == "LISTEN"

    def send(cmd, conf, how):
        nonlocal last_sent
        now = time.monotonic()
        if cmd == last_sent[0] and now - last_sent[1] < 0.8:
            log(f"  (duplicate {cmd}, skipped)")
            return
        last_sent = (cmd, now)
        score = int(round(conf * 100))
        if cam is not None and cam.ap.running and cmd in CAR_CMDS:
            cam.ap.cancel(f'the player said "{cmd}"')     # a voice command always wins
        if cmd == AUTOPILOT_CMD:            # laptop-only: start the camera autopilot
            if cam is None:
                ok, msg = False, "the camera autopilot is off"
            else:
                ok, msg = cam.action("autopilot")
                if web:
                    web.show("camera")
            log(f"  >>> AUTOPILOT ({score}%) [{how}] {msg}")
            stats.event(cmd, conf, "auto" if ok else "rejected", msg)
        elif cmd == SECRET_CMD:               # laptop-only easter egg
            clip = play_secret_clip(web)
            log(f"  >>> DOMAIN EXPANSION ({score}%) [{how}] " + (f"playing {clip}" if clip else "no clips found"))
            stats.event(cmd, conf, "egg", clip or "no clips in Secert_Folder")
        elif cmd in LOCAL_PAGES:            # laptop-only: pop up the page, the car never sees it
            log(f"  >>> {cmd.upper()} ({score}%) [{how}] opens the {LOCAL_PAGES[cmd]} page")
            stats.event(cmd, conf, "page", "opened the page" if web else "pages are off")
            if web:
                web.show(LOCAL_PAGES[cmd])
        elif link is None:
            log(f"  >>> {cmd.upper()} ({score}%) [{how}]")
            stats.event(cmd, conf, "sent", how)
        else:
            seq = link.send_reliable(f"CMD {cmd} {score}")
            log(f"  >>> {cmd.upper()} ({score}%) [{how}] seq {seq}")
            stats.event(cmd, conf, "sent", how, seq)

    try:
        with stream:
            while True:
                data = audio_q.get()
                if data is None:            # end of --wav file
                    time.sleep(0.6)         # let the last ACKs arrive
                    break
                rms = rms_level(data) if (args.level or web) else 0.0
                if web:
                    stats.level(rms)
                if args.level:
                    level_peak = max(level_peak, rms)
                    if time.monotonic() >= next_level:
                        bar = "#" * min(50, int(level_peak / 200))
                        log(f"level {level_peak:6.0f} {bar}")
                        level_peak, next_level = 0.0, time.monotonic() + 1

                out = rec.feed(data)

                if out is not None and out[0] == "final":
                    _, cmds, text = out
                    desc = ", ".join(f"{c['cmd']} {c['conf']:.2f}" for c in cmds)
                    log(f'heard "{text}" -> {desc}')
                    stats.heard_text(text)
                    # commands are said on their own. If other speech ([unk]) is in
                    # the same utterance it's probably conversation ("...right now...").
                    in_sentence = any(c["cmd"] == "unknown" for c in cmds)
                    if in_sentence and car_listening():
                        # waiting for "go car" and this wasn't a clean "go car": wrong
                        # phrase, if the free recognizer heard real words (not noise)
                        span = {"cmd": "unknown", "conf": 1.0,
                                "start": cmds[0]["start"], "end": cmds[-1]["end"]}
                        pending.append((span, time.monotonic() + VERIFY_WAIT_S))
                        stop_sent = False
                        continue
                    for c in cmds:
                        if c["cmd"] == "unknown":
                            continue
                        # stop is still allowed in a sentence: a false stop is harmless, a missed one isn't
                        if in_sentence and c["cmd"] != "stop":
                            log(f"  ignored {c['cmd']}: said inside other speech")
                            stats.event(c["cmd"], c["conf"], "ignored", "inside other speech")
                            continue
                        if c["cmd"] == "stop" and stop_sent:
                            stop_sent = False          # already sent from the partial
                            continue
                        need = args.forward_threshold if c["cmd"] == "forward" else args.threshold
                        if c["conf"] < need:
                            log(f"  ignored {c['cmd']} (conf {c['conf']:.2f} < {need:.2f})")
                            stats.event(c["cmd"], c["conf"], "low", f"below {need:.2f}")
                            continue
                        # stop is never held back for confirmation: the free recognizer
                        # sometimes hears a real "stop" as "top", and a missed stop is
                        # the one dangerous failure (a false stop just halts the car)
                        if c["cmd"] == "stop":
                            send("stop", c["conf"], "final")
                        else:
                            pending.append((c, time.monotonic() + VERIFY_WAIT_S))
                    stop_sent = False

                # fast stop: grammar partial ends in a lone "stop" (no [unk]
                # chatter around it, which caused a false stop in test 1)
                words = rec.partial.split()
                if not stop_sent and words and words[-1] == "stop" and "[unk]" not in words:
                    stop_sent = True
                    send("stop", 1.0, "partial")

                # commands waiting for the free recognizer to confirm them
                for item in list(pending):
                    c, deadline = item
                    ok, heard = rec.check(c)
                    if ok is None:
                        if time.monotonic() < deadline:
                            continue
                        ok, heard = rec.check_partial(c["cmd"])
                    pending.remove(item)
                    if ok:
                        send(c["cmd"], c["conf"], "confirmed" if c["cmd"] != "unknown" else "wrong phrase")
                    elif c["cmd"] == "unknown":
                        log("  ignored: noise, no words heard")
                    else:
                        log(f'  rejected {c["cmd"]}: full transcript heard "{heard}"')
                        stats.event(c["cmd"], c["conf"], "rejected", f'full transcript: "{heard}"')
                        if c["cmd"] == "go_car" and car_listening():
                            send("unknown", 1.0, "wrong phrase")   # e.g. "go far": 3 beeps
    except KeyboardInterrupt:
        log("bye")
    finally:
        if link:
            link.close()


if __name__ == "__main__":
    main()
