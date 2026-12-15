# SPDX-License-Identifier: AGPL-3.0-or-later
"""Render the multitrack, mastering pass and four matched comparison sets."""

import argparse
import hashlib
import json
import subprocess
from concurrent.futures import ThreadPoolExecutor

import numpy as np
import pyloudnorm
import soundfile as sf
from scipy import signal

import score
from score import BAR, BEAT, OUT, RATE

BIN = score.FILM / "build/learn/audio/bin"
METER = pyloudnorm.Meter(RATE)


def play(track, start=0, length=0, source=None, **changes):
    patch = json.loads(score.patch(track).read_text())
    params = patch.get("params", patch)
    params.update(track["changes"])
    params.update(changes)
    events = []
    for at, gate, pitch, velocity in track["notes"]:
        if start <= at < start + length:
            events.extend(
                [
                    (round((at - start) * BEAT), pitch, velocity / 127),
                    (round((at + gate - start) * BEAT), pitch, 0),
                ]
            )
    lanes = {key: [[t - start, v] for t, v in points] for key, points in track["lanes"].items()}
    product = track["product"]
    host = "print-instrument"
    frames = length * BEAT
    if source is not None:
        host = "music/perform" if product == "aperture" else "insert"
        frames = len(source)
    req = {
        "product": product,
        "preset": patch,
        "events": sorted(events),
        "frames": frames,
        "beatSamples": BEAT,
        "automation": [],
        "lanes": lanes,
        "chords": [],
    }
    raw = (json.dumps(req) + "\n").encode()
    if source is not None:
        raw += source.astype("f4").tobytes()
    x = np.frombuffer(subprocess.check_output([BIN / host], input=raw), "f4").reshape(frames, 2).copy()
    if not np.isfinite(x).all():
        raise ValueError(f"Invalid bounce from {product}")
    return x


def pcm(x):
    vals = np.rint(x.astype(float) * 8388608)
    if not (vals.max() < 8388608 and vals.min() >= -8388608):
        raise ValueError("PCM24 overflow")
    return vals / 8388608


def db(a):
    return 20 * np.log10(np.maximum(1e-12, a))


def hp(x, hz, order=2):
    return signal.sosfilt(signal.butter(order, hz, "highpass", fs=RATE, output="sos"), x, axis=0).astype("f4")


def sources(song, start, length):
    def bounce(key):
        raw = play(song["tracks"][key], start, length)
        print(
            key, "peak / RMS", round(db(abs(raw).max()), 2), round(db(np.mean(raw**2) ** 0.5), 2), flush=True
        )
        return key, raw

    with ThreadPoolExecutor(5) as pool:
        return dict(pool.map(bounce, song["tracks"]))


# Linear faders before the premix trim.
FADERS = {
    "kick": 1.0,
    "snare": 0.75,
    "hat": 0.28,
    "open": 0.162,
    "ghost": 0.29,
    "sub": 0.54,
    "reese": 0.61,
    "keys": 0.98,
    "pad": 0.33,
}


def shape(notes, start, n, ms):
    env = np.zeros(n, dtype="f4")
    t = np.arange(round(ms * RATE / 1000 * 6)) / RATE
    for beat, _, _, v in notes:
        at = round((beat - start) * BEAT)
        if 0 <= at < n:
            count = min(len(t), n - at)
            env[at : at + count] = (v / 120) ** 0.84 * np.exp(-np.maximum(0, t[:count] * 1000 / ms - 1))
    return env[:, None]


def grip(notes, start, n):
    env = np.ones(n, dtype="f4")
    curve = np.interp(
        np.arange(-144, 6400), [-144, 0, 1640, 2650, 5000, 6399], [1, 0.04, 0.05, 0.42, 0.96, 1]
    )
    for beat, *_ in notes:
        at = round((beat - start) * BEAT) - 144
        a, b = max(0, at), min(n, at + len(curve))
        if b > a:
            env[a:b] = curve[a - at : b - at]
    return env[:, None]


def window(x, beats, start, duration):
    send = np.zeros_like(x)
    for beat in beats:
        at = round((beat - start) * BEAT)
        if 0 <= at < len(x):
            section = x[at : at + round(duration * BEAT)].copy()
            section[-480:] *= np.linspace(1, 0, 480)[:, None]
            send[at : at + len(section)] = section
    return send


def fx_edits(fx, reply, snare, start):
    # The same stretched snare leads into each section.
    for bar in (8, 16, 24, 32, 40, 48, 56, 64, 72, 80, 88, 96, 104, 112, 120):
        at = bar * BAR - start * BEAT
        if not 0 < at < len(fx):
            continue
        size = 4 * BEAT if bar in (32, 64, 88) else 2 * BEAT
        source = hp(snare[BEAT : BEAT + size], 1000)
        rev = signal.resample_poly(source, 4, 1, axis=0)[:size][::-1]
        fx[at - size : at] += rev * np.linspace(0, 0.45, size)[:, None]
    # Cut one bounced echo, reverse it at half speed and answer the two-bar call.
    for bar in range(1, 128, 2):
        at = bar * BAR - start * BEAT
        if not 0 < at < len(reply) or bar in (31, 63, 87, 111, 127):
            continue
        t = at + round(0.75 * BEAT)
        tail = reply[t : t + BEAT // 2]
        if len(tail) == BEAT // 2:
            edit = signal.resample_poly(tail[::-1, ::-1], 2, 1, axis=0)
            reply[at + 3 * BEAT : at + 4 * BEAT] += edit * np.hanning(BEAT)[:, None] * 1.8


def articulate(tracks, raw, start, n):
    for k, hz, ms, pan in [
        ("hat", 3600, 18, 0.18),
        ("open", 2200, 52, -0.22),
        ("ghost", 350, 27, -0.12),
        ("snare", 118, 58, 0),
    ]:
        if k not in raw:
            continue
        a = hp(raw[k], hz) * shape(tracks[k]["notes"], start, n, ms)
        a[:, 0] *= 1 - pan
        a[:, 1] *= 1 + pan
        raw[k] = a


def mix(song, raw, start):
    tracks = song["tracks"]
    effects = song["effects"]
    n = len(raw["kick"])
    stems = {}
    for k, g in FADERS.items():
        tracks[k]["gain"] = g
        raw[k] *= g
    articulate(tracks, raw, start, n)
    stems["kick"] = hp(raw["kick"], 22)
    stems["kick"] += hp(stems["kick"], 1400) * 0.9
    stems["snare"] = raw["snare"]
    stems["tops"] = raw["hat"] + raw["open"] + raw["ghost"]
    duck = grip(tracks["kick"]["notes"], start, n)
    stems["sub"] = np.repeat(raw["sub"].mean(axis=1, keepdims=True), 2, axis=1) * duck
    uncut = raw["reese"] * (0.43 + 0.57 * duck)
    stems["reese"] = hp(uncut, 125, 4)
    lead = hp(raw["keys"], 265)
    pad = hp(raw["pad"], 260) * (0.72 + 0.28 * duck)
    stems["keys"] = lead + pad
    send = window(lead, song["throws"], start, 0.72)
    room = (
        pad
        + window(
            stems["snare"],
            [t for t, *_ in tracks["snare"]["notes"] if t % 8 == 7 or t % 32 == 25],
            start,
            0.58,
        )
        * 0.65
    )
    with ThreadPoolExecutor(2) as pool:
        tape = pool.submit(play, effects["remanence"], source=send)
        stems["fx"] = hp(play(effects["aperture"], source=room), 330) * 0.48
        stems["return"] = hp(tape.result(), 280) * 0.82
    fx_edits(stems["fx"], stems["return"], stems["snare"], start)
    for k, x in stems.items():
        x[-960:] *= np.linspace(1, 0, 960)[:, None]
        print(k, "mix peak / RMS", round(db(abs(x).max()), 2), round(db(np.mean(x**2) ** 0.5), 2), flush=True)
    return stems, uncut, lead


def print_mix(song, stems, folder):
    pre = sum(stems.values())
    trim = 0.51 / float(abs(pre).max())
    for track in song["tracks"].values():
        track["gain"] *= trim
    (folder / "stems").mkdir(exist_ok=True, parents=True)
    pre = np.zeros_like(pre, dtype=float)
    for k, x in stems.items():
        audio = pcm(x * trim)
        sf.write(folder / "stems" / f"{k}.wav", audio, RATE, subtype="PCM_24")
        pre += audio
    sf.write(folder / "premaster.wav", pre, RATE, subtype="PCM_24")
    master = play(song["effects"]["crestline"], source=pre)
    peak = tp(master)
    master *= min(1, 0.862 / peak)
    sf.write(folder / "master.wav", master, RATE, subtype="PCM_24")
    print("trim", trim, "master", db(peak), flush=True)
    return pre, trim


def tp(x):
    return float(
        max(
            abs(signal.resample_poly(x[max(0, i - 64) : i + 8 * BAR + 64], 4, 1, axis=0)).max()
            for i in range(0, len(x), 8 * BAR)
        )
    )


def build(preview):
    song = score.compose()
    start, length = (128, 32) if preview else (0, 512)
    folder = OUT / "preview" if preview else OUT
    raw = sources(song, start, length)
    stems, uncut, lead = mix(song, raw, start)
    del raw
    pre, trim = print_mix(song, stems, folder)
    if not preview:
        score.export(song)
        del stems
        stats = comparisons(song, pre, uncut, lead, trim)
        manifest(song, trim, stats)


def measure(x):
    return {
        "frames": len(x),
        "lufs": float(METER.integrated_loudness(x)),
        "truePeak": float(db(tp(x))),
        "rms": float(db(np.mean(x**2) ** 0.5)),
    }


def matched(folder, options):
    folder.mkdir(exist_ok=True, parents=True)
    shaped = []
    for x in options:
        y = x.astype(float)
        y[:48] *= np.linspace(0, 1, 48)[:, None]
        y[-240:] *= np.linspace(1, 0, 240)[:, None]
        y *= 10 ** ((-16 - METER.integrated_loudness(y)) / 20)
        shaped.append(y)
    gain = min(1.0, 0.83 / max(tp(x) for x in shaped))
    results = {}
    for label, x in zip("xyz", shaped, strict=True):
        path = folder / f"{label}.flac"
        sf.write(path, x * gain, RATE, subtype="PCM_16")
        decoded, rate = sf.read(path)
        m = measure(decoded)
        if rate != RATE or decoded.shape != (8 * BAR, 2) or m["truePeak"] >= -1:
            raise ValueError(f"Invalid output {path}: {m}")
        results[label] = m
    return results


def low_end(x):
    low = signal.sosfilt(signal.butter(6, 90, fs=RATE, output="sos"), x, axis=0)
    return {
        "stereoDb": float(db(np.mean(low**2) ** 0.5)),
        "monoDb": float(db(np.mean(low.mean(axis=1) ** 2) ** 0.5)),
    }


def comparisons(song, pre, uncut, lead, trim):
    a = slice(32 * BAR, 40 * BAR)
    b = slice(84 * BAR, 92 * BAR)
    dry = pre[a]
    released = sf.read(OUT / "master.wav", start=b.start, frames=8 * BAR)[0]

    def stem(name):
        return sf.read(OUT / "stems" / f"{name}.wav", start=a.start, frames=8 * BAR)[0]

    tracks = score.compose()["tracks"]
    raw = {}
    for k in ("hat", "open", "ghost"):
        tracks[k]["notes"] = [[round(t * 4) / 4, d, p, v] for t, d, p, v in tracks[k]["notes"]]
        raw[k] = play(tracks[k], 128, 32) * FADERS[k]
    articulate(tracks, raw, 128, len(dry))
    straight = sum(raw.values()) * trim + stem("kick") + stem("snare")
    bed = dry - stem("tops") - stem("kick") - stem("snare")
    bass = [uncut[a] * trim, stem("reese"), hp(uncut[a], 360, 4) * trim]
    music = dry - stem("reese")
    direct = dry - stem("return")
    tape = hp(play(song["effects"]["remanence"], source=lead[a]), 280) * (0.82 * trim)
    heavy = {"inputGain": 18.0, "clipDrive": 12.0, "ottDepth": 0.75}
    crushed = play(song["effects"]["crestline"], source=pre[b], **heavy)
    variants = {
        "05": [bed + straight, dry, bed + np.roll(straight, 1440, axis=0)],
        "06": [music + x for x in bass],
        "07": [direct, direct + tape, dry],
        "08": [pre[b], crushed, released],
    }
    isolated = {
        "05": [straight, stem("kick") + stem("snare") + stem("tops"), np.roll(straight, 1440, axis=0)],
        "06": [stem("sub") + x for x in bass],
        "07": [stem("keys"), stem("keys") + tape, stem("keys") + stem("return")],
    }
    low = {k: {"reese": low_end(x), "stack": low_end(x + stem("sub"))} for k, x in zip("xyz", bass)}
    with ThreadPoolExecutor(3) as pool:
        reports = dict(pool.map(lambda k: (k, matched(OUT / "comparisons" / k, variants[k])), variants))
        solos = dict(pool.map(lambda k: (k, matched(OUT / "isolated" / k, isolated[k])), isolated))
    return {"comparisons": reports, "isolated": solos, "below90Hz": low, "heavy": heavy}


def check_sum(stems, premaster, frames):
    total = np.zeros((frames, 2), np.int64)
    for path in [*stems, premaster]:
        with sf.SoundFile(path) as f:
            if (f.frames, f.channels, f.samplerate, f.subtype) != (frames, 2, RATE, "PCM_24"):
                raise ValueError(f"Incorrect format or length: {path}")
            total += f.read(dtype="int32").astype(np.int64) * (-1 if path == premaster else 1)
    if total.any():
        raise ValueError("Decoded stems must exactly null against premaster")


def manifest(song, trim, stats):
    stems = [
        OUT / "stems" / f"{name}.wav"
        for name in sorted({t["stem"] for t in song["tracks"].values()} | {"fx", "return"})
    ]
    check_sum(stems, OUT / "premaster.wav", 128 * BAR)
    paths = [*stems, OUT / "premaster.wav", OUT / "master.wav", OUT / "score.json"]
    for folder, pattern in [("midi", "*.mid"), ("comparisons", "*/*.flac"), ("isolated", "*/*.flac")]:
        paths.extend(sorted((OUT / folder).glob(pattern)))
    hashes = {str(p.relative_to(OUT)): hashlib.sha256(p.read_bytes()).hexdigest() for p in paths}
    stats.update(
        title="Blind Corner",
        key="F minor",
        bars=128,
        bpm=song["bpm"],
        sampleRate=RATE,
        frames=128 * BAR,
        trim=trim,
        stems=[p.stem for p in stems],
        sha256=hashes,
    )
    for name in ["premaster", "master"]:
        stats[name] = measure(sf.read(OUT / f"{name}.wav")[0])
    if stats["master"]["truePeak"] >= -1:
        raise ValueError("Master exceeds true peak ceiling")
    print(stats["master"], flush=True)
    (OUT / "manifest.json").write_text(json.dumps(stats, indent=2) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--preview", action="store_true")
    build(parser.parse_args().preview)
