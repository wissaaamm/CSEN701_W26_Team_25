#!/usr/bin/env python3
"""Guided session that records the whole KWS dataset in one run.

Needs the recorder firmware (TEST_MODE 8) on the Pico.

  python tools/collect.py --speakers jana omar wissam

Phases (each one is skipped automatically once it is complete, so you can
quit with q at any time and run the same command again to continue):
  1. calibrate     3 s of quiet room to measure the noise floor
  2. room noise    automatic, nobody talks
  3. speech        every speaker: go_car / forward / left / right / stop / unknown,
                   shuffled, with a style hint per take (louder, faster, farther...)
  4. motors        car lifted + battery on: motor noise, then every speaker says
                   the commands over the running motors (the car must hear "stop"
                   while it drives)
  5. chat noise    people talk in the background (no command words)

Files go to data/<label>/<label>.<speaker>.<NNNN>.wav (Edge Impulse reads the
label from the text before the first dot). Speech recorded over the motors uses
the speaker name "<name>-motors".
"""
import argparse
import math
import random
import sys
from pathlib import Path

import serial
from serial.tools import list_ports

sys.path.insert(0, str(Path(__file__).parent))
from record import CLIP_PEAK, HOP, capture, loudest_second, next_index, save  # noqa: E402

COMMANDS = ["go_car", "forward", "left", "right", "stop"]
SAY = {"go_car": "GO CAR", "forward": "FORWARD", "left": "LEFT",
       "right": "RIGHT", "stop": "STOP"}

# other words for "unknown": sound-alikes of our commands first, then everyday
# English and Egyptian Arabic words people will say near the car
UNKNOWN_WORDS = [
    "go", "car", "go far", "okay car", "cargo", "four", "for", "fort", "forget",
    "lift", "left over", "lot", "light", "write", "ride", "night", "rice", "top",
    "shop", "stuff", "stomp", "spot", "start", "back", "turn", "slow", "fast",
    "up", "down", "yes", "no", "hello", "one", "two", "three", "seven",
    "yalla", "aywa", "la2", "khalas", "bas", "shemal", "yemeen", "emshi",
]

STYLES = [
    "normal voice", "normal voice", "normal voice",
    "a bit louder", "softer", "faster", "slower",
    "lean back (~1 m away)", "closer (~20 cm)", "casual, like talking to a friend",
]

MIN_SNR = 4.0          # loudest 10 ms of a word must be >= 4x the noise floor (12 dB)
SECONDS_PER_TAKE = 4.5  # rough, for the time estimate


# --------------------------------------------------------------------------- helpers

def frame_rms(samples):
    return [math.sqrt(sum(s * s for s in samples[i:i + HOP]) / HOP)
            for i in range(0, len(samples) - HOP + 1, HOP)]


def find_port():
    for p in list_ports.comports():
        if p.vid == 0x2E8A:   # Raspberry Pi
            return p.device
    sys.exit("Pico not found. Is it plugged in, with TEST_MODE 8 flashed?")


def play(path):
    if sys.platform == "win32":
        import winsound
        winsound.PlaySound(str(path), winsound.SND_FILENAME)
    else:
        print(f"  (open {path} to listen)")


def existing(out, label, speaker):
    return len(list((out / label).glob(f"{label}.{speaker}.*.wav")))


def ask(prompt):
    ans = input(prompt).strip().lower()
    if ans == "q":
        raise QuitSession
    return ans


class QuitSession(Exception):
    pass


class Session:
    def __init__(self, port, out):
        self.port = port
        self.out = out
        self.motors_on = False
        self.noise_floor = None

    def set_motors(self, on):
        if on != self.motors_on:
            self.port.write(b"m")
            self.motors_on = on

    def save(self, label, speaker, clip):
        folder = self.out / label
        folder.mkdir(parents=True, exist_ok=True)
        path = folder / f"{label}.{speaker}.{next_index(folder, label, speaker):04d}.wav"
        save(path, clip)
        return path

    def measure_noise(self, what):
        print(f"\nMeasuring the noise floor ({what}). Stay quiet for ~5 s...")
        levels = []
        for _ in range(3):
            levels += frame_rms(capture(self.port))
        levels.sort()
        self.noise_floor = max(levels[len(levels) // 2], 1.0)
        print(f"  noise floor: {self.noise_floor:.0f} (rms)")

    # ------------------------------------------------------------------ phases

    def auto_noise(self, speaker, count, intro):
        todo = count - existing(self.out, "noise", speaker)
        if todo <= 0:
            return
        print(f"\n=== NOISE: {speaker} ({todo} clips, ~{todo * 2.5 / 60:.0f} min) ===")
        print(intro)
        ask("Press Enter to start (q = quit): ")
        for i in range(todo):
            clip, _ = loudest_second(capture(self.port))
            path = self.save("noise", speaker, clip)
            print(f"  [{i + 1}/{todo}] {path.name}")

    def speech(self, speaker, tag, plan):
        """plan: list of (label, text). Records each item with quality checks."""
        if not plan:
            return
        name = f"{speaker}-{tag}" if tag else speaker
        total = len(plan)
        print(f"\n=== SPEECH: {name} ({total} takes, ~{total * SECONDS_PER_TAKE / 60:.0f} min) ===")
        print("Controls: Enter = record, p = replay last, d = delete last, q = quit (progress is kept)")
        print("Press Enter, then speak straight away. You have 1.5 s.")
        ask(f"{speaker}, get ready and press Enter to begin: ")
        i = 0
        last = None
        while i < total:
            label, text = plan[i]
            style = random.choice(STYLES)
            cmd = ask(f"\n[{i + 1}/{total}]  say  >>> {text} <<<   ({style}) ")
            if cmd == "p":
                if last:
                    play(last[0])
                continue
            if cmd == "d":
                if last:
                    last[0].unlink(missing_ok=True)
                    print(f"  deleted {last[0].name}, redo it")
                    i = last[1]
                    last = None
                continue

            print("  SPEAK NOW")
            clip, edge = loudest_second(capture(self.port))
            peak = max(abs(s) for s in clip)
            snr = max(frame_rms(clip)) / self.noise_floor
            problems = []
            if peak >= CLIP_PEAK:
                problems.append("clipped: too loud or too close")
            if snr < MIN_SNR:
                problems.append("too quiet: barely above the background")
            if edge:
                problems.append("cut off: spoke too early/late or too slowly")
            if problems:
                print("  ! " + "; ".join(problems))
                choice = ""
                while True:
                    choice = ask("  Enter = retry, k = keep anyway, p = play it: ")
                    if choice != "p":
                        break
                    tmp = self.out / "_last_take.wav"
                    save(tmp, clip)
                    play(tmp)
                if choice != "k":
                    continue
            path = self.save(label, name, clip)
            print(f"  saved {path.name}  (level {snr:.0f}x background)")
            last = (path, i)
            i += 1


def build_plan(out, speaker, per_word, n_unknown):
    plan = []
    for label in COMMANDS:
        plan += [(label, SAY[label])] * max(per_word - existing(out, label, speaker), 0)
    words = UNKNOWN_WORDS[:]
    random.shuffle(words)
    todo = max(n_unknown - existing(out, "unknown", speaker), 0)
    plan += [("unknown", words[k % len(words)].upper() + "  (unknown word)") for k in range(todo)]
    random.shuffle(plan)   # mix the words so every take isn't the same
    return plan


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--speakers", nargs="+", help="names, one word each (default: asks)")
    ap.add_argument("--port", help="COM port (default: finds the Pico)")
    ap.add_argument("--out", default="data")
    ap.add_argument("--per-word", type=int, default=40, help="takes per command per speaker (quiet room)")
    ap.add_argument("--unknown", type=int, default=40, help="unknown-word takes per speaker")
    ap.add_argument("--motor-speech", type=int, default=10,
                    help="takes per command per speaker over running motors (0 = skip)")
    ap.add_argument("--motor-words", nargs="+", default=COMMANDS, choices=COMMANDS,
                    help="which commands to record over the motors (e.g. --motor-words stop)")
    ap.add_argument("--room-noise", type=int, default=80)
    ap.add_argument("--motor-noise", type=int, default=80)
    ap.add_argument("--chat-noise", type=int, default=40)
    args = ap.parse_args()

    speakers = args.speakers
    if not speakers:
        speakers = input("Speaker names, separated by spaces (e.g. jana omar wissam): ").split()
    speakers = [s.lower().replace(".", "_") for s in speakers]
    if not speakers:
        sys.exit("need at least one speaker")
    out = Path(args.out)

    port_name = args.port or find_port()
    try:
        port = serial.Serial(port_name, timeout=3)
    except serial.SerialException as e:
        sys.exit(f"Can't open {port_name}: {e}\nClose listen.py / record.py / any Serial Monitor and try again.")
    with port:
        sess = Session(port, out)
        print(f"Pico on {port_name}. Speakers: {', '.join(speakers)}")
        try:
            # 1 + 2: quiet room
            sess.measure_noise("quiet room")
            sess.auto_noise("room", args.room_noise,
                            "Nobody talks. Normal room sounds (fan, AC, street) are good.")

            # 3: clean speech, one speaker after the other
            for spk in speakers:
                sess.speech(spk, "", build_plan(out, spk, args.per_word, args.unknown))

            # 4: motors
            motor_plans = {}
            if args.motor_speech > 0:
                for spk in speakers:
                    plan = []
                    for label in args.motor_words:
                        have = existing(out, label, f"{spk}-motors")
                        plan += [(label, SAY[label])] * max(args.motor_speech - have, 0)
                    random.shuffle(plan)
                    motor_plans[spk] = plan
            need_motors = (existing(out, "noise", "motors") < args.motor_noise
                           or any(motor_plans.values()))
            if need_motors:
                print("\n=== MOTORS ===")
                print("LIFT THE CAR so the wheels can't touch anything, and switch the battery ON.")
                ask("Press Enter when the car is lifted and the battery is on: ")
                sess.set_motors(True)
                sess.measure_noise("motors running, nobody talks")
                sess.auto_noise("motors", args.motor_noise, "Nobody talks, motors running.")
                for spk in speakers:
                    sess.speech(spk, "motors", motor_plans.get(spk, []))
                sess.set_motors(False)

            # 5: background chat
            sess.auto_noise("chat", args.chat_noise,
                            "People talk in the background, 1-2 m from the car, normal "
                            "conversation. Do NOT say any of the command words.")
            print("\nAll done! Upload data/ to Edge Impulse (Data acquisition -> Upload, "
                  "'Infer label from filename').")
        except (QuitSession, KeyboardInterrupt):
            print("\nStopped. Run the same command again to continue where you left off.")
        finally:
            sess.set_motors(False)
            (out / "_last_take.wav").unlink(missing_ok=True)

    # summary
    print("\nClips per label:")
    for label in COMMANDS + ["unknown", "noise"]:
        print(f"  {label:8s} {len(list((out / label).glob('*.wav'))) if (out / label).exists() else 0}")


if __name__ == "__main__":
    main()
