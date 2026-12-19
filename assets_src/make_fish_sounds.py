#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build the wooden-fish sounds. Run by hand; the WAV outputs are committed and
packed by game_assets.json ("sounds").

  fish_kungfu.wav  the 功夫 ringtone: 24 kHz mono, leading silence trimmed,
                   cut to its first MAX_S seconds and faded out over the last
                   FADE_S of them (keeps the packed asset near 180 KB).
  fish_knock.wav   a synthesized wooden-fish knock (pure tone model, no samples).

Usage:  python assets_src/make_fish_sounds.py <ringtone.m4r|.mp3|.wav>
Decoding uses macOS afconvert; everything else is the standard library.
"""
import math
import random
import struct
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

HERE = Path(__file__).resolve().parent
RATE = 24000                 # Engine PCM contract: 24 kHz mono S16.
SILENCE = 300                # |sample| at or below this counts as silence.
LEAD_KEEP_S = 0.05           # Silence kept before the first sound.
MAX_S = 15.0                 # Length kept from the first sound on.
FADE_S = 3.0                 # Fade-out length at the end of the ringtone.
FADE_FLOOR_DB = -50.0        # Gain reached at the end of the fade (then cut).

KNOCK_S = 0.22               # Knock length; short so rapid taps never pile up.
KNOCK_HZ = 820.0             # Body resonance of the hollow wood.
KNOCK_PEAK = 0.89            # -1 dBFS.


def decode(source: Path) -> list[int]:
    """Any afconvert-readable file -> 24 kHz mono S16 samples."""
    with tempfile.TemporaryDirectory() as tmp:
        wav_path = Path(tmp) / "decoded.wav"
        subprocess.run(["afconvert", "-f", "WAVE", "-d", f"LEI16@{RATE}", "-c", "1",
                        "--mix", "--src-complexity", "bats", "-r", "127",
                        str(source), str(wav_path)], check=True)
        with wave.open(str(wav_path), "rb") as wav:
            if (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) != (1, 2, RATE):
                raise ValueError(f"{source}: afconvert did not produce 24 kHz mono S16")
            frames = wav.getnframes()
            return list(struct.unpack(f"<{frames}h", wav.readframes(frames)))


def write_wav(path: Path, samples: list[float | int]) -> None:
    clipped = [max(-32768, min(32767, int(round(s)))) for s in samples]
    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(RATE)
        wav.writeframes(struct.pack(f"<{len(clipped)}h", *clipped))
    print(f"{path.name}: {len(clipped) / RATE:.2f} s, {path.stat().st_size} bytes")


def ringtone(source: Path) -> list[float]:
    samples = decode(source)
    loud = [i for i, s in enumerate(samples) if abs(s) > SILENCE]
    if not loud:
        raise ValueError(f"{source}: no sound above the silence threshold")
    start = max(0, loud[0] - int(LEAD_KEEP_S * RATE))
    end = min(loud[-1] + 1, start + int(MAX_S * RATE))
    body = samples[start:end]
    fade = min(len(body), int(FADE_S * RATE))
    first = len(body) - fade
    out = [float(s) for s in body]
    for i in range(fade):
        x = (i + 1) / fade                       # 0 -> 1 across the fade.
        out[first + i] *= 10.0 ** (FADE_FLOOR_DB * x / 20.0)  # Linear in dB.
    return out


def knock() -> list[float]:
    """Struck hollow wood: a pitch-dropping body mode, two inharmonic upper
    modes that die fast, a low thump and a short noise click."""
    rng = random.Random(7)                       # Fixed seed: reproducible file.
    count = int(KNOCK_S * RATE)
    phase = 0.0
    out = []
    for n in range(count):
        t = n / RATE
        freq = KNOCK_HZ * (1.0 + 0.08 * math.exp(-t / 0.006))
        phase += 2.0 * math.pi * freq / RATE
        body = math.sin(phase) * math.exp(-t / 0.040)
        mode2 = 0.45 * math.sin(2.0 * math.pi * KNOCK_HZ * 2.71 * t) * math.exp(-t / 0.014)
        mode3 = 0.20 * math.sin(2.0 * math.pi * KNOCK_HZ * 4.60 * t) * math.exp(-t / 0.007)
        thump = 0.35 * math.sin(2.0 * math.pi * 210.0 * t) * math.exp(-t / 0.025)
        click = 0.50 * rng.uniform(-1.0, 1.0) * math.exp(-t / 0.0015)
        attack = 1.0 - math.exp(-t / 0.0004)     # Avoid a DC step at sample 0.
        out.append(attack * (body + mode2 + mode3 + thump + click))
    peak = max(abs(s) for s in out)
    return [s / peak * KNOCK_PEAK * 32767.0 for s in out]


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    write_wav(HERE / "fish_kungfu.wav", ringtone(Path(sys.argv[1])))
    write_wav(HERE / "fish_knock.wav", knock())
    return 0


if __name__ == "__main__":
    sys.exit(main())
