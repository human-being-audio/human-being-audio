#!/usr/bin/env python3
# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy==2.5.5"]
# ///
"""Cut a product video from the Live takes: shots start on downbeats, the lossless take audio is joined at the
same bar lines, caption PNGs are overlaid. Writes <work>/edit/out/master.mov (ProRes 422 HQ, 1920x1080, 30 fps),
master-raw.wav (float, unmastered) and edl.json. finish_video.sh masters and encodes it.

Usage: build_video.py <video.json> [--audio-only]       (see examples/*/video.json)

Each EDL row is [take, first bar, end bar (exclusive), framing, caption-or-null]:
  wide   - Live's whole window (the session with its automation lanes), scaled to 1080p
  close  - the whole plug-in editor, as large as fits, padded with the editor's background colour
  detail - a 1:1 1920x1080 crop of the editor at the take's "detail" offset; the take's "cover" boxes (content px)
           paint over a line of text the crop's edge would cut
"""

import json
import subprocess
import sys
from pathlib import Path

import numpy as np
from media_common import SR, close_filter, detail_filter, load_json, take, wide_filter, work_dir, write_wav

FPS = 30


def main():
    cfg = load_json(sys.argv[1])
    work = work_dir(cfg)
    bar = 240.0 / cfg.get("bpm", 172)
    caps = Path(cfg.get("captions", work / "edit" / "caps")).expanduser()
    out = work / "edit" / "out"
    out.mkdir(parents=True, exist_ok=True)
    bg = cfg.get("bg", "0x0b0d12")
    wide = cfg.get("wide", [320, 68, 4800, 2700])
    takes_cfg = cfg.get("takes", {})
    names = sorted({row[0] for row in cfg["edl"]})
    takes = {n: take(work, n, cfg["pluginTitle"], takes_cfg.get(n)) for n in names}
    for n, tk in takes.items():
        print(f"{n}: bar 1 at {tk['onset']:.3f} s, sync {tk['d'] * 1000:.1f} ms, window {tk['rect']}")

    def framing(name, kind):
        tk, tc = takes[name], takes_cfg.get(name, {})
        if kind == "wide":
            return wide_filter(
                tc.get("wide", wide), tc.get("mask", cfg.get("mask", []))
            )  # a take's own mask: an active window's title bar is lighter
        if tk["rect"] is None:
            sys.exit(f"{name}: no '{cfg['pluginTitle']}' window in the take log; set takes.{name}.window")
        if kind == "close":
            return close_filter(tk["rect"], bg)
        if kind == "detail":
            return detail_filter(tk["rect"], tc.get("detail", cfg.get("detail", [24, 442])), tc.get("cover", []))
        sys.exit(f"unknown framing {kind}")

    gains = cfg.get("gainDb", {})
    xf = int(0.006 * SR)  # 6 ms equal-power joins
    # Each join ends 8 ms before its bar line: a hit on the outgoing take's line can start a few ms before the onset
    # grid puts it, and a fade that ends on the line plays its attack as a tick.
    guard = int(0.008 * SR)
    pieces, t_out, shots = [], 0.0, []
    cmd = ["ffmpeg", "-hide_banner", "-loglevel", "error", "-y"]
    graph, labels, inputs = [], [], 0
    for k, (name, b0, b1, kind, cap) in enumerate(cfg["edl"]):
        tk = takes[name]
        a0, a1 = tk["onset"] + (b0 - 1) * bar, tk["onset"] + (b1 - 1) * bar
        if a1 * SR > len(tk["audio"]):
            sys.exit(f"{name} bars {b0}-{b1} run past the end of the take ({len(tk['audio']) / SR:.1f} s)")
        lead = xf + guard if k else 0
        start = int(round(a0 * SR)) - lead
        end = int(round(a1 * SR)) - (guard if k < len(cfg["edl"]) - 1 else 0)
        chunk = tk["audio"][max(0, start) : end]
        if start < 0:
            chunk = np.pad(chunk, ((-start, 0), (0, 0)))
        pieces.append(chunk * 10 ** (gains.get(name, 0) / 20))
        t0, t1 = t_out, t_out + (b1 - b0) * bar
        f0, f1 = round(t0 * FPS), round(t1 * FPS)
        dur = (f1 - f0) / FPS
        src = a0 - tk["d"] + (f0 / FPS - t0)  # video time of this shot's first output frame
        shots.append([f0 / FPS, f1 / FPS, name, b0, b1, kind, cap])
        cmd += ["-ss", f"{max(src - 1.0, 0):.4f}", "-t", f"{dur + 2.0:.4f}", "-i", str(work / "takes" / f"{name}.mov")]
        vin, inputs = inputs, inputs + 1
        pre = max(0.0, min(1.0, src))
        chain = (
            f"[{vin}:v]fps={FPS},trim=start={pre:.4f}:duration={dur:.6f},setpts=PTS-STARTPTS,"
            f"{framing(name, kind)},format=rgba"
        )
        if cap:
            cmd += ["-loop", "1", "-framerate", str(FPS), "-t", f"{dur:.6f}", "-i", str(caps / f"{cap}.png")]
            cin, inputs = inputs, inputs + 1
            fade = (
                "fade=in:st=0.10:d=0.45:alpha=1"
                if k == len(cfg["edl"]) - 1
                else f"fade=in:st=0.12:d=0.28:alpha=1,fade=out:st={dur - 0.42:.3f}:d=0.30:alpha=1"
            )
            graph.append(
                f"{chain}[b{k}];[{cin}:v]format=rgba,{fade}[c{k}];"
                f"[b{k}][c{k}]overlay=0:0:format=auto,format=yuv420p,setsar=1[v{k}]"
            )
        else:
            graph.append(f"{chain},format=yuv420p,setsar=1[v{k}]")
        labels.append(f"[v{k}]")
        t_out = t1
    total_frames = round(t_out * FPS)
    graph.append("".join(labels) + f"concat=n={len(cfg['edl'])}:v=1:a=0[vout]")
    cmd += [
        "-filter_complex",
        ";".join(graph),
        "-map",
        "[vout]",
        "-r",
        str(FPS),
        "-c:v",
        "prores_ks",
        "-profile:v",
        "3",
        "-pix_fmt",
        "yuv422p10le",
        "-color_primaries",
        "bt709",
        "-color_trc",
        "bt709",
        "-colorspace",
        "bt709",
        str(out / "master.mov"),
    ]

    audio = pieces[0]
    ramp = np.linspace(0, np.pi / 2, xf)[:, None]
    for p in pieces[1:]:
        audio = np.concatenate([audio[:-xf], audio[-xf:] * np.cos(ramp) + p[:xf] * np.sin(ramp), p[xf:]])
    fade_n = int(bar * SR)  # fade out over the final bar (the end card)
    audio[-fade_n:] *= np.cos(np.linspace(0, np.pi / 2, fade_n))[:, None] ** 2
    target = int(round(total_frames / FPS * SR))
    audio = np.pad(audio, ((0, max(0, target - len(audio))), (0, 0)))[:target]
    write_wav(out / "master-raw.wav", audio)
    (out / "edl.json").write_text(json.dumps({"seconds": total_frames / FPS, "shots": shots}, indent=1))
    print(f"{total_frames / FPS:.2f} s, {len(cfg['edl'])} shots -> {out}")
    if "--audio-only" not in sys.argv:
        subprocess.run(cmd, check=True)
        print("wrote", out / "master.mov")


if __name__ == "__main__":
    main()
