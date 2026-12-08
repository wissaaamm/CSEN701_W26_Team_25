"""Voice bridge for the Team 25 voice car (CSEN701 MS3).

Laptop mic -> Vosk (offline, grammar limited to our commands) -> UDP to the Pico W.

    python voice_bridge.py --list-mics
    python voice_bridge.py --offline            # just test recognition, no car needed
    python voice_bridge.py                      # laptop joined to the TEAM25-CAR wifi

Protocol (see docs/LAPTOP_AI.md):
    laptop -> pico   CMD <word> <score> <seq>  |  PING <seq>  |  RESET <seq>
    pico -> laptop   ACK <seq>  |  PONG <seq>  |  STATE <name>  |  STATUS ...  |  ERR ...
"""
import argparse
import json
import math
import os
import queue
import socket
import struct
import sys
import threading
import time

import sounddevice as sd
from vosk import KaldiRecognizer, Model, SetLogLevel

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_MODEL = os.path.join(HERE, "models", "vosk-model-small-en-us-0.15")

# phrase the recognizer may return -> command name sent to the car
PHRASES = {
    "go car": "go_car",
    "forward": "forward",
    "left": "left",
    "right": "right",
    "stop": "stop",
}
GRAMMAR = list(PHRASES) + ["[unk]"]

# Words the full-vocabulary recognizer must hear for a command to be accepted.
# The grammar recognizer forces sound-alikes onto commands (light -> right,
# for -> forward, top -> stop, go far -> go car), the free one doesn't.
CONFIRM = {
    "forward": {"forward", "forwards", "foreword"},
    "left": {"left"},
    "right": {"right"},
    "stop": {"stop", "stops", "stopped", "stopping"},   # only used by --compare checks; stop isn't verified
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

def parse_words(words, strict_go_car=False):
    """Turn the grammar recognizer's words into commands:
    [{"cmd", "conf", "start", "end"}], e.g. go + car -> go_car.

    In the first voice test (2026-12-08) "car" was often dropped, so a lone
    "go" also counts as go_car unless strict_go_car is set.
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
        elif w["word"] == "go" and not strict_go_car:
            item["cmd"] = "go_car"
        elif w["word"] in PHRASES:
            item["cmd"] = PHRASES[w["word"]]
        out.append(item)
        i += 1
    return out


def agrees(cmd, heard):
    """Does the free transcript (list of words) back up this command?"""
    if cmd == "unknown":
        return True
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

    def __init__(self, model_path, rate, verify=True, compare=False, strict_go_car=False):
        SetLogLevel(-1)
        if not os.path.isdir(model_path):
            sys.exit(f"vosk model not found: {model_path} (see voice_recognition/README.md)")
        self.compare = compare
        self.strict_go_car = strict_go_car
        self.model = Model(model_path)
        self.rec = KaldiRecognizer(self.model, rate, json.dumps(GRAMMAR))
        self.rec.SetWords(True)
        self.partial = ""                 # grammar partial
        self.free = None
        self.free_words = []              # recent finished words (with times)
        self.free_partial = ""
        if verify or compare:
            self.free = KaldiRecognizer(self.model, rate)
            self.free.SetWords(True)

    def feed(self, data):
        """Feed one audio block. Returns ('final', cmds, text), ('partial', text) or None."""
        if self.free is not None:
            if self.free.AcceptWaveform(data):
                words = json.loads(self.free.Result()).get("result", [])
                self.free_words = (self.free_words + words)[-40:]
                self.free_partial = ""
                if self.compare and words:
                    log("  free: " + " ".join(f"{w['word']}({w['conf']:.2f})" for w in words))
            else:
                self.free_partial = json.loads(self.free.PartialResult()).get("partial", "")

        if self.rec.AcceptWaveform(data):
            res = json.loads(self.rec.Result())
            self.partial = ""
            text = res.get("text", "")
            if not text:
                return None
            return "final", parse_words(res.get("result", []), self.strict_go_car), text

        partial = json.loads(self.rec.PartialResult()).get("partial", "")
        if partial != self.partial:
            self.partial = partial
            if partial:
                if self.compare and "stop" in partial.split():
                    log(f'  partial: "{partial}" (free: "{self.free_partial}")')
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

class CarLink:
    RESEND_S = 0.10
    MAX_TRIES = 5
    PING_S = 0.20
    LINK_TIMEOUT_S = 1.0

    def __init__(self, host, port):
        self.addr = (host, port)
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind(("", 0))
        self.sock.settimeout(0.02)
        self.seq = 0
        self.pending = {}            # seq -> [msg, tries, next_send, first_send]
        self.lock = threading.Lock()
        self.last_pong = 0.0
        self.link_up = False
        self.send_errors = 0
        self.started = time.monotonic()
        self.hinted = False
        self.running = True
        self.thread = threading.Thread(target=self._loop, daemon=True)
        self.thread.start()

    def _next_seq(self):
        with self.lock:
            self.seq += 1
            return self.seq

    def _raw_send(self, msg):
        try:
            self.sock.sendto(msg.encode(), self.addr)
        except OSError:
            self.send_errors += 1    # not on the car's wifi yet, keep trying

    def send_reliable(self, msg_no_seq):
        seq = self._next_seq()
        msg = f"{msg_no_seq} {seq}"
        now = time.monotonic()
        with self.lock:
            self.pending[seq] = [msg, 1, now + self.RESEND_S, now]
        self._raw_send(msg)
        return seq

    def _handle(self, line):
        parts = line.split()
        if not parts:
            return
        kind = parts[0]
        if kind == "ACK" and len(parts) >= 2 and parts[1].isdigit():
            with self.lock:
                item = self.pending.pop(int(parts[1]), None)
            if item:
                ms = (time.monotonic() - item[3]) * 1000
                log(f"  ack {parts[1]} ({ms:.0f} ms, try {item[1]})")
        elif kind == "PONG":
            self.last_pong = time.monotonic()
        elif kind in ("STATE", "ERR"):
            log(f"CAR {line}")
        elif kind == "STATUS":
            pass                     # too chatty to print every 500 ms
        else:
            log(f"CAR ? {line}")

    def _loop(self):
        next_ping = 0.0
        while self.running:
            try:
                data, _ = self.sock.recvfrom(256)
                self._handle(data.decode(errors="replace").strip())
            except socket.timeout:
                pass
            except OSError:
                time.sleep(0.02)

            now = time.monotonic()
            if now >= next_ping:
                self._raw_send(f"PING {self._next_seq()}")
                next_ping = now + self.PING_S

            with self.lock:
                for seq, item in list(self.pending.items()):
                    if now < item[2]:
                        continue
                    if item[1] >= self.MAX_TRIES:
                        del self.pending[seq]
                        log(f"  NO ACK for '{item[0]}' after {self.MAX_TRIES} tries")
                        continue
                    item[1] += 1
                    item[2] = now + self.RESEND_S
                    self._raw_send(item[0])

            up = now - self.last_pong < self.LINK_TIMEOUT_S
            if not up and not self.hinted and now - self.started > 3.0:
                self.hinted = True
                log("no answer from the car yet: is it on, and is this laptop on the TEAM25-CAR wifi?")
            if up != self.link_up:
                self.link_up = up
                log("LINK UP" if up else "LINK DOWN (is the laptop on the TEAM25-CAR wifi?)")

    def close(self):
        self.running = False
        self.thread.join(timeout=1)
        self.sock.close()


# ---------------------------------------------------------------- main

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
    ap.add_argument("--threshold", type=float, default=0.70, help="min confidence to send a command")
    ap.add_argument("--send-unknown", action="store_true", help="also send confident [unk] as 'unknown'")
    ap.add_argument("--no-fast-stop", action="store_true", help="don't send stop from partial results")
    ap.add_argument("--host", default="192.168.4.1", help="Pico W address")
    ap.add_argument("--port", type=int, default=4210, help="Pico W UDP port")
    ap.add_argument("--offline", action="store_true", help="recognition only, don't talk to the car")
    ap.add_argument("--level", action="store_true", help="print the mic level every second")
    ap.add_argument("--wav", help="feed a 16-bit mono .wav file instead of the mic (for testing)")
    ap.add_argument("--strict-go-car", action="store_true",
                    help='require both words "go car" (default: "go" alone is enough)')
    ap.add_argument("--compare", action="store_true",
                    help="also print the full-vocabulary transcript (for tuning)")
    ap.add_argument("--no-verify", action="store_true",
                    help="don't require the full-vocabulary recognizer to agree (faster, more false commands)")
    args = ap.parse_args()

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
    verify = not args.no_verify
    rec = Recognizer(args.model, rate, verify=verify, compare=args.compare,
                     strict_go_car=args.strict_go_car)
    link = None if args.offline else CarLink(args.host, args.port)

    log(f"mic: {mic_name} @ {rate} Hz, threshold {args.threshold:.2f}, "
        f"{'offline' if args.offline else f'car at {args.host}:{args.port}'}")
    log("say: go car / forward / left / right / stop   (ctrl+c to quit)")

    stop_sent = False         # stop already sent from a partial in this utterance
    last_sent = ("", 0.0)
    pending = []              # (command, deadline) waiting for confirmation
    level_peak, next_level = 0.0, time.monotonic() + 1

    def send(cmd, conf, how):
        nonlocal last_sent
        now = time.monotonic()
        if cmd == last_sent[0] and now - last_sent[1] < 0.8:
            log(f"  (duplicate {cmd}, skipped)")
            return
        last_sent = (cmd, now)
        score = int(round(conf * 100))
        if link is None:
            log(f"  >>> {cmd.upper()} ({score}%) [{how}]")
        else:
            seq = link.send_reliable(f"CMD {cmd} {score}")
            log(f"  >>> {cmd.upper()} ({score}%) [{how}] seq {seq}")

    try:
        with stream:
            while True:
                data = audio_q.get()
                if data is None:            # end of --wav file
                    time.sleep(0.6)         # let the last ACKs arrive
                    break
                if args.level:
                    level_peak = max(level_peak, rms_level(data))
                    if time.monotonic() >= next_level:
                        bar = "#" * min(50, int(level_peak / 200))
                        log(f"level {level_peak:6.0f} {bar}")
                        level_peak, next_level = 0.0, time.monotonic() + 1

                out = rec.feed(data)

                if out is not None and out[0] == "final":
                    _, cmds, text = out
                    desc = ", ".join(f"{c['cmd']} {c['conf']:.2f}" for c in cmds)
                    log(f'heard "{text}" -> {desc}')
                    # commands are said on their own. If other speech ([unk]) is in
                    # the same utterance it's probably conversation ("...right now...").
                    # stop is still allowed: a false stop is harmless, a missed one isn't.
                    in_sentence = any(c["cmd"] == "unknown" for c in cmds)
                    for c in cmds:
                        if in_sentence and c["cmd"] not in ("stop", "unknown"):
                            log(f"  ignored {c['cmd']}: said inside other speech")
                            continue
                        if c["cmd"] == "stop" and stop_sent:
                            stop_sent = False          # already sent from the partial
                            continue
                        if c["cmd"] == "unknown" and not args.send_unknown:
                            continue
                        if c["conf"] < args.threshold:
                            log(f"  ignored {c['cmd']} (conf {c['conf']:.2f} < {args.threshold:.2f})")
                            continue
                        # stop is never held back for confirmation: the free recognizer
                        # sometimes hears a real "stop" as "top", and a missed stop is
                        # the one dangerous failure (a false stop just halts the car)
                        if verify and c["cmd"] not in ("unknown", "stop"):
                            pending.append((c, time.monotonic() + VERIFY_WAIT_S))
                        else:
                            send(c["cmd"], c["conf"], "final")
                    stop_sent = False

                # fast stop: grammar partial ends in a lone "stop" (no [unk]
                # chatter around it, which caused a false stop in test 1)
                words = rec.partial.split()
                if (not args.no_fast_stop and not stop_sent and words
                        and words[-1] == "stop" and "[unk]" not in words):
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
                        send(c["cmd"], c["conf"], "confirmed")
                    else:
                        log(f'  rejected {c["cmd"]}: full transcript heard "{heard}"')
    except KeyboardInterrupt:
        log("bye")
    finally:
        if link:
            link.close()


if __name__ == "__main__":
    main()
