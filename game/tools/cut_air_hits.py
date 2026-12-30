#!/usr/bin/env python3
"""Make the air track's sounds (game/sounds/air*.wav) from recordings of an air mattress.

    python3 game/tools/cut_air_hits.py FOLDER [OUT_DIR]

FOLDER holds three recordings by j1987 on Freesound, all CC0, as 532127.wav,
532134.wav (steps on an inflatable pool mattress) and 532130.wav (a punch on it):
https://freesound.org/s/532127/, /532134/, /532130/. Any format ffmpeg reads will do.
Needs ffmpeg, numpy, scipy.

An air track is the same thing in large: a tight skin over air. Each sound is one
recorded hit, with a second one played slower under it for the larger body of air.
How much slower and how much of it is our own choice [GUESS]; nothing is synthesized.
"""
import sys
import wave
from pathlib import Path

import numpy as np
from scipy.signal import butter, sosfiltfilt

from cut_hits import SR, load, loudness

# name: (length s, speed and level of the slow layer, [(recording, hit at s) on top], [the same, below])
HITS = {
    "airhand": (0.20, 0.80, 0.5, [(532127, 12.51), (532127, 8.40), (532134, 3.10), (532134, 7.26)],
                [(532134, 4.63), (532134, 17.22), (532127, 5.37), (532127, 3.97)]),
    "airfeet": (0.32, 0.62, 0.9, [(532130, 0.05), (532134, 1.30), (532127, 6.12), (532134, 2.28)],
                [(532134, 20.34), (532134, 17.22), (532134, 4.63), (532130, 0.05)]),
    "airbig": (0.45, 0.48, 1.2, [(532130, 0.05), (532127, 10.46), (532134, 0.25)],
               [(532134, 17.22), (532130, 0.05), (532134, 20.34)]),
}


def hit(x, t, speed, length):
    """The hit near t, from its first sound on, played at `speed`."""
    a = max(0, int((t - 0.05) * SR))
    y = np.concatenate([x[a:a + int((length + 0.2) * SR)], np.zeros(SR)])
    w = int(0.002 * SR)
    e = np.sqrt(np.convolve(y ** 2, np.ones(w) / w)[w - 1:][:int(0.12 * SR)])
    s = max(0, int(np.argmax(e > 0.15 * e.max())) - w)
    y = y[s:]
    i = np.arange(int(length * SR)) * speed
    y = np.interp(i, np.arange(len(y)), y)
    return y / np.abs(y).max()


def main():
    folder, out = Path(sys.argv[1]), Path(sys.argv[2] if len(sys.argv) > 2 else Path(__file__).parent.parent / "sounds")
    rec = {k: load(next(folder.glob(f"{k}.*"))) for k in (532127, 532130, 532134)}
    for name, (length, speed, level, top, below) in HITS.items():
        for i, ((r, t), (rb, tb)) in enumerate(zip(top, below), 1):
            y = hit(rec[r], t, 1.0, length) + level * hit(rec[rb], tb, speed, length)
            y = sosfiltfilt(butter(2, 45, "high", fs=SR, output="sos"), y)
            y += 1.2 * sosfiltfilt(butter(1, 250, "high", fs=SR, output="sos"), y)   # the skin, so a laptop plays it too
            n = len(y)
            k = int(0.4 * n)
            y[k:] *= 0.5 + 0.5 * np.cos(np.pi * np.linspace(0, 1, n - k))
            y[:int(0.001 * SR)] *= np.linspace(0, 1, int(0.001 * SR))
            y = np.tanh(y * 0.11 / loudness(y) * 1.1) / 1.1
            with wave.open(str(out / f"{name}_{i}.wav"), "wb") as w:
                w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
                w.writeframes((np.clip(y, -1, 1) * 32767).astype("<i2").tobytes())
            print(f"{name}_{i}.wav  {length:.2f} s  peak {np.abs(y).max():.2f}")


if __name__ == "__main__":
    main()
