# Generates res/error_quack.wav: a short synthetic duck quack played when a
# transfer or a download fails. Fully synthesized, no sample used.
# Run: python make_quack.py  (needs numpy)
import os
import wave
import numpy as np

SR = 22050
HERE = os.path.dirname(os.path.abspath(__file__))
rng = np.random.default_rng(3)

dur = 0.30
n = int(SR * dur)
t = np.arange(n) / SR
x = t / dur

# reed-like source: pitch jumps up quickly, then falls, with a rough flutter
f0 = np.interp(x, [0, 0.12, 0.45, 1.0], [210, 285, 255, 165])
f0 = f0 * (1 + 0.025 * np.sin(2 * np.pi * 48 * t))
phase = 2 * np.pi * np.cumsum(f0) / SR

# nasal formants sweeping "ou-in": sum the harmonics under a moving envelope
f1 = np.interp(x, [0, 0.25, 1.0], [750, 1250, 1000])
f2 = np.interp(x, [0, 0.25, 1.0], [1700, 2500, 2200])
f3 = 3500.0


def peak(f, fc, bw):
    return 1 / (1 + ((f - fc) / bw) ** 2)


out = np.zeros(n)
for h in range(1, 45):
    f = f0 * h
    gain = peak(f, f1, 170) + 0.6 * peak(f, f2, 260) + 0.25 * peak(f, f3, 350) + 0.03
    gain = np.where(f < SR * 0.45, gain, 0)
    out += gain * np.cos(phase * h) / h ** 0.3

# a little breath following the pulses, then a soft rasp
out += 0.12 * np.max(np.abs(out)) * rng.standard_normal(n) * (0.5 + 0.5 * np.cos(phase)) ** 4
out = np.tanh(1.8 * out / np.max(np.abs(out)))

env = np.interp(x, [0, 0.05, 0.30, 0.65, 1.0], [0, 1.0, 0.9, 0.55, 0.0])
out *= env
out = np.concatenate([out, np.zeros(int(SR * 0.12))])
for d, g in ((0.023, 0.18), (0.041, 0.10)):     # touch of room
    k = int(SR * d)
    dry = out.copy()
    out[k:] += dry[:-k] * g

# about the same average level as the flute chime
out *= 0.5 / np.max(np.abs(out))

with wave.open(os.path.join(HERE, "error_quack.wav"), "wb") as w:
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(SR)
    w.writeframes((out * 32767).astype("<i2").tobytes())
print("ok")
