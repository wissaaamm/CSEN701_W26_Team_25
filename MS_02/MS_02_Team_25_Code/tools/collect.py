#!/usr/bin/env python3
"""Guided session that records the whole KWS dataset in one run.

Needs the recorder firmware (TEST_MODE 8) on the Pico.

  python tools/collect.py            (asks your name, then shows the full plan)
  python tools/collect.py --speakers omar wissam

Phases (each one is skipped automatically once it is complete, so you can
quit with q at any time and run the same command again to continue):
  1. calibrate     3 s of quiet room to measure the noise floor
  2. room noise    automatic, nobody talks
  3. speech        every speaker: go_car / forward / left / right / stop / unknown,
                   shuffled, with a style hint per take (louder, faster, farther...)
  4. motors        car lifted + battery on: motor noise, then every speaker says
                   the commands (mostly "stop") and other words over the running
                   motors (the car must hear "stop" while it drives)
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

# takes per speaker over the running motors. "stop" is the word that must work
# while driving; unknown words teach it not to stop on random talk.
MOTOR_TAKES = {"stop": 80, "go_car": 10, "forward": 10, "left": 10, "right": 10, "unknown": 20}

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


def build_plan(out, speaker, counts):
    """counts: label -> takes wanted for this speaker name. Returns the missing
    takes as (label, text), shuffled."""
    plan = []
    for label, want in counts.items():
        todo = max(want - existing(out, label, speaker), 0)
        if label == "unknown":
            words = UNKNOWN_WORDS[:]
            random.shuffle(words)
            plan += [("unknown", words[k % len(words)].upper() + "  (unknown word)") for k in range(todo)]
        else:
            plan += [(label, SAY[label])] * todo
    random.shuffle(plan)   # mix the words so every take isn't the same
    return plan


def count_labels(plan):
    counts = {}
    for label, _ in plan:
        counts[label] = counts.get(label, 0) + 1
    return ", ".join(f"{k} {v}" for k, v in counts.items())


def print_overview(speakers, quiet_plans, motor_plans, noise_todo):
    """Show everything still to record, so you know what's coming and how long."""
    print("\n" + "=" * 64)
    print(" RECORDING PLAN (only what is still missing)")
    print("=" * 64)
    total_s = 0.0
    step = 1
    if noise_todo["room"]:
        t = noise_todo["room"] * 2.5
        total_s += t
        print(f"\n {step}. quiet room noise, nobody talks   ({noise_todo['room']} clips, ~{t / 60:.0f} min, automatic)")
        step += 1
    for spk in speakers:
        plan = quiet_plans[spk]
        if plan:
            t = len(plan) * SECONDS_PER_TAKE
            total_s += t
            print(f"\n {step}. {spk}: quiet room, car OFF   ({len(plan)} takes, ~{t / 60:.0f} min)")
            print("    " + count_labels(plan))
            step += 1
    n_motor_noise = noise_todo["motors"]
    n_motor_speech = sum(len(p) for p in motor_plans.values())
    if n_motor_noise or n_motor_speech:
        t = n_motor_noise * 2.5 + n_motor_speech * SECONDS_PER_TAKE
        total_s += t
        print(f"\n {step}. car LIFTED, battery ON, motors running   (~{t / 60:.0f} min)")
        if n_motor_noise:
            print(f"    motor noise {n_motor_noise} (automatic, stay quiet)")
        for spk, plan in motor_plans.items():
            if plan:
                print(f"    {spk}: " + count_labels(plan))
        step += 1
    if noise_todo["chat"]:
        t = noise_todo["chat"] * 2.5
        total_s += t
        print(f"\n {step}. background talk, car OFF   ({noise_todo['chat']} clips, ~{t / 60:.0f} min, automatic)")
        print("    talk non-stop / play a podcast or video, NO command words")
    if total_s == 0:
        print("\n Nothing left to record. All done!")
    else:
        print(f"\n Total: ~{total_s / 60:.0f} min. Quit any time with q; run the same")
        print(" command again later and it continues where you stopped.")
    print("=" * 64)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--speakers", nargs="+", help="names, one word each (default: asks)")
    ap.add_argument("--port", help="COM port (default: finds the Pico)")
    ap.add_argument("--out", default="data")
    ap.add_argument("--per-word", type=int, default=40, help="takes per command per speaker (quiet room)")
    ap.add_argument("--unknown", type=int, default=40, help="unknown-word takes per speaker (quiet room)")
    ap.add_argument("--no-motor-speech", action="store_true", help="skip talking over the motors")
    ap.add_argument("--room-noise", type=int, default=80)
    ap.add_argument("--motor-noise", type=int, default=80)
    ap.add_argument("--chat-noise", type=int, default=80)
    args = ap.parse_args()

    speakers = args.speakers
    if not speakers:
        speakers = input("Your name (one word, e.g. omar). Several people: separate with spaces: ").split()
    speakers = [s.lower().replace(".", "_").replace("-", "_") for s in speakers]
    if not speakers:
        sys.exit("need at least one speaker")
    out = Path(args.out)

    quiet_counts = {label: args.per_word for label in COMMANDS}
    quiet_counts["unknown"] = args.unknown
    quiet_plans = {spk: build_plan(out, spk, quiet_counts) for spk in speakers}
    motor_plans = {}
    if not args.no_motor_speech:
        motor_plans = {spk: build_plan(out, f"{spk}-motors", MOTOR_TAKES) for spk in speakers}
    noise_todo = {name: max(want - existing(out, "noise", name), 0)
                  for name, want in (("room", args.room_noise), ("motors", args.motor_noise),
                                     ("chat", args.chat_noise))}
    print_overview(speakers, quiet_plans, motor_plans, noise_todo)

    port_name = args.port or find_port()
    try:
        port = serial.Serial(port_name, timeout=3)
    except serial.SerialException as e:
        sys.exit(f"Can't open {port_name}: {e}\nClose listen.py / record.py / any Serial Monitor and try again.")
    with port:
        sess = Session(port, out)
        print(f"Pico on {port_name}. Speakers: {', '.join(speakers)}")
        try:
            ask("Press Enter to start (q = quit): ")
            # 1 + 2: quiet room
            sess.measure_noise("quiet room")
            sess.auto_noise("room", args.room_noise,
                            "Nobody talks. Normal room sounds (fan, AC, street) are good.")

            # 3: clean speech, one speaker after the other
            for spk in speakers:
                sess.speech(spk, "", quiet_plans[spk])

            # 4: motors
            if noise_todo["motors"] or any(motor_plans.values()):
                print("\n=== MOTORS ===")
                print("LIFT THE CAR so the wheels can't touch anything, and switch the battery ON.")
                print("Speak the way you will while playing: a firm voice, a bit louder than normal.")
                ask("Press Enter when the car is lifted and the battery is on: ")
                sess.set_motors(True)
                sess.measure_noise("motors running, nobody talks")
                sess.auto_noise("motors", args.motor_noise, "Nobody talks, motors running.")
                for spk in speakers:
                    sess.speech(spk, "motors", motor_plans.get(spk, []))
                sess.set_motors(False)
                print("Motors off. You can switch the battery off and put the car down.")

            # 5: background chat
            sess.auto_noise("chat", args.chat_noise,
                            "Talk non-stop (English and Arabic, near and far) and/or play a "
                            "podcast or video 1-2 m from the car. Do NOT say go, car, forward, "
                            "left, right or stop.")
            print("\nAll done! Commit data/ (git add data/ ; git commit ; git push). "
                  "Training comes next.")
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
