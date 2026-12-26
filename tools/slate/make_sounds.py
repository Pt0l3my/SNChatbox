"""Sounds of the resonance slate (SNChatbox 1.14.0), synthesized from scratch: soft taps on glass over metal while an
NPC types, and a short resonant chime when the message goes out. 16-bit mono WAV, 44.1 kHz.

Usage: python3 make_sounds.py OUT_SOUND_FOLDER"""
import math, os, struct, sys, wave
import numpy as np

OUT = sys.argv[1]
os.makedirs(OUT, exist_ok=True)
SR = 44100
rng = np.random.default_rng(1402)


def write(name, x, gain):
    x = x / (np.max(np.abs(x)) + 1e-9) * gain
    data = (np.clip(x, -1, 1) * 32767).astype('<i2').tobytes()
    with wave.open(os.path.join(OUT, name), 'wb') as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(data)


def tap(strength):
    """One fingertip on the glass: a short filtered click with a faint metallic ring under it."""
    n = int(SR * 0.09)
    t = np.arange(n) / SR
    click = rng.standard_normal(n) * np.exp(-t * 900)
    k = np.array([0.25, 0.5, 0.25])
    click = np.convolve(click, k, mode='same')
    f = 2400 + rng.random() * 900
    ring = np.sin(2 * math.pi * f * t) * np.exp(-t * 120) * 0.25
    thud = np.sin(2 * math.pi * 180 * t) * np.exp(-t * 160) * 0.35
    return (click * 0.6 + ring + thud) * strength


# a few seconds of typing: bursts of taps with pauses, as someone thumbs out a message
length = int(SR * 3.2)
typing = np.zeros(length)
pos = int(SR * 0.05)
while pos < length - SR * 0.1:
    burst = rng.integers(3, 8)
    for _ in range(burst):
        s = tap(0.6 + rng.random() * 0.4)
        end = min(length, pos + len(s))
        typing[pos:end] += s[:end - pos]
        pos += int(SR * (0.07 + rng.random() * 0.08))
        if pos >= length - SR * 0.1:
            break
    pos += int(SR * (0.18 + rng.random() * 0.35))
fade = np.ones(length)
fade[-int(SR * 0.05):] = np.linspace(1, 0, int(SR * 0.05))
write('slate_typing.wav', typing * fade, 0.45)

# the message sent: two bell partials with a slow shimmer, Dwemer tuning-fork like
n = int(SR * 1.1)
t = np.arange(n) / SR
env = np.exp(-t * 4.5) * (1 - np.exp(-t * 400))
chime = (np.sin(2 * math.pi * 880 * t) + 0.6 * np.sin(2 * math.pi * 1318.5 * t + 0.3) + 0.25 * np.sin(2 * math.pi * 2637 * t)) * env
chime *= 1 + 0.15 * np.sin(2 * math.pi * 6 * t)
write('slate_sent.wav', chime, 0.35)
print('sounds written to', OUT)
