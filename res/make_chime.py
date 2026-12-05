# Generates res/transfer_done.wav: a short, light pan flute arpeggio
# played when all tracks were transferred to the MiniDisc.
# Run: python make_chime.py  (needs numpy)
import os
import wave
import numpy as np

SR = 22050
HERE = os.path.dirname(os.path.abspath(__file__))
rng = np.random.default_rng(7)


def pan_flute(freq, dur):
    t = np.arange(int(SR * dur)) / SR
    # gentle vibrato that starts after the attack
    vib = 1 + 0.004 * np.sin(2 * np.pi * 5.5 * t) * np.clip(t / 0.12, 0, 1)
    phase = 2 * np.pi * freq * np.cumsum(vib) / SR
    # mostly the fundamental, a hint of overtones (hollow pipe sound)
    tone = np.sin(phase) + 0.12 * np.sin(2 * phase) + 0.05 * np.sin(3 * phase)
    # breath: noise band-limited around the note
    noise = rng.standard_normal(len(t))
    k = np.ones(8) / 8
    noise = np.convolve(noise, k, mode="same")
    breath = noise * np.sin(phase) * 0.25 + noise * 0.05
    # soft, "chiff" attack, then decay
    att = np.clip(t / 0.035, 0, 1) ** 1.5
    chiff = np.exp(-t / 0.02) * 0.6
    env = att * np.exp(-t / (dur * 0.45))
    return (tone + breath * (1 + chiff)) * env


notes = [(783.99, 0.00), (987.77, 0.10), (1174.66, 0.20), (1567.98, 0.30)]  # G5 B5 D6 G6
total = 1.15
out = np.zeros(int(SR * total))
for i, (f, start) in enumerate(notes):
    dur = 0.85 if i == len(notes) - 1 else 0.45
    s = pan_flute(f, dur) * (1.0 if i < len(notes) - 1 else 1.1)
    a = int(SR * start)
    out[a:a + len(s)] += s[: len(out) - a]

# a touch of room: tiny feedback delays
for d, g in ((0.045, 0.25), (0.083, 0.15), (0.131, 0.08)):
    n = int(SR * d)
    out[n:] += out[:-n] * g

# fade out the tail, light level (peak about -10 dBFS)
fade = int(SR * 0.15)
out[-fade:] *= np.linspace(1, 0, fade)
out *= 0.32 / np.max(np.abs(out))

with wave.open(os.path.join(HERE, "transfer_done.wav"), "wb") as w:
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(SR)
    w.writeframes((out * 32767).astype("<i2").tobytes())
print("ok")
