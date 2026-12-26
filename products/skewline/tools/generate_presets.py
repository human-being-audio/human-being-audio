#!/usr/bin/env python3
"""Generate Skewline's 24 factory presets and programs.txt."""

import argparse
import json
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import line_routes, macro_problems, names_of, own_routes

PRODUCT = Path(__file__).resolve().parent.parent
OUT = PRODUCT / "presets"

# A gesture can drive several related controls. Amounts are fractions of each destination's reach.
GESTURES = {
    "Mirror": "phaseScale -0.667",
    "Grid": "snap 0.85",
    "Unfold": "unfold 0.85",
    "Bounce": "bounce 0.8",
    "Spread": "stereoSpread 0.75",
    "Shade": "tilt -0.85, shear -0.34",
    "Slide": "scrub 0.65",
    "Dry": "mix -0.9",
    "Anchor": "subPivot 0.16, tilt -0.4",
    "Scatter": "unfold -0.72, stereoSpread -0.55",
    "Thaw": "phaseMix -0.92, unfold 0.28",
    "Center": "center -0.78, scrub -0.17",
    "Curve": "warp7 -0.8, warp9 0.75, unfold -0.25",
    "Glide": "shear -0.84, scrub -0.27",
    "Turn": "stereoSpread -0.91, scrub 0.23",
    "Stairs": "reorder -0.88, snap 0.45",
    "Rise": "bouncePhase 0.75, unfold 0.25",
    "Flare": "tilt 0.65, warp10 -0.8, unfold -0.42",
    "Cloud": "phaseScale -0.48, stereoSpread -0.5, unfold -0.23",
    "Bend": "shear -0.62, unfold 0.3",
    "Chop": "cohesion -0.4, focus -0.18, unfold -0.31",
    "Shimmer": "bounce 0.55, bounceRate 0.65, unfold 0.19",
    "Narrow": "stereoSpread -0.54, unfold -0.55, scrub 0.12",
    "Pull": "warp7 0.96, warp8 0.83, unfold 0.33",
    "Fuse": "cohesion 0.32, focus 0.45, unfold 0.27",
    "Invert": "unfold -0.95, shear -0.35",
    "Loose": "snap -0.51, unfold -0.24",
    "Smear": "phaseScale -0.53, shear 0.25, unfold 0.17",
    "Swing": "warp6 0.82, warp10 -0.54, scrub -0.31",
    "Sprint": "bounceRate 0.86, shear 0.4, unfold 0.25",
    "Lag": "bounceRate -0.51, shear -0.33, unfold -0.23",
    "Smooth": "bounce -0.4, unfold 0.54, scrub -0.11",
    "Fold": "phaseScale -1, center -0.43, unfold 0.28",
    "Weave": "warp4 0.75, warp6 -0.65, warp8 0.85, unfold 0.3",
    "Advance": "shear 0.93, unfold -0.21",
    "Gather": "reorder -0.8, cohesion 0.28",
    "Stretch": "phaseScale 0.7, unfold -0.25",
}

PRESETS = [
    ("init", "Init", "Init", {}, ""),
    (
        "palindromic-break",
        "Palindromic Break",
        "Palindrome",
        {"phaseScale": 0.0, "center": 0.5, "subPivot": 115.0, "captureLen": "1 bar", "crestSafe": 0.85, "mix": 0.92},
        "Thaw Center Anchor Glide Flare Spread Scatter Dry",
    ),
    (
        "beat-1-bloom",
        "Beat 1 Bloom",
        "Palindrome",
        {"phaseScale": 0.12, "center": 0.06, "shear": -0.25, "subPivot": 130.0, "tilt": 1.8},
        "Stretch Anchor Unfold Swing Flare Turn Shimmer Dry",
    ),
    (
        "whisper-glass",
        "Whisper Glass",
        "Palindrome",
        {"phaseScale": 0.42, "phaseMix": 0.85, "stereoSpread": 0.45, "tilt": 2.4, "captureLen": "2 bars"},
        "Thaw Narrow Flare Glide Scatter Anchor Swing Dry",
    ),
    (
        "reverse-sub-lock",
        "Reverse Sub Lock",
        "Palindrome",
        {"phaseScale": -1.0, "center": 0.5, "subPivot": 140.0, "cohesion": 0.72, "mix": 1.0},
        "Thaw Anchor Glide Unfold Bounce Spread Shade Dry",
    ),
    (
        "transient-stretch",
        "Transient Stretch",
        "Palindrome",
        {"phaseScale": 1.85, "padMode": "Linear 2×", "subPivot": 100.0, "crestSafe": 0.9},
        "Fold Center Unfold Glide Anchor Spread Shade Dry",
    ),
    (
        "snare-pull-ahead",
        "Snare Pull Ahead",
        "Breaks",
        {"shear": -0.68, "focus": 0.42, "cohesion": 0.68, "subPivot": 125.0, "warp7": -0.55, "warp8": -0.42},
        "Pull Chop Curve Grid Unfold Spread Anchor Dry",
    ),
    (
        "slingshot-break",
        "Slingshot Break",
        "Breaks",
        {"shear": 0.74, "snap": 0.55, "snapDiv": "16 steps", "bounce": 0.28, "bounceRate": 4.0, "subPivot": 110.0},
        "Bend Loose Shimmer Fuse Unfold Turn Anchor Dry",
    ),
    (
        "jungle-zipper",
        "Jungle Zipper",
        "Breaks",
        {"captureLen": "1/2 bar", "reorderMode": "Reverse", "reorder": 0.75, "cohesion": 0.62, "stereoSpread": 0.35},
        "Gather Fuse Glide Bounce Mirror Turn Anchor Dry",
    ),
    (
        "quantized-ghosts",
        "Quantized Ghosts",
        "Breaks",
        {"snap": 0.92, "snapDiv": "32 steps", "unfold": -0.45, "focus": 0.28, "cohesion": 0.42},
        "Loose Unfold Glide Cloud Bounce Spread Anchor Dry",
    ),
    (
        "half-bar-tuck",
        "Half Bar Tuck",
        "Breaks",
        {"captureLen": "1/2 bar", "padMode": "Circular 1×", "shear": -0.42, "warp12": 0.5, "warp14": -0.5},
        "Advance Swing Mirror Bounce Unfold Spread Anchor Dry",
    ),
    (
        "pitch-staircase",
        "Pitch Staircase",
        "Reorder",
        {"reorderMode": "Pitch Up", "reorder": 1.0, "cohesion": 0.58, "focus": 0.4, "subPivot": 120.0},
        "Stairs Fuse Swing Unfold Bend Spread Anchor Dry",
    ),
    (
        "falling-partials",
        "Falling Partials",
        "Reorder",
        {"reorderMode": "Pitch Down", "reorder": 0.95, "cohesion": 0.48, "phaseScale": 0.72, "stereoSpread": 0.3},
        "Gather Smear Chop Glide Bounce Turn Anchor Dry",
    ),
    (
        "loud-first-cascade",
        "Loud First Cascade",
        "Reorder",
        {"reorderMode": "Loud First", "reorder": 0.88, "unfold": 0.62, "cohesion": 0.7, "subPivot": 100.0},
        "Stairs Invert Chop Glide Bounce Spread Anchor Dry",
    ),
    (
        "interleaved-chords",
        "Interleaved Chords",
        "Reorder",
        {"reorderMode": "Interleave", "reorder": 1.0, "captureLen": "2 bars", "cohesion": 0.66, "stereoSpread": 0.55},
        "Stairs Narrow Cloud Bend Unfold Flare Anchor Dry",
    ),
    (
        "seed-27-glitch",
        "Seed 27 Glitch",
        "Reorder",
        {"reorderMode": "Shuffle", "reorder": 1.0, "seed": 27.0, "cohesion": 0.32, "focus": 0.25, "snap": 0.65},
        "Gather Chop Loose Cloud Bounce Spread Shade Dry",
    ),
    (
        "spectral-ripple",
        "Spectral Ripple",
        "Bounce",
        {"bounce": 0.65, "bounceRate": 6.0, "bouncePhase": 45.0, "subPivot": 120.0, "stereoSpread": 0.38},
        "Smooth Sprint Rise Bend Unfold Turn Anchor Dry",
    ),
    (
        "slow-dispersion",
        "Slow Dispersion",
        "Bounce",
        {"bounce": 0.85, "bounceRate": 2.0, "captureLen": "2 bars", "phaseScale": 0.8, "tilt": -1.5},
        "Smooth Sprint Cloud Bend Flare Turn Anchor Dry",
    ),
    (
        "chirp-echo-grid",
        "Chirp Echo Grid",
        "Bounce",
        {"bounce": 0.58, "bounceRate": 11.0, "snap": 0.5, "snapDiv": "16 steps", "cohesion": 0.2},
        "Smooth Lag Loose Fuse Bend Spread Anchor Dry",
    ),
    (
        "ribbon-braid",
        "Ribbon Braid",
        "IDM",
        {
            "warp3": -0.6,
            "warp5": 0.65,
            "warp7": -0.5,
            "warp9": 0.72,
            "warp11": -0.62,
            "warp13": 0.55,
            "stereoSpread": 0.48,
            "cohesion": 0.35,
        },
        "Weave Narrow Bend Cloud Bounce Unfold Anchor Dry",
    ),
    (
        "sub-safe-scatter",
        "Sub Safe Scatter",
        "IDM",
        {
            "subPivot": 160.0,
            "subMono": True,
            "reorderMode": "Shuffle",
            "reorder": 0.82,
            "seed": 11.0,
            "cohesion": 0.14,
            "bounce": 0.4,
            "bounceRate": 9.0,
        },
        "Gather Smooth Anchor Mirror Glide Spread Flare Dry",
    ),
    (
        "amplitude-fan",
        "Amplitude Fan",
        "IDM",
        {"unfold": 0.92, "cohesion": 0.5, "focus": 0.38, "stereoSpread": 0.6, "tilt": 1.2},
        "Invert Chop Narrow Shade Mirror Bounce Anchor Dry",
    ),
    (
        "frozen-cathedral",
        "Frozen Cathedral",
        "Texture",
        {
            "captureLen": "2 bars",
            "phaseScale": 0.08,
            "center": 0.5,
            "stereoSpread": 0.75,
            "bounce": 0.35,
            "bounceRate": 4.0,
            "tilt": -2.0,
            "crestSafe": 0.9,
        },
        "Thaw Narrow Shimmer Flare Bend Slide Anchor Dry",
    ),
    (
        "metal-unzip",
        "Metal Unzip",
        "Texture",
        {
            "phaseScale": 1.55,
            "shear": 0.55,
            "unfold": -0.7,
            "bounce": 0.45,
            "bounceRate": 14.0,
            "cohesion": 0.08,
            "tilt": 3.0,
        },
        "Fold Bend Lag Shade Unfold Spread Anchor Dry",
    ),
]


def generate(renderer: Path, work: Path) -> None:
    # The canonical Init provides all parameter defaults, macro assignments and MIDI routes.
    programs = []
    performance = []
    for slug, name, category, overrides, gestures in PRESETS:
        data: dict = {
            "format": "skewline-preset",
            "version": 1,
            "name": name,
            "category": category,
            "params": overrides,
        }
        if gestures:
            lines = [f"{word}: {GESTURES[word]}" for word in gestures.split()]
            data["macroNames"] = names_of(lines)
            data["modMatrix"] = line_routes(lines) + performance
        path = work / f"{slug}.json"
        path.write_text(json.dumps(data, ensure_ascii=False), encoding="utf-8")
        programs.append(path.name)
        if slug == "init":
            subprocess.run([renderer, "--canon", path], check=True)
            performance = own_routes(json.loads(path.read_text(encoding="utf-8")))

    subprocess.run([renderer, "--canon", *work.glob("*.json")], check=True)
    for filename in programs:
        preset = json.loads((work / filename).read_text(encoding="utf-8"))
        problems = macro_problems(preset, slots=32, free=4, dests=preset["params"])
        if problems:
            raise ValueError(f"{filename}: {problems}")
    OUT.mkdir(parents=True, exist_ok=True)
    for filename in programs:
        (OUT / filename).write_bytes((work / filename).read_bytes())
    (OUT / "programs.txt").write_text("\n".join(programs) + "\n", encoding="utf-8")
    print(f"Wrote {len(programs)} presets to {OUT}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--renderer", type=Path, default=PRODUCT / "build/dev/tools/sk-render")
    with tempfile.TemporaryDirectory() as tmp:
        generate(parser.parse_args().renderer.resolve(), Path(tmp))
