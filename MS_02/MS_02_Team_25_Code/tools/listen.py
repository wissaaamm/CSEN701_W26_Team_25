#!/usr/bin/env python3
"""Quick mic check: press Enter, talk, hear it played back on the PC.
Needs the recorder firmware (TEST_MODE 8) on the Pico.

  python tools/listen.py            (finds the Pico's COM port by itself)
  python tools/listen.py --port COM3
"""
import argparse
import sys
from pathlib import Path

import serial
from serial.tools import list_ports

sys.path.insert(0, str(Path(__file__).parent))
from record import capture, save  # noqa: E402


def find_port():
    for p in list_ports.comports():
        if p.vid == 0x2E8A:   # Raspberry Pi
            return p.device
    sys.exit("Pico not found. Is it plugged in?")


def play(path):
    if sys.platform == "win32":
        import winsound
        winsound.PlaySound(str(path), winsound.SND_FILENAME)
    else:
        print(f"  (open {path} to listen)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port")
    args = ap.parse_args()
    port_name = args.port or find_port()
    out = Path("listen_test.wav")

    with serial.Serial(port_name, timeout=3) as port:
        print(f"Pico on {port_name}.")
        while True:
            if input("\nEnter = record 1.5 s, q = quit: ").strip().lower() == "q":
                break
            print("  SPEAK NOW...")
            samples = capture(port)
            peak = max(abs(s) for s in samples)
            save(out, samples)
            print(f"  peak {peak}  (room hiss is ~440; speech should be much higher)")
            print("  playing back...")
            play(out)


if __name__ == "__main__":
    main()
