#!/usr/bin/env python3
"""Cut the track impact sounds in game/sounds out of a tumbling video.

    python3 game/tools/cut_hits.py VIDEO.mp4 [OUT_DIR]

VIDEO is the 2025 World Championships men's team final (end-on camera, hall
sound, no music). Needs ffmpeg, numpy, scipy. Each hit was matched to the
picture: the sound arrives about 0.07 s after the contact at the far end of
the track and 0.02 s after it on the mat.

Cleaning, per hit: the hall noise just before the hit is measured and taken
out (Wiener gain), steady tones (voices, whistles, horns) are masked out after
the first 60 ms, the end is faded, and the level is set. The hits keep their own
length and pitch. The slap of the contact is brought forward and the rumble after
it held back: in the hall the rumble covers it, and a laptop plays little below
200 Hz, so without the slap a hit is hardly heard there, and late. The mat is
left as it is: a soft thud, clear enough. The air track has the same thud with
its echo cut short.
"""
import subprocess
import sys
import wave
from pathlib import Path

import numpy as np
from scipy.ndimage import gaussian_filter, median_filter
from scipy.signal import butter, istft, sosfiltfilt, stft

SR = 48000
N, HOP = 1024, 128
PRE = 0.35                  # hall sound kept before the hit, to measure the noise (s)
SLAP = 0.06                 # the contact itself (s); the rest is the track and the hall
SHELF = 2.2                 # how much more of the slap above 300 Hz (set by measured level, not by listening [GUESS])
DRY = (0.04, 0.06)          # air track: the echo starts to die out here, and how fast (s) [GUESS]
RUMBLE = 0.45               # what is left of the rumble once the slap is over [GUESS]

# name: (length s, where the fade starts s, start of each hit in the video s)
HITS = {
    "step": (0.16, 0.05, [72.819, 156.835]),                    # last running step before the hands
    "hand": (0.16, 0.05, [238.728, 156.915]),                   # hands of the round-off
    "feet": (0.42, 0.14, [157.845, 73.365, 239.630, 123.833]),  # round-off and whip feet
    "big": (0.60, 0.22, [74.630, 219.530, 240.835]),            # feet back on the track after a big salto
    "mat": (0.45, 0.12, [34.700, 181.565, 191.848, 223.073]),            # last landing, on the end mat
    "air": (0.45, 0.12, [34.700, 181.565, 191.848, 223.073]),            # the same with less echo, played slower on the air track
}


def load(video):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(video), "-vn", "-ac", "1", "-ar", str(SR), "-f", "f32le", "-"],
                         check=True, stdout=subprocess.PIPE).stdout
    return np.frombuffer(raw, np.float32).astype(float)


def refine(x, t):
    """The steepest rise of the hit within 25 ms of t."""
    a = int((t - 0.10) * SR)
    y = sosfiltfilt(butter(2, [80, 3000], "band", fs=SR, output="sos"), x[a:a + int(0.2 * SR)])
    w = int(0.006 * SR)
    c = np.concatenate([[0], np.cumsum(y * y)])
    i = np.arange(int(0.075 * SR), int(0.125 * SR))
    return (a + i[np.argmax((c[i + w] - c[i]) / (c[i] - c[i - 2 * w] + 1e-9))]) / SR


def loudness(x):
    """Level of the first 0.12 s as the ear weighs it: the low rumble counts for less."""
    y = sosfiltfilt(butter(1, 200, "high", fs=SR, output="sos"), np.concatenate([x, np.zeros(SR // 10)]))
    return np.sqrt(np.mean(y[:int(0.12 * SR)] ** 2))


def clean(x, t, length, fade, track):
    a = int((t - PRE) * SR)
    y = x[a:a + int((PRE + length + 0.3) * SR)]
    f, tt, Z = stft(y, SR, nperseg=N, noverlap=N - HOP)
    P = np.abs(Z) ** 2
    before = (tt > 0.03) & (tt < PRE - 0.02)
    noise = gaussian_filter(P[:, before].mean(1), 1.0)[:, None]
    snr = np.maximum(gaussian_filter(P, (1.0, 1.5)) / noise - 1.6, 0.0)
    gain = snr / (snr + 1.0)
    # steady tones stand out along time, a hit stands out along frequency
    A = np.abs(Z)
    tone, hit = median_filter(A, (1, 61)), median_filter(A, (31, 1))
    voice = hit ** 2 / (hit ** 2 + (0.8 * tone) ** 2 + 1e-12)
    voice[f < 300] = 1.0    # the rumble of the track itself is steady down there
    if track:
        slap = np.clip((PRE + SLAP - tt) / 0.03 + 0.5, 0, 1)[None, :] * (tt > PRE - 0.02)
        voice = np.maximum(voice, slap)   # too short to tell from a tone
        gain = gain * (1 + (SHELF - 1) * slap * np.clip((f[:, None] - 150) / 300, 0, 1))
    _, out = istft(Z * gain * voice, SR, nperseg=N, noverlap=N - HOP)
    s = int((PRE - 0.003) * SR)
    out = out[s:s + int(length * SR)]
    out = sosfiltfilt(butter(2, 45, "high", fs=SR, output="sos"), out)
    n = len(out)
    env = np.ones(n)
    k = int(fade * SR)
    env[k:] = 0.5 + 0.5 * np.cos(np.pi * np.linspace(0, 1, n - k))
    if track:
        since = np.maximum(0, np.arange(n) / SR - SLAP)
        env *= RUMBLE + (1 - RUMBLE) * np.exp(-since / 0.04)
    env[:int(0.002 * SR)] = np.linspace(0, 1, int(0.002 * SR))
    out = out * env
    # same loudness for all; the game sets the level
    out = out * (0.11 / loudness(out) if track else 0.22 / np.sqrt(np.mean(out[:int(0.12 * SR)] ** 2)))
    return np.tanh(out * 1.1) / 1.1              # rounds off single peaks


def main():
    video, out = sys.argv[1], Path(sys.argv[2] if len(sys.argv) > 2 else Path(__file__).parent.parent / "sounds")
    out.mkdir(parents=True, exist_ok=True)
    x = load(video)
    for name, (length, fade, times) in HITS.items():
        for i, t in enumerate(times, 1):
            r = refine(x, t)
            y = clean(x, r, length, fade, name not in ("mat", "air"))
            if name == "air":
                y = y * np.exp(-np.maximum(0, np.arange(len(y)) / SR - DRY[0]) / DRY[1])
            with wave.open(str(out / f"{name}_{i}.wav"), "wb") as w:
                w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
                w.writeframes((np.clip(y, -1, 1) * 32767).astype("<i2").tobytes())
            print(f"{name}_{i}.wav  video {r:.3f} s  {length:.2f} s  peak {np.abs(y).max():.2f}")


if __name__ == "__main__":
    main()
