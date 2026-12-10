#!/usr/bin/env python3
"""
Synthesises Crumpy's Chess sound effects into audio/*.wav (stdlib only).

Everything is percussive: wood blocks, snares, toms, a kick and a crash,
built from decaying sines with pitch drops plus filtered noise. Butano mixes
at 16 kHz by default, so the files are written at that rate.

    python3 tools/make_sounds.py
"""
import math
import os
import random
import struct
import wave

RATE = 16000
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'audio')


def buffer(seconds):
    return [0.0] * int(seconds * RATE)


def mix(dst, src, at=0.0, gain=1.0):
    start = int(at * RATE)
    needed = start + len(src)
    if needed > len(dst):
        dst.extend([0.0] * (needed - len(dst)))
    for i, v in enumerate(src):
        dst[start + i] += v * gain
    return dst


def body(freq_start, freq_end, decay, seconds, drop=0.02):
    """Sine with an exponential pitch drop and amplitude decay (drum body)."""
    out = []
    phase = 0.0
    for i in range(int(seconds * RATE)):
        t = i / RATE
        f = freq_end + (freq_start - freq_end) * math.exp(-t / drop)
        phase += 2 * math.pi * f / RATE
        out.append(math.sin(phase) * math.exp(-t / decay))
    return out


def noise(decay, seconds, highpass=0.0, lowpass=1.0, seed=1):
    """Decaying noise burst with simple one-pole filters (0..1 coefficients)."""
    rng = random.Random(seed)
    out = []
    lp = 0.0
    prev_in = 0.0
    hp = 0.0
    for i in range(int(seconds * RATE)):
        t = i / RATE
        x = rng.uniform(-1, 1)
        lp += lowpass * (x - lp)
        hp = highpass * (hp + lp - prev_in) if highpass else lp
        prev_in = lp
        out.append(hp * math.exp(-t / decay))
    return out


def click(seconds=0.004, seed=7):
    return noise(seconds / 3, seconds, highpass=0.6, seed=seed)


def write(name, samples, peak=0.9):
    # gentle soft clip, then normalise
    samples = [math.tanh(1.4 * s) for s in samples]
    top = max(abs(s) for s in samples) or 1.0
    scale = peak / top
    # short fade at the very end so nothing pops
    fade = int(0.004 * RATE)
    for i in range(fade):
        samples[-1 - i] *= i / fade
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(OUT, name + '.wav')
    with wave.open(path, 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b''.join(struct.pack('<h', int(s * scale * 32767)) for s in samples))
    print(f'{path}: {len(samples) / RATE * 1000:.0f} ms')


# --- instruments -------------------------------------------------------------

def wood_block(pitch, seconds=0.09, seed=3):
    s = body(pitch * 1.25, pitch, 0.018, seconds, drop=0.006)
    mix(s, body(pitch * 2.7, pitch * 2.6, 0.008, seconds), gain=0.35)
    mix(s, click(seed=seed), gain=0.8)
    return s


def snare(seconds=0.2, tone=200, seed=11, snap=0.06):
    s = body(tone * 1.6, tone, 0.03, seconds, drop=0.01)
    mix(s, noise(snap, seconds, highpass=0.85, lowpass=0.7, seed=seed), gain=0.9)
    mix(s, click(seed=seed + 1), gain=0.6)
    return s


def tom(pitch, seconds=0.35, seed=21):
    s = body(pitch * 1.8, pitch, 0.11, seconds, drop=0.03)
    mix(s, noise(0.02, seconds, lowpass=0.3, seed=seed), gain=0.25)
    return s


def kick(seconds=0.4):
    s = body(160, 48, 0.16, seconds, drop=0.025)
    mix(s, click(seed=31), gain=0.5)
    return s


def crash(seconds=1.0, seed=41):
    return noise(0.32, seconds, highpass=0.92, lowpass=0.9, seed=seed)


# --- effects -----------------------------------------------------------------

def main():
    # Picking up a piece / menu cursor: a tiny high wood tick
    write('sfx_select', wood_block(1500, 0.05, seed=5), peak=0.55)

    # A piece landing: a woody tock with a soft low thump underneath
    move = wood_block(520, 0.11)
    mix(move, body(190, 140, 0.03, 0.11), gain=0.6)
    write('sfx_move', move, peak=0.8)

    # Capture: tock + a rimshot-style snare crack
    capture = wood_block(440, 0.2, seed=9)
    mix(capture, snare(0.2, tone=230, seed=13, snap=0.05), gain=1.0)
    write('sfx_capture', capture)

    # Check: a snare flam, "ba-DAP"
    check = mix(snare(0.12, tone=210, seed=17, snap=0.03), [], 0)
    mix(check, snare(0.28, tone=190, seed=19, snap=0.08), at=0.085, gain=1.5)
    write('sfx_check', check)

    # Checkmate: descending tom fill, then kick + crash
    mate = buffer(0.01)
    for i, (pitch, at) in enumerate([(220, 0.0), (170, 0.11), (130, 0.22), (100, 0.33)]):
        mix(mate, tom(pitch, 0.3, seed=50 + i), at=at, gain=0.9)
    mix(mate, kick(0.5), at=0.46, gain=1.3)
    mix(mate, snare(0.3, tone=180, seed=61, snap=0.1), at=0.46, gain=0.8)
    mix(mate, crash(1.1), at=0.46, gain=0.7)
    write('sfx_checkmate', mate)

    # Draw: two low tom hits, the second lower
    draw = mix(tom(130, 0.3, seed=70), [], 0)
    mix(draw, tom(95, 0.45, seed=71), at=0.18, gain=1.1)
    write('sfx_draw', draw, peak=0.8)

    # Undo: a quick shaker swish
    undo = noise(0.025, 0.09, highpass=0.9, seed=80)
    undo = [v * min(1.0, i / (0.02 * RATE)) for i, v in enumerate(undo)]
    write('sfx_undo', undo, peak=0.5)

    # Game start: kick + snare
    start = kick(0.25)
    mix(start, snare(0.22, tone=200, seed=90), at=0.14, gain=1.0)
    write('sfx_start', start, peak=0.8)


if __name__ == '__main__':
    main()
