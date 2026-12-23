# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Write one stereo instrumental per product. The separate film edit supplies narration."""

import sys

import numpy as np
from scipy import signal

import parts
from sound import (
    BAR,
    BEAT,
    CHAPTERS,
    RATE,
    echo,
    fade,
    filt,
    level,
    peak,
    place,
    play,
    write,
    zero,
)


def kit():
    sounds = {}
    for name, patch, cut, decay, trim in [
        ("K", "21-broken-beat-snap", 29, 0.12, -3.8),
        ("S", "28 Roller Snap Snare", 162, 0.057, -4.1),
        ("C", "12 Layered Neuro Clap", 960, 0.058, -12),
        ("H", "50 Tight Closed Hat", 4800, 0.045, -16),
        ("A", "52 Grain Shaker", 4300, 0.046, -18),
        ("R", "35 Side Stick Click", 680, 0.038, -15),
        ("O", "51 Open Trash Hat", 3800, 0.13, -14),
        ("T", "48 Driven Fill Tom", 95, 0.075, -10),
    ]:
        a = play("kick-stencil" if name == "K" else "strike-body", patch, [(0, 0.22, 36, 0.97)], bars=0.5)
        shape = np.exp(-np.maximum(0, np.arange(len(a)) / RATE - 0.02) / decay)
        sounds[name] = fade(peak(filt(a, cut) * shape[:, None], trim))
    return sounds


def drums(style, shots):
    parts = {
        "step": [[0, 2.5], [0, 1.75, 2.5], [0, 2.5], [0, 0.75, 2.5, 3.5]],
        "half": [[0, 0.75, 3], [0, 1.5, 2.75], [0, 1.75, 3.5], [0, 1.25, 3.25]],
        "shuffle": [[0, 1.63, 2.5], [0, 0.54, 2.25], [0, 1.58, 2.78], [0, 1.8, 2.5, 3.82]],
        "jungle": [[0, 1.77, 2.5], [0, 0.75, 2.5], [0, 1.5, 2, 3.5], [0.5, 1.75, 2.52, 3.74]],
        "broken": [[0, 0.77, 2.28], [0, 1.25, 2.75], [0, 1.75, 2.5], [0, 1.52, 2.77, 3.48]],
        "pulse": [[0, 1, 2, 3], [0, 1, 2, 3], [0, 1, 2, 3], [0, 1, 2, 2.75, 3.5]],
        "triplet": [[0, 4 / 3, 8 / 3], [0, 4 / 3, 8 / 3], [0, 4 / 3, 8 / 3], [0, 4 / 3, 2, 8 / 3, 3.67]],
    }
    kick, back, top = zero(8), zero(8), zero(8)
    duck = np.ones((8 * BAR, 1))
    for b in range(8):
        for at in parts[style][b % 4]:
            place(kick, 4 * b + at, shots["K"], 0 if at in (0, 2.5) else -1.5)
            start = round((4 * b + at) * BEAT)
            sec = np.arange(min(13500, len(kick) - start))[:, None] / RATE
            duck[start : start + len(sec)] *= 1 - 0.79 * np.minimum(sec / 0.002, 1) * np.exp(-sec / 0.087)
        for at in [2] if style == "half" else [4 / 3, 10 / 3] if style == "triplet" else [1, 3]:
            place(back, 4 * b + at, shots["S"])
            place(back, 4 * b + at + 0.008, shots["C"])
        if style in ("jungle", "shuffle", "step", "broken"):
            place(back, 4 * b + (1.78 if b % 2 else 2.26), shots["S"], -12, 0.16)
            place(back, 4 * b + 3.76, shots["R"], -4, -0.4)
        n = 12 if style == "triplet" else 16
        swing = {"shuffle": 0.055, "jungle": 0.022, "broken": 0.048, "half": 0.014}.get(style, 0.004)
        for i in range(n):
            at = 4 * b + 4 * i / n + (i % 2) * swing
            if i % 2 and (b + i) % 3 == 0:
                continue
            place(top, at, shots["A" if i % 2 else "H"], -3 if i % 4 == 0 else -1, (0.26 if i % 2 else -0.21))
        if b % 2 == 0:
            place(top, 4 * b + 0.5, shots["O"], -1, 0.31)
        if b == 7:
            for j in range(5):
                place(
                    back,
                    4 * b + 2.75 + 0.25 * j,
                    signal.resample_poly(shots["T"], 100, 100 + j * 10),
                    j - 5,
                    (j - 2) * 0.27,
                )
    return kick, back, top, duck


def endcap(mix, tail, beat=0.75):
    stamp = zero(4)
    place(stamp, 0, fade(tail[:BAR].copy(), end=2.5))
    place(mix, 144, echo(stamp, beat, -7, 8, 470))
    for b in (4, 12, 20, 28):
        # Fold a little of the incoming sound back into the pickup.
        width = BEAT * (2 if b == 28 else 1)
        sample = filt(mix[b * BAR : b * BAR + width], 1600)[::-1].copy()
        if abs(sample).max() > 0.001:
            place(mix, 4 * b - width / BEAT, fade(peak(sample, -20), start=width / BEAT * 0.76, end=0.045))


def arrange_drums(name, shots):
    source = {"cutline": parts.cutline, "kick-stencil": parts.kick_stencil, "strike-body": parts.strike}[name]()
    solo = [fade(level(a, -14.9)) for a in source]
    mix = zero()
    for i, a in enumerate(solo):
        place(mix, 16 + 32 * i, a)
    bass = level(parts.backing({"cutline": 31, "kick-stencil": 29, "strike-body": 32}[name], name), -16.7)
    full = zero(8)
    if name == "cutline":
        for i, v in enumerate((2, 0, 1, 2)):
            place(full, 8 * i, fade(solo[v][(i % 2) * BAR * 2 : (i % 2 + 1) * BAR * 2].copy()))
        # The kit stays alone until the payoff.
        duck = 1 - 0.62 * np.exp(-np.mod(np.arange(8 * BAR), BEAT) / 3100)
        full += bass * duck[:, None]
        intro = solo[1][: BAR * 4] + bass[: BAR * 4] * duck[: BAR * 4, None]
    else:
        for i, style in enumerate(
            ["step", "broken", "shuffle"] if name == "kick-stencil" else ["jungle", "step", "half"]
        ):
            kick, snare, hats, duck = drums(style, shots)
            if name == "kick-stencil":
                support = hats + snare * 0.61
                centre = peak(solo[i], -3.8)
            else:
                support = kick + hats
                if i == 2:
                    support += snare * 0.71
                centre = peak(solo[i], -4.5)
            support[: 2 * BAR] *= 0.12
            support[2 * BAR : 4 * BAR] *= 0.53
            place(mix, 16 + i * 32, fade(support))
            if name == "kick-stencil":
                full[i * BAR * 3 : min(len(full), (i + 1) * BAR * 3)] = centre[: min(BAR * 3, len(full) - i * BAR * 3)]
            else:
                if i == 0:
                    full[: 4 * BAR] += centre[: 4 * BAR]
                if i == 1:
                    full[4 * BAR :] += centre[4 * BAR :]
                if i == 2:
                    full += centre * 0.6
        kick, snare, hats, duck = drums("step", shots)
        if name == "kick-stencil":
            pulse = abs(full).max(axis=1)
            from scipy.ndimage import maximum_filter1d, uniform_filter1d

            duck = 1 - 0.75 * uniform_filter1d(maximum_filter1d(pulse, size=2800), size=1900)[:, None]
            full += snare + hats
        else:
            full += kick + hats
        full += bass * duck
        intro = full[4 * BAR :].copy()
    place(mix, 0, fade(level(intro, -13), end=0.33))
    place(mix, 112, fade(level(full, -12.5), end=0.06))
    endcap(mix, full)
    return mix


def hitglide(shots):
    kick, snare, hats, _ = drums("jungle", shots)
    loop = peak(kick + snare + hats, -5)
    source = np.concatenate((loop[-2 * BAR :], loop))

    def voice(index, notes, shape):
        lane = [(0, (notes[-1] - 24) / 60)]
        for i, n in enumerate(notes):
            lane.extend([(8 + i * 4 - 0.02, lane[-1][1]), (8 + i * 4, (n - 24) / 60)])
        a = play("hitglide", index, lanes={"targetNote": lane, **shape}, source=source, bars=10)
        return a[2 * BAR :]

    return [
        voice(
            0,
            [41, 44, 41, 48, 41, 44, 51, 48],
            {"macro1": 0.14, "macro2": [0.09, 0.34, 0.74, 0.18, 0.6], "macro6": 0.23},
        ),
        voice(
            1,
            [41, 41, 51, 51, 44, 44, 48, 48],
            {"macro2": [0, 0.21, 0.74, 0.84, 0.21], "macro5": 0.23, "mix": 0.84},
        ),
        voice(
            2,
            [53, 53, 48, 48, 56, 56, 51, 51],
            {
                "captureStart": [0.01, 0.08, 0.41, 0.28, 0.11],
                "grainWidth": [0.82, 0.63, 0.24, 0.61, 0.85],
                "macro4": 0.24,
                "mix": 0.86,
            },
        ),
    ]


def floor(name):
    root, changes, patch = {
        "vitrelith": (30, [0, 8, 10, 7], "07-hollow-sub-knock"),
        "hba-2x9": (29, [0, 8, 10, 3, 5, 8, 10, 7], "30-punch-sub-bass"),
    }[name]
    pattern = []
    for n in changes:
        if name == "vitrelith":
            pattern.extend(
                [
                    [(0, 1.15, n, 0.94), (4 / 3, 0.52, n + 12, 0.8), (2, 1.2, n, 0.93)],
                    [(0, 0.58, n, 0.9), (4 / 3, 0.87, n, 0.83), (8 / 3, 0.68, n + 7, 0.9)],
                ]
            )
        else:
            pattern.append([(0, 1.39, n, 1), (1.52, 0.59, n + 12, 0.79), (2.47, 1.25, n, 0.9)])
    return play(name, patch, parts.line(root, pattern), {"macro1": 0.28})


def parts_for(name, shots):
    if name == "hitglide":
        return hitglide(shots)
    return {
        "tract-form": parts.tract,
        "subprint": parts.subprint,
        "torus-glide": parts.torus,
        "hba-g96": parts.hba_g96,
        "nitride": parts.nitride,
        "kymogram": parts.kymogram,
        "vitrelith": parts.vitrelith,
        "hba-2x9": parts.hba_2x9,
    }[name]()


def switch(voices, indices):
    result = zero(8)
    duration = len(result) // len(indices)
    for i, choice in enumerate(indices):
        start = i * duration
        place(result, start / BEAT, fade(voices[choice][start : start + duration].copy(), end=0.07, start=0.012))
    return result


def sections(name, shots):
    styles = {
        "tract-form": ("half", "shuffle", "step", "jungle"),
        "subprint": ("step", "half", "jungle", "step"),
        "torus-glide": ("half", "broken", "triplet", "pulse"),
        "hba-g96": ("half", "step", "broken", "shuffle"),
        "nitride": ("half", "shuffle", "pulse", "broken"),
        "kymogram": ("jungle", "half", "step", "jungle"),
        "vitrelith": ("triplet", "triplet", "half", "triplet"),
        "hba-2x9": ("half", "shuffle", "step", "step"),
        "hitglide": ("half", "broken", "jungle", "jungle"),
    }[name]
    solo = [level(filt(a, 30), -15.5) for a in parts_for(name, shots)]
    mix = zero()
    for i, part in enumerate(solo):
        kick, snare, hats, duck = drums(styles[i], shots)
        support = kick + snare + hats
        if name == "hitglide":
            support = hats + snare * 0.46
        if name == "kymogram" and i == 0:
            support[:] = 0
        if name == "torus-glide":
            support = kick + snare * 0.58 + hats * 0.69
        # Float the downbeat for two bars, then let the performer play against the rhythm.
        accents = np.interp(
            np.arange(len(part)) / BAR,
            [0, 1.99, 2, 3.99, 4, 5.99, 6, 7.73, 7.76, 8],
            [0, 0, 0.26, 0.34, 0.54, 0.54, 0.68, 0.68, 0, 0],
        )[:, None]
        backing = accents * support
        section = part * (1 - accents * (1 - duck)) + backing
        place(mix, 16 + 32 * i, fade(section, end=0.24 if i != 2 else 0.59))
    kick, snare, hats, duck = drums(styles[3], shots)
    rhythm = kick + snare + hats
    a, b, c = solo
    if name == "tract-form":
        layers = switch(solo, [0, 2, 1, 0, 2, 1, 2, 0])
        layers = echo(layers, 0.375, -13, 3, 950)
        tail = a
    elif name == "subprint":
        layers = switch(solo, [0, 2, 1, 2])
        layers += filt(b, 1350) * 0.32
        tail = b
    elif name == "torus-glide":
        layers = switch(solo, [2, 1, 0, 2])
        layers += 0.28 * filt(a, 1400)
        # The descending offbeat answer comes from the held spiral itself.
        answer = signal.resample_poly(filt(a, 540), 2, 1)
        place(layers, 0.5, answer[: len(layers)], -11, 0.35)
        tail = a
    elif name == "hitglide":
        layers = switch(solo, [0, 1, 2, 0])
        layers += filt(b, 860) * 0.27
        tail = c
    elif name == "hba-g96":
        layers = 0.56 * filt(a, 200) + 0.93 * b + 0.66 * echo(filt(c, 315), 0.75, -10, 3)
        tail = c + a * 0.5
    elif name == "nitride":
        layers = 0.45 * filt(a, 220) + 0.78 * echo(filt(b, 320), 0.75, -10, 4) + c * 0.88
        tail = b
    elif name == "kymogram":
        layers = 0.72 * filt(b, 190) + c
        rhythm = 0.93 * a + 0.39 * kick + 0.32 * snare
        tail = c
    elif name == "vitrelith":
        layers = echo(filt(a, 145), 1 / 3, -12, 4) + 0.55 * filt(b, 200) + 0.60 * filt(c, 210) + level(floor(name), -16)
        tail = a + c * 0.63
    elif name == "hba-2x9":
        layers = (
            0.56 * filt(a, 180)
            + 0.41 * filt(b, 235)
            + 0.78 * echo(filt(c, 185), 0.75, -15, 3)
            + level(floor(name), -15.6)
        )
        tail = a + c * 0.62
    else:
        raise ValueError(f"Unknown instrument: {name!r}")
    full = level(layers, -14.4) * duck + rhythm
    intro = (full[: 4 * BAR] if name == "subprint" else full[4 * BAR :]).copy()
    intro[3 * BAR :] = fade(intro[3 * BAR :], end=0.38)
    place(mix, 0, fade(level(intro, -12.8), end=0.33))
    place(mix, 112, fade(level(full, -12.4), end=0.14))
    endcap(mix, level(tail, -15) + rhythm * 0.64, 1 / 3 if name == "vitrelith" else 0.75)
    return mix


if __name__ == "__main__":
    shots = kit()
    for name in sys.argv[1:] or CHAPTERS:
        score = (
            arrange_drums(name, shots) if name in ("kick-stencil", "strike-body", "cutline") else sections(name, shots)
        )
        write(name, score)
