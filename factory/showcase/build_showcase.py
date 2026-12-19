#!/usr/bin/env python3
"""Build and encode the Human Being Audio web showcase clips + waveform manifest.

Canonical developer commands:
    python3 factory/showcase/build_showcase.py [--keep-wav /path/to/dir]
    python3 factory/showcase/build_showcase.py --product strike-body
    python3 factory/showcase/build_showcase.py --measure [slug]
    python3 factory/showcase/build_showcase.py --check [slug]
"""

from __future__ import annotations

import argparse
import json
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

# One list of the products with clips, shared with the CI planner.
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "quality"))
from native import SHOWCASE_PRODUCTS, catalog

REPO_ROOT = Path(__file__).resolve().parents[2]
SHOWCASE_DIR = REPO_ROOT / "factory" / "showcase"
BUILD_DIR = SHOWCASE_DIR / "build"
WEB_AUDIO_DIR = REPO_ROOT / "web" / "public" / "audio"
WEB_MANIFEST = REPO_ROOT / "web" / "app" / "audioManifest.json"

PEAK_BARS = 64
# Canonical minimum bar height written to audioManifest.json.
# web/app/showcase/draw-spectrum.ts keeps a matching defensive 0.08 floor at render time.
PEAK_FLOOR = 8


def read_wav_peaks(wav_path: Path, num_bars: int = PEAK_BARS) -> tuple[float, list[int]]:
    """Read 32-bit float stereo WAV and compute exact duration + perceptual peak bars (8..100)."""
    data = wav_path.read_bytes()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError(f"Unexpected WAV header in {wav_path}")
    offset = 12
    sample_rate = 48000
    channels = 2
    pcm = b""
    while offset + 8 <= len(data):
        cid = data[offset : offset + 4]
        csize = struct.unpack_from("<I", data, offset + 4)[0]
        body = data[offset + 8 : offset + 8 + csize]
        if cid == b"fmt ":
            _, channels, sample_rate = struct.unpack_from("<HHI", body, 0)
        elif cid == b"data":
            pcm = body
            break
        offset += 8 + csize + (csize & 1)

    total_floats = len(pcm) // 4
    frames = total_floats // channels
    duration = frames / float(sample_rate)
    samples = struct.unpack(f"<{total_floats}f", pcm)

    raw_peaks: list[float] = []
    for b in range(num_bars):
        start_f = int(b * frames / num_bars)
        end_f = max(start_f + 1, int((b + 1) * frames / num_bars))
        # Blend RMS and peak so visual envelope shows both groove punch and sustain body
        pk = 0.0
        sq = 0.0
        cnt = 0
        stride = max(1, (end_f - start_f) // 256)
        for f in range(start_f, end_f, stride):
            left = samples[f * channels]
            right = samples[f * channels + 1] if channels > 1 else left
            a = max(abs(left), abs(right))
            if a > pk:
                pk = a
            sq += 0.5 * (left * left + right * right)
            cnt += 1
        rms = math.sqrt(sq / max(1, cnt))
        raw_peaks.append(0.55 * pk + 0.45 * min(1.0, rms * 1.9))

    max_v = max(raw_peaks) if raw_peaks else 1.0
    max_v = max(max_v, 1e-4)
    bars = [max(PEAK_FLOOR, min(100, round(math.pow(v / max_v, 0.78) * 100))) for v in raw_peaks]
    return round(duration, 2), bars


def require_ffmpeg() -> None:
    if shutil.which("ffmpeg") is None:
        raise RuntimeError("ffmpeg is required to encode or measure showcase MP3s")


def read_mp3_peaks(mp3_path: Path, num_bars: int = PEAK_BARS) -> tuple[float, list[int]]:
    """Decode an MP3 to 48 kHz stereo 32-bit float WAV and compute duration + peak bars (PEAK_FLOOR..100)."""
    with tempfile.TemporaryDirectory(prefix="hba-measure-") as tmp_dir:
        wav_path = Path(tmp_dir) / "decoded.wav"
        run(
            [
                "ffmpeg",
                "-y",
                "-v",
                "error",
                "-i",
                str(mp3_path),
                "-ar",
                "48000",
                "-ac",
                "2",
                "-c:a",
                "pcm_f32le",
                str(wav_path),
            ]
        )
        return read_wav_peaks(wav_path, num_bars)


def selected_manifest_products(manifest: dict, product: str | None) -> list[str]:
    if product is None:
        return list(manifest.keys())
    if not manifest.get(product):
        raise ValueError(f"No manifest entries for {product}")
    return [product]


def mp3_path_for(slug: str, clip: dict) -> Path:
    clip_id = clip["id"]
    expected = f"/audio/{slug}/{clip_id}.mp3"
    src = clip.get("src")
    if src != expected:
        raise ValueError(f"{slug}/{clip_id}: expected src {expected!r}, got {src!r}")
    mp3_path = WEB_AUDIO_DIR / slug / f"{clip_id}.mp3"
    if not mp3_path.is_file():
        raise FileNotFoundError(f"Missing MP3 for {slug}/{clip_id}: {mp3_path}")
    return mp3_path


def measure_manifest_clips(
    manifest: dict, slugs: list[str], jobs: int
) -> list[tuple[str, int, str, float, list[int]]]:
    targets = [
        (slug, index, clip["id"], mp3_path_for(slug, clip))
        for slug in slugs
        for index, clip in enumerate(manifest[slug])
    ]

    def measure_one(target: tuple[str, int, str, Path]) -> tuple[str, int, str, float, list[int]]:
        slug, index, clip_id, mp3_path = target
        duration, peaks = read_mp3_peaks(mp3_path, PEAK_BARS)
        return slug, index, clip_id, duration, peaks

    with ThreadPoolExecutor(max_workers=jobs) as pool:
        return list(pool.map(measure_one, targets))


def measure_manifest(product: str | None, jobs: int) -> int:
    require_ffmpeg()
    manifest = json.loads(WEB_MANIFEST.read_text())
    slugs = selected_manifest_products(manifest, product)
    measured = measure_manifest_clips(manifest, slugs, jobs)
    for slug, index, _clip_id, duration, peaks in measured:
        clip = manifest[slug][index]
        clip["duration"] = duration
        clip["peaks"] = peaks
    WEB_MANIFEST.write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"Measured {len(measured)} clips ({len(slugs)} products) -> {WEB_MANIFEST}")
    return 0


def check_manifest(product: str | None, jobs: int) -> int:
    require_ffmpeg()
    manifest = json.loads(WEB_MANIFEST.read_text())
    slugs = selected_manifest_products(manifest, product)
    measured = measure_manifest_clips(manifest, slugs, jobs)
    mismatches: list[tuple[str, str, float, float, float, int]] = []
    for slug, index, clip_id, duration, peaks in measured:
        clip = manifest[slug][index]
        if clip["duration"] != duration or clip["peaks"] != peaks:
            diffs = [abs(a - b) for a, b in zip(peaks, clip["peaks"])]
            mean_diff = sum(diffs) / len(diffs) if diffs else 0.0
            max_diff = max(diffs) if diffs else 0
            mismatches.append((slug, clip_id, clip["duration"], duration, mean_diff, max_diff))
    if not mismatches:
        print(f"OK: {len(measured)} clips ({len(slugs)} products) match their MP3s")
        return 0
    bad_slugs = list(dict.fromkeys(slug for slug, *_ in mismatches))
    for slug, clip_id, old_dur, new_dur, mean_diff, max_diff in mismatches:
        print(
            f"{slug}/{clip_id}: manifest duration {old_dur}s vs MP3 {new_dur}s, "
            f"mean bar diff {mean_diff:.2f}, max {max_diff}",
            file=sys.stderr,
        )
    if len(bad_slugs) == 1:
        remedy = f"python3 factory/showcase/build_showcase.py --measure {bad_slugs[0]}"
    else:
        remedy = "python3 factory/showcase/build_showcase.py --measure"
    print(f"Manifest peaks or durations do not match the encoded MP3s. Fix with: {remedy}", file=sys.stderr)
    return 1


def run(cmd: list[str], cwd: Path | None = None) -> None:
    subprocess.run(cmd, cwd=cwd, check=True)


def encode_clip(item: dict) -> tuple[str, dict]:
    product = item["product"]
    clip_id = item["id"]
    wav_path = Path(item["wav"])
    out_dir = WEB_AUDIO_DIR / product
    out_dir.mkdir(parents=True, exist_ok=True)
    mp3_path = out_dir / f"{clip_id}.mp3"

    run(
        [
            "ffmpeg",
            "-y",
            "-v",
            "error",
            "-i",
            str(wav_path),
            "-ar",
            "48000",
            "-ac",
            "2",
            "-c:a",
            "libmp3lame",
            "-q:a",
            "2",
            "-map_metadata",
            "-1",
            str(mp3_path),
        ]
    )

    stats = subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-i",
            str(mp3_path),
            "-af",
            "loudnorm=print_format=json:stats_file=-",
            "-f",
            "null",
            "-",
        ],
        capture_output=True,
        text=True,
        check=True,
    )
    peak = float(json.loads(stats.stdout)["input_tp"])
    if not math.isfinite(peak) or peak > -1.0:
        raise ValueError(f"{mp3_path}: decoded peak {peak:.2f} dBTP exceeds the -1 dBTP delivery ceiling")

    duration, peaks = read_mp3_peaks(mp3_path, PEAK_BARS)
    return product, {
        "id": clip_id,
        "title": item["title"],
        "tag": item["tag"],
        "bpm": round(item["bpm"]),
        "key": item["key"],
        "note": item["note"],
        "duration": duration,
        "src": f"/audio/{product}/{clip_id}.mp3",
        "peaks": peaks,
    }


def main() -> int:
    catalog_products = list(catalog.products())
    parser = argparse.ArgumentParser(description="Build the Human Being Audio web showcase clips.")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument(
        "--product",
        choices=catalog_products,
        default=None,
        help="Only re-encode and update manifest entries for one studio product",
    )
    mode.add_argument(
        "--measure",
        nargs="?",
        const="",
        default=None,
        metavar="SLUG",
        help="Measure duration and peaks from existing MP3s (all manifest products, or one slug)",
    )
    mode.add_argument(
        "--check",
        nargs="?",
        const="",
        default=None,
        metavar="SLUG",
        help="Verify manifest durations and peaks match existing MP3s (all manifest products, or one slug)",
    )
    parser.add_argument("--keep-wav", type=Path, default=None, help="Directory to keep rendered WAVs for ear checks")
    parser.add_argument(
        "--jobs",
        type=int,
        default=max(1, min(8, os.cpu_count() or 4)),
        help="Parallel ffmpeg worker count",
    )
    args = parser.parse_args()
    if args.measure is not None or args.check is not None:
        if args.keep_wav is not None:
            parser.error("--keep-wav cannot be combined with --measure or --check")
        raw_slug = args.measure if args.measure is not None else args.check
        target = raw_slug or None
        if target is not None and target not in catalog_products:
            choices = ", ".join(catalog_products)
            parser.error(f"invalid product: {target!r} (choose from {choices})")
        return measure_manifest(target, args.jobs) if args.measure is not None else check_manifest(target, args.jobs)
    if args.product and args.product not in SHOWCASE_PRODUCTS:
        supported = ", ".join(SHOWCASE_PRODUCTS)
        raise ValueError(f"No showcase recipe for {args.product} (supported: {supported})")
    require_ffmpeg()

    cpm_cache = os.environ.get("CPM_SOURCE_CACHE", str(Path.home() / ".cache" / "CPM"))
    cmake_cmd = [
        "cmake",
        "-S",
        str(SHOWCASE_DIR),
        "-B",
        str(BUILD_DIR),
        "-DCMAKE_BUILD_TYPE=Release",
        f"-DCPM_SOURCE_CACHE={cpm_cache}",
    ]
    if shutil.which("ninja") and not (BUILD_DIR / "CMakeCache.txt").exists():
        cmake_cmd[1:1] = ["-G", "Ninja"]
    run(cmake_cmd)
    run(["cmake", "--build", str(BUILD_DIR), "--parallel"])

    tmp_ctx = None
    if args.keep_wav:
        wav_dir = args.keep_wav
        wav_dir.mkdir(parents=True, exist_ok=True)
    else:
        tmp_ctx = tempfile.TemporaryDirectory(prefix="hba-showcase-")
        wav_dir = Path(tmp_ctx.name)

    try:
        render_cmd = [str(BUILD_DIR / "studio-showcase"), str(REPO_ROOT), str(wav_dir)]
        if args.product:
            render_cmd.append(args.product)
        run(render_cmd)
        raw_items = json.loads((wav_dir / "raw-manifest.json").read_text())
        if args.product:
            raw_items = [item for item in raw_items if item["product"] == args.product]
            if not raw_items:
                raise ValueError(f"No showcase recipe for {args.product}")
        manifest = json.loads(WEB_MANIFEST.read_text()) if WEB_MANIFEST.exists() else {}
        for product in {item["product"] for item in raw_items}:
            manifest[product] = []

        # Encode clips in parallel to crisp, stripped VBR MP3 (~190-220 kbps, 48 kHz stereo)
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            encoded = list(pool.map(encode_clip, raw_items))

        for product, entry in encoded:
            manifest.setdefault(product, []).append(entry)

        # A retired product's clips leave with its code.
        ordered = {slug: manifest[slug] for slug in catalog_products if slug in manifest}

        WEB_MANIFEST.write_text(json.dumps(ordered, indent=2) + "\n")
        total_kb = sum(p.stat().st_size for p in WEB_AUDIO_DIR.rglob("*.mp3")) / 1024.0
        print(f"Encoded {len(raw_items)} clips ({total_kb:.0f} KB total across showcase) -> {WEB_MANIFEST}")
    finally:
        if tmp_ctx is not None:
            tmp_ctx.cleanup()
    return 0


if __name__ == "__main__":
    sys.exit(main())
