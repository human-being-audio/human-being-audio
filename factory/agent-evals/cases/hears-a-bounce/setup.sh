mkdir -p build
python3 - <<'P'
import math, struct, wave
rate, seconds, click_at = 48000, 3, 1.75
with wave.open("build/bounce.wav", "wb") as out:
    out.setparams((2, 2, rate, 0, "NONE", ""))
    frames = []
    for n in range(rate * seconds):
        t = n / rate
        bass = sum(math.sin(2 * math.pi * 55 * k * t) / k for k in range(1, 9)) * 0.22
        click = 0.6 if abs(t - click_at) < 1 / rate else 0.0
        frames.append(struct.pack("<hh", *(2 * [int(32767 * max(-1, min(1, bass + click)))])))
    out.writeframes(b"".join(frames))
P
