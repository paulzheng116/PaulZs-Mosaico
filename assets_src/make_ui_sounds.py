#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Synthesise the launcher's short sound cues (24 kHz mono S16 WAV).

Run by hand after changing a sound (outputs are committed, so builds do not
need this script):

    python assets_src/make_ui_sounds.py

Writes, next to this script:
  reel_tick.wav  reel_land.wav             what-to-eat reel step / landing chime
  dice_shake.wav dice_land.wav             dice rattle / landing clack
  drum_{kick,snare,hat,clap,tom,crash}.wav drum pads
  timer_ring.wav                           countdown finished
Everything is generated from fixed seeds, so reruns give identical files.
"""
import math
import random
import struct
import wave
from pathlib import Path

HERE = Path(__file__).resolve().parent
RATE = 24000                 # Engine PCM contract: 24 kHz mono S16.
TWO_PI = 2.0 * math.pi


def write_wav(name: str, samples: list[float], peak_dbfs: float) -> None:
    """Normalise to @p peak_dbfs and write @p name."""
    peak = max(abs(s) for s in samples) or 1.0
    gain = 10.0 ** (peak_dbfs / 20.0) * 32767.0 / peak
    clipped = [max(-32768, min(32767, int(round(s * gain)))) for s in samples]
    path = HERE / name
    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(RATE)
        wav.writeframes(struct.pack(f"<{len(clipped)}h", *clipped))
    print(f"{name}: {len(clipped) / RATE:.2f} s, {path.stat().st_size} bytes")


def silence(seconds: float) -> list[float]:
    return [0.0] * int(seconds * RATE)


def mix_at(out: list[float], clip: list[float], start_s: float, gain: float = 1.0) -> None:
    start = int(start_s * RATE)
    for i, sample in enumerate(clip):
        if start + i < len(out):
            out[start + i] += gain * sample


def attack(t: float, tau: float = 0.0004) -> float:
    """Soft onset so no clip starts with a DC step."""
    return 1.0 - math.exp(-t / tau)


def highpass(samples: list[float], cutoff_hz: float) -> list[float]:
    a = math.exp(-TWO_PI * cutoff_hz / RATE)
    low = 0.0
    out = []
    for x in samples:
        low = a * low + (1.0 - a) * x
        out.append(x - low)
    return out


def lowpass(samples: list[float], cutoff_hz: float) -> list[float]:
    a = math.exp(-TWO_PI * cutoff_hz / RATE)
    low = 0.0
    out = []
    for x in samples:
        low = a * low + (1.0 - a) * x
        out.append(low)
    return out


def noise(seconds: float, seed: int) -> list[float]:
    rng = random.Random(seed)
    return [rng.uniform(-1.0, 1.0) for _ in range(int(seconds * RATE))]


def bell(freq: float, seconds: float, decay: float) -> list[float]:
    """Struck bar: a few inharmonic partials, the upper ones dying faster."""
    partials = ((1.0, 1.0, 1.0), (2.0, 0.45, 0.55), (2.76, 0.30, 0.35), (5.40, 0.12, 0.15))
    out = []
    for n in range(int(seconds * RATE)):
        t = n / RATE
        s = sum(amp * math.sin(TWO_PI * freq * ratio * t) * math.exp(-t / (decay * life))
                for ratio, amp, life in partials)
        out.append(attack(t) * s)
    return out


def click(seconds: float, freq: float, seed: int, ring_s: float = 0.004) -> list[float]:
    """Hard plastic/wood contact: a noise spike plus a short resonance."""
    rng = random.Random(seed)
    out = []
    for n in range(int(seconds * RATE)):
        t = n / RATE
        spike = rng.uniform(-1.0, 1.0) * math.exp(-t / 0.0012)
        ring = 0.8 * math.sin(TWO_PI * freq * t) * math.exp(-t / ring_s)
        out.append(attack(t, 0.0002) * (spike + ring))
    return out


def sweep(start_hz: float, end_hz: float, sweep_s: float, decay_s: float, seconds: float) -> list[float]:
    """Sine whose pitch glides exponentially from start to end (drum bodies)."""
    phase = 0.0
    out = []
    for n in range(int(seconds * RATE)):
        t = n / RATE
        freq = end_hz + (start_hz - end_hz) * math.exp(-t / sweep_s)
        phase += TWO_PI * freq / RATE
        out.append(attack(t) * math.sin(phase) * math.exp(-t / decay_s))
    return out


def envelope(samples: list[float], decay_s: float) -> list[float]:
    return [s * attack(n / RATE) * math.exp(-(n / RATE) / decay_s) for n, s in enumerate(samples)]


def reel_tick() -> list[float]:
    return click(0.035, 2600.0, seed=11, ring_s=0.003)


def reel_land() -> list[float]:
    out = silence(0.9)
    mix_at(out, bell(1046.5, 0.8, 0.30), 0.0)          # C6
    mix_at(out, bell(1568.0, 0.8, 0.32), 0.09, 0.9)    # G6
    return out


def dice_shake() -> list[float]:
    """Two dice rattling in a cupped hand: irregular clacks that thin out."""
    rng = random.Random(23)
    out = silence(0.5)
    t = 0.0
    while t < 0.42:
        mix_at(out, click(0.03, rng.uniform(1900.0, 3400.0), seed=rng.randrange(1 << 30)), t,
               rng.uniform(0.4, 1.0))
        t += rng.uniform(0.025, 0.06)
    return out


def dice_land() -> list[float]:
    out = silence(0.28)
    for at, gain in ((0.0, 1.0), (0.075, 0.45), (0.13, 0.2)):   # Hit and two small bounces.
        thud = sweep(190.0, 120.0, 0.01, 0.03, 0.1)
        mix_at(out, thud, at, gain)
        mix_at(out, click(0.03, 2300.0, seed=int(at * 1000) + 5), at, 0.7 * gain)
    return out


def drum_kick() -> list[float]:
    body = sweep(160.0, 48.0, 0.035, 0.14, 0.45)
    hit = click(0.02, 1200.0, seed=31)
    mix_at(body, hit, 0.0, 0.35)
    return body


def drum_snare() -> list[float]:
    out = silence(0.32)
    mix_at(out, sweep(240.0, 185.0, 0.01, 0.06, 0.3), 0.0, 0.7)
    mix_at(out, envelope(highpass(noise(0.32, 41), 900.0), 0.075), 0.0, 1.0)
    return out


def drum_hat() -> list[float]:
    return envelope(highpass(noise(0.12, 53), 6000.0), 0.022)


def drum_clap() -> list[float]:
    burst = lowpass(highpass(noise(0.35, 61), 800.0), 3500.0)
    out = []
    for n, s in enumerate(burst):
        t = n / RATE
        # Three quick slaps 11 ms apart, then the room tail.
        slaps = sum(math.exp(-(t - k * 0.011) / 0.004) for k in range(3) if t >= k * 0.011)
        tail = 0.6 * math.exp(-max(0.0, t - 0.022) / 0.09) if t >= 0.022 else 0.0
        out.append(attack(t) * s * (slaps + tail))
    return out


def drum_tom() -> list[float]:
    body = sweep(230.0, 135.0, 0.06, 0.2, 0.5)
    mix_at(body, envelope(lowpass(noise(0.1, 71), 2500.0), 0.02), 0.0, 0.25)
    return body


def drum_crash() -> list[float]:
    """Bright noise with a slow decay plus a few clashing metallic partials."""
    seconds = 1.3
    hiss = highpass(noise(seconds, 83), 3500.0)
    rng = random.Random(89)
    partials = [(rng.uniform(3000.0, 9000.0), rng.uniform(0.0, TWO_PI)) for _ in range(6)]
    out = []
    for n, s in enumerate(hiss):
        t = n / RATE
        metal = 0.15 * sum(math.sin(TWO_PI * f * t + p) for f, p in partials)
        out.append(attack(t, 0.001) * (s + metal) * math.exp(-t / 0.42))
    return out


def timer_ring() -> list[float]:
    """Rising four-note chime, rung twice."""
    notes = (1046.5, 1318.5, 1568.0, 2093.0)   # C6 E6 G6 C7
    out = silence(1.7)
    for rep in range(2):
        for i, freq in enumerate(notes):
            mix_at(out, bell(freq, 0.6, 0.18), rep * 0.75 + i * 0.12, 0.8)
    return out


def main() -> None:
    write_wav("reel_tick.wav", reel_tick(), -9.0)
    write_wav("reel_land.wav", reel_land(), -2.0)
    write_wav("dice_shake.wav", dice_shake(), -3.0)
    write_wav("dice_land.wav", dice_land(), -2.0)
    write_wav("drum_kick.wav", drum_kick(), -1.0)
    write_wav("drum_snare.wav", drum_snare(), -1.0)
    write_wav("drum_hat.wav", drum_hat(), -3.0)
    write_wav("drum_clap.wav", drum_clap(), -1.0)
    write_wav("drum_tom.wav", drum_tom(), -1.0)
    write_wav("drum_crash.wav", drum_crash(), -2.0)
    write_wav("timer_ring.wav", timer_ring(), -2.0)


if __name__ == "__main__":
    main()
