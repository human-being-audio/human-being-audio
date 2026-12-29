import functools
import math
import os
from pathlib import Path

import cv2 as cv
import numpy as np
from PIL import Image, ImageDraw, ImageFont

SOURCE = Path(os.environ.get("PV_SOURCE", Path.home() / "Movies/HBA - Prism Vein Walkthrough/Source")).resolve()
cv.setNumThreads(2)
A = (81, 221, 236)
G = (255, 191, 104)
W = (246, 247, 244)
M = (161, 181, 190)
BG = (10, 14, 18)


@functools.lru_cache(None)
def font(px, bold=False):
    return ImageFont.truetype(SOURCE / ("Inter-" + ("SemiBold" if bold else "Regular") + ".ttf"), px)


def txt(d, xy, s, size, col=W, b=False, anchor="lm"):
    d.text(xy, s, font=font(size, b), fill=col, anchor=anchor)


def rule(d, x0, y, x1, color=M):
    d.line((x0, y, x1, y), color, 2)


def wrapped(d, text, x, y, width, sz, ink, b=False, leading=12):
    line = ""
    for token in [*text.split(), ""]:
        test = (line + " " + token).strip()
        if not token or font(sz, b).getlength(test) > width:
            txt(d, (x, y), line, sz, ink, b)
            y += sz + leading
            line = token
        else:
            line = test
    return y


def design(num, title, headline, detail, tag, mode):
    img = Image.new("RGB", (1920, 1080), BG)
    d = ImageDraw.Draw(img)
    for i, h in enumerate([14, 30, 42, 24, 15, 9]):
        x = 66 + i * 9
        d.rounded_rectangle([x, 54 - h / 2, x + 4, 54 + h / 2], 2, fill=A)
    txt(d, (143, 53), "Prism Vein", 32, W, True)
    txt(d, (360, 54), "/", 30, M)
    txt(d, (405, 54), "LIVE 12", 22, M, True)
    txt(d, (1855, 54), num + "    /    " + title.upper(), 23, A, True, "rm")
    rule(d, 64, 101, 1855, (39, 51, 56))
    if mode == "split":
        txt(d, (72, 345), tag.upper(), 25, G, True)
        y = wrapped(d, headline, 68, 439, 555, 62, W, True, 9)
        wrapped(d, detail, 72, y + 40, 516, 32, M, False, 14)
        area = (632, 160, 1224, 780)
    elif mode == "full":
        area = (265, 120, 1390, 869)
    else:
        area = (68, 135, 1784, 804)
    if mode != "split":
        txt(d, (72, 1020), headline, 32, W, True)
        txt(d, (1850, 1020), detail, 27, A, False, "rm")
    else:
        txt(d, (72, 1016), "HUMAN BEING AUDIO", 20, M, True)
    return cv.cvtColor(np.asarray(img), cv.COLOR_RGB2BGR), area


def insert(bg, im, area, crop, zoom, focus, elapsed):
    x, y, w, h = area
    left, t, r, b = crop or (0, 0, im.shape[1], im.shape[0])
    s = min(w / (r - left), h / (b - t))
    wi, hi = round(s * (r - left)), round(s * (b - t))
    x += (w - wi) // 2
    y += (h - hi) // 2
    # Zoom into the target control without clipping the bounds of the source.
    z = 1 + (zoom - 1) * (0.5 - 0.5 * math.cos(math.pi * elapsed))
    u = (r + left) / 2
    v = (b + t) / 2
    if focus:
        a, c, fw, fh = focus
        u = min(r - (r - left) / (2 * z), max(left + (r - left) / (2 * z), a + fw / 2))
        v = min(b - (b - t) / (2 * z), max(t + (b - t) / (2 * z), c + fh / 2))
    sx = wi * z / (r - left)
    sy = hi * z / (b - t)
    m = np.array([[sx, 0, wi / 2 - u * sx], [0, sy, hi / 2 - v * sy]])
    cv.warpAffine(
        im, m, (wi, hi), dst=bg[y : y + hi, x : x + wi], flags=cv.INTER_LINEAR, borderMode=cv.BORDER_REPLICATE
    )
    if focus:
        a, c, fw, fh = focus
        xx = int(x + wi / 2 + (a - u) * sx)
        yy = int(y + hi / 2 + (c - v) * sy)
        ww = int(fw * sx)
        hh = int(fh * sy)
        for dx in [0, 1]:
            for dy in [0, 1]:
                q = (xx + dx * ww, yy + dy * hh)
                cv.line(bg, q, (q[0] + (1 - 2 * dx) * min(23, ww // 3), q[1]), G[::-1], 3, cv.LINE_AA)
                cv.line(bg, q, (q[0], q[1] + (1 - 2 * dy) * min(20, hh // 3)), G[::-1], 3, cv.LINE_AA)


def titlecard(im, end=False):
    scale = 0.60 if not end else 0.55
    bg = np.zeros((1080, 1920, 3), np.uint8)
    art = cv.resize(im, (round(1920 * scale), round(1080 * scale)), interpolation=cv.INTER_AREA)
    h, w = art.shape[:2]
    bg[540 - h // 2 : 540 - h // 2 + h, 1920 - w :] = art
    mask = np.ones((1080, 1920), np.float32)
    mask[:, : 1920 - w] = 0
    mask[:, 1920 - w : 1920 - w + 180] = np.linspace(0, 1, 180)
    mask *= np.minimum(1, np.maximum(0, (h / 2 - abs(np.arange(1080) - 540)) / 130))[:, None]
    bg = (bg * mask[:, :, None] + 10 * (1 - mask[:, :, None])).astype("uint8")
    p = Image.fromarray(bg[:, :, ::-1])
    d = ImageDraw.Draw(p)
    txt(d, (105, 322), "HUMAN BEING AUDIO", 28, A, True)
    txt(d, (96, 468), "Prism Vein", 116, W, True)
    rule(d, 105, 579, 230, G)
    if not end:
        txt(d, (104, 665), "Play a drum break", 52, W)
        txt(d, (104, 738), "in chords", 52, W)
        txt(d, (105, 918), "ABLETON LIVE 12     /     WALKTHROUGH", 23, M, True)
    else:
        txt(d, (104, 669), "humanbeingaudio.com", 41, W)
    return cv.cvtColor(np.asarray(p), cv.COLOR_RGB2BGR)


class Footage:
    def __init__(self):
        self.caps = {}
        self.cache = {}

    def read(self, name, sec):
        if name == "tine":
            return cv.imread(str(SOURCE / f"plates/tine{min(288, 1 + round(sec * 30)):04}.png"))
        if name.endswith((".png", ".jpg")):
            if name not in self.cache:
                self.cache[name] = cv.imread(str(SOURCE / "captures" / name))
            return self.cache[name]
        if name not in self.caps:
            self.caps[name] = cv.VideoCapture(str(SOURCE / "captures" / (name + ".mp4")))
        cap = self.caps[name]
        idx = round(sec * 30)
        if idx != round(cap.get(1)):
            cap.set(1, idx)
        ok, q = cap.read()
        assert ok, (name, sec)
        # Mask the capture badges, leaving the device and track names visible.
        q[:26, 10:85] = q[12, 110]
        if name == "play" or (name == "master" and sec > 31) or (name == "setup" and sec > 30.7):
            q[139:159, 586:661] = q[148, 670]
        if name == "setup" and sec < 27.5:
            q[564:723, 4:174] = q[565, 160]
        return q
