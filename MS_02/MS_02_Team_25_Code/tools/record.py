#!/usr/bin/env python3
"""Collect keyword clips through the car's own mic (firmware TEST_MODE 8).

Each take records 1.5 s on the Pico, then keeps the loudest 1 s and saves
data/<label>/<label>.<speaker>.<NNNN>.wav (Edge Impulse reads the label from
the part before the first dot).

  pip install pyserial
  python3 tools/record.py --port /dev/ttyACM0 --label stop --speaker omar --count 40
  python3 tools/record.py --port /dev/ttyACM0 --label noise --speaker room --count 100 --auto
  python3 tools/record.py ... --label noise --motors --auto     (car lifted!)
"""
import argparse
import array
import math
import sys
import wave
from pathlib import Path

import serial

RATE = 16000
KEEP = RATE          # samples kept per clip (1 s)
HOP = RATE // 100    # 10 ms energy frames
CLIP_PEAK = 32000
QUIET_PEAK = 2000    # calibrate: below this the word was probably too quiet


def capture(port):
    """Ask the Pico for one clip and return the samples as an int16 array."""
    port.reset_input_buffer()
    port.write(b"c")
    n = None
    while n is None:
        raw_line = port.readline()
        if not raw_line:   # readline timed out (a blank line is just b"\n")
            raise TimeoutError("no answer from the pico (is TEST_MODE 8 flashed?)")
        line = raw_line.decode(errors="ignore").strip()
        if line.startswith("REC "):
            _, n_str, dropped = line.split()
            n = int(n_str)
            if int(dropped):
                print(f"  warning: {dropped} blocks dropped")
    hexdata = []
    while True:
        raw_line = port.readline()
        if not raw_line:   # timed out mid-clip
            raise TimeoutError("clip cut off")
        line = raw_line.decode(errors="ignore").strip()
        if line == "END":
            break
        if line:           # firmware sends a blank line right before END
            hexdata.append(line)
    raw = bytes.fromhex("".join(hexdata))
    # firmware prints each sample as a 16-bit hex word (big-endian text)
    samples = array.array("h", [int.from_bytes(raw[i:i + 2], "big", signed=True)
                                for i in range(0, len(raw), 2)])
    if len(samples) != n:
        raise ValueError(f"expected {n} samples, got {len(samples)}")
    return samples


def loudest_second(samples):
    """Return 1 s centred on the loud part of the take, and whether the word
    touches an edge of that 1 s."""
    energy = [sum(s * s for s in samples[i:i + HOP]) for i in range(0, len(samples) - HOP + 1, HOP)]
    frames = KEEP // HOP
    # centre of the frames that are clearly louder than the background
    loud = max(energy) * 0.1
    idx = [i for i, e in enumerate(energy) if e >= loud]
    centre = (idx[0] + idx[-1] + 1) // 2
    best_start = min(max(centre - frames // 2, 0), len(energy) - frames)
    begin = best_start * HOP
    clip = samples[begin:begin + KEEP]
    # loud frames right at the start or end of the window -> word probably cut
    loud = max(energy[best_start:best_start + frames]) * 0.25
    edge = energy[best_start] > loud or energy[best_start + frames - 1] > loud
    return clip, edge


def save(path, clip):
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        if sys.byteorder == "big":
            clip = array.array("h", clip)
            clip.byteswap()
        w.writeframes(clip.tobytes())


def next_index(folder, label, speaker):
    used = [int(p.stem.split(".")[-1]) for p in folder.glob(f"{label}.{speaker}.*.wav")
            if p.stem.split(".")[-1].isdigit()]
    return max(used, default=-1) + 1


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", required=True)
    ap.add_argument("--label", required=True,
                    choices=["go_car", "forward", "left", "right", "stop", "unknown", "noise"])
    ap.add_argument("--speaker", required=True, help="who is speaking (or e.g. 'room' for noise)")
    ap.add_argument("--count", type=int, default=30)
    ap.add_argument("--out", default="data")
    ap.add_argument("--auto", action="store_true", help="no prompts, keep every clip (for noise)")
    ap.add_argument("--motors", action="store_true", help="run the motors while recording")
    ap.add_argument("--min-peak", type=int, default=QUIET_PEAK,
                    help=f"peak below which a word counts as too quiet (default {QUIET_PEAK})")
    args = ap.parse_args()

    folder = Path(args.out) / args.label
    folder.mkdir(parents=True, exist_ok=True)
    idx = next_index(folder, args.label, args.speaker)

    with serial.Serial(args.port, timeout=3) as port:
        if args.motors:
            port.write(b"m")
        try:
            saved = 0
            while saved < args.count:
                if not args.auto:
                    cmd = input(f"\n[{saved + 1}/{args.count}]  say  >>> {args.label.upper()} <<<"
                                "   (Enter = record, q = quit) ")
                    if cmd.strip().lower() == "q":
                        break
                    print("  SPEAK NOW")
                samples = capture(port)
                clip, edge = loudest_second(samples)
                peak = max(abs(s) for s in clip)

                problems = []
                if peak >= CLIP_PEAK:
                    problems.append("clipped (too loud / too close)")
                if peak < args.min_peak and args.label not in ("noise",):
                    problems.append("too quiet")
                if edge and args.label != "noise":
                    problems.append("word touches the edge of the 1 s window (spoke too early/late?)")

                if problems and not args.auto:
                    print("  peak", peak, "->", "; ".join(problems))
                    if input("  keep anyway? [y/N] ").strip().lower() != "y":
                        continue

                path = folder / f"{args.label}.{args.speaker}.{idx:04d}.wav"
                save(path, clip)
                print(f"  saved {path}  (peak {peak})")
                idx += 1
                saved += 1
        finally:
            if args.motors:
                port.write(b"m")


if __name__ == "__main__":
    main()
