#!/usr/bin/env python3
"""Retake a product's gallery, catalogue card and press picture from its editor, off screen.

    cd products/<slug> && cmake --preset dev -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
    cmake --build --preset dev --target editor-harness
    python3 film/gallery.py <slug>

Each shot is one factory preset on one page, played by the editor harness. Labels and alt text are web/lib/media.ts's.
The first shot is also the card and, where the product has one, the press picture. Afterbar's editor has no harness:
its pictures are the "website's gallery" case in its tests/Shots.cpp, so build its afterbar-tests target instead.
Needs ffmpeg and cwebp.
"""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import NamedTuple

REPO = Path(__file__).resolve().parents[1]


class Shot(NamedTuple):
    preset: str
    page: str
    # Harness lines played once the page shows (modules/visage-ui/include/hba/kit/script.h).
    then: tuple[str, ...] = ("tick 51",)
    # Lines after the picture: a press it holds has to be let go.
    after: tuple[str, ...] = ()


SHOTS: dict[str, tuple[Shot, ...]] = {
    "cutline": (
        Shot("darkstep", "0", ("param density 100", "tick 70")),
        # The fill sounds on the last two beats of bar 2.
        Shot("ragga", "1", ("param fillEvery 1", "tick 157")),
        Shot("afro", "2 6", ("tick 70",)),
        Shot("cold-storage", "3 1"),
        Shot("torque-wrench", "4", ("tick 15", "down 590 600", "tick 60"), ("up 590 600",)),
        Shot("slicer-liquid-strum", "5", ("tick 80",)),
        Shot("clockwork", "6", ("tick 70",)),
        Shot("tin-roof", "7 2"),
    ),
    "diptych": (
        Shot("night-bus-dub", "0"),
        # Browse filters opens the bank over the response.
        Shot("hot-ladder", "0", ("tick 40", "down 138 692", "up 138 692", "tick 20")),
        Shot("glass-elevator", "1"),
        Shot("twin-choir", "2"),
        Shot("halo-sides", "2"),
        Shot("quack-pedal", "3"),
        Shot("hot-ladder", "5 0"),
        Shot("halo-sides", "5 4"),
    ),
    "hatflux": (
        Shot("100-mpe-palm-catch", "0"),
        # The test note's last hit is an open crash. HIT strikes the hat at the preset's own clutch.
        Shot("02-tight-club-ticker", "1", ("tick 45", "down 456 86", "up 456 86", "tick 6")),
        Shot("03-dry-studio-b20", "2"),
        Shot("101-mpe-skipping-wire", "3"),
        Shot("08-acid-bandpass-needle", "4"),
        Shot("07-brushed-vinyl-velvet", "5"),
        Shot("100-mpe-palm-catch", "6"),
        Shot("02-tight-club-ticker", "0"),
    ),
    "hba-2x9": (
        Shot("43-saw-stack-cathedral", "0"),
        Shot("49-glass-bell-wavetable", "1"),
        Shot("16-comb-neuro-metallic", "2"),
        Shot("05-split-stereo-wall", "3"),
        Shot("21-acid-ladder-squelch", "4"),
        Shot("46-velvet-analog-pad", "5"),
        Shot("47-formant-choir-drift", "6"),
        Shot("72-tape-doppler-dub-pad", "6 4"),
    ),
    "hba-g96": (
        Shot("01-glacial-choir", "0"),
        Shot("08-neuro-voronoi-reese", "1"),
        Shot("48-techstep-comb-bass", "2"),
        Shot("22-garage-tine-organ", "3"),
        Shot("03-solstice-harp", "4"),
        Shot("98-mirror-lake", "5"),
        Shot("84-pocket-gamelan", "5 4"),
        Shot("66-circuit-breaker", "0"),
    ),
    "hitglide": (
        Shot("jungle-break-fusion", "0"),
        Shot("neuro-arc-whip", "1"),
        Shot("fm-bell-continuum", "2"),
        Shot("polyrhythm-comb-arc", "3"),
        Shot("velvet-horizon-arc", "4"),
        Shot("bottle-choir", "5"),
        Shot("liquid-shimmer-rise", "6"),
        Shot("crowd-signal", "7"),
    ),
    "kick-stencil": (
        Shot("01-neuro-core-52", "1"),
        Shot("37-canal-street-sub", "0"),
        Shot("71-calfskin-club", "2"),
        Shot("06-asym-bitten", "3 1"),
        Shot("68-basement-shuffle", "5"),
        Shot("88-needle-drop", "2 1"),
        Shot("38-kingston-spring", "6 2"),
        Shot("54-concrete-cathedral", "6 7"),
    ),
    "kymogram": (
        Shot("26-crystal-field", "0"),
        Shot("03-steel-snarl", "4"),
        Shot("10-twelve-bit-rollers", "3", ("tick 14",)),
        Shot("60-glass-spindles", "2"),
        Shot("68-copper-keys", "2", ("tick 24",)),
        Shot("80-chapel-organ", "2"),
        Shot("49-frozen-choir", "8 0"),
        Shot("03-steel-snarl", "8 6"),
    ),
    "livecut-redux": (
        # Seven bars of the break in: the strip of recent bars is full.
        Shot("glitch-warpcut-drill", "0", ("tick 545",)),
        Shot("breaks-kick-snare-trade", "0", ("tick 700",)),
        Shot("groove-borrow-the-hats", "0", ("tick 540",)),
        Shot("pad-rush-drop", "0", ("tick 465",)),
        Shot("breaks-folding-snare", "0", ("tick 575",)),
        Shot("pad-suction-pump", "2", ("tick 520",)),
        Shot("resonance-chordal", "4", ("tick 540",)),
        Shot("glitch-ring-shift-metal", "3 1", ("tick 520",)),
    ),
    "lumenverb": (
        Shot("half-bar-inhale", "0"),
        Shot("breathing-vault", "1"),
        # Decay EQ, the other view of the network's delay lines.
        Shot("breathing-vault", "1", ("tick 40", "down 772 479", "up 772 479", "tick 20")),
        Shot("nonlinear-cathedral", "2"),
        Shot("velvet-hammer", "0"),
        Shot("northern-lights", "1", ("tick 45", "down 1091 330", "up 1091 330", "tick 30")),  # Freeze
        Shot("club-plate", "3"),
        Shot("ice-in-reverse", "5 4"),
    ),
    "nitride": (
        Shot("56-crystalline-horizon", "0"),
        Shot("22-tzfm-chimes", "1"),
        Shot("34-diode-acid", "2"),
        Shot("50-comb-cathedral", "3"),
        Shot("10-cathedral-choir", "4"),
        Shot("72-bamboo-relay", "5"),
        Shot("49-spectral-prism", "6"),
        Shot("37-wavewrap-growl", "6 4"),
    ),
    "orbit-tension": (
        Shot("72-string-machine", "0"),
        Shot("80-crystal-rain", "1"),
        Shot("78-mirror-canon", "2"),
        Shot("94-saturn-rings", "3"),
        Shot("14-cross-matrix-melt", "4"),
        Shot("87-laser-staircase", "5"),
        Shot("71-four-corners", "6"),
        Shot("88-underwater-cut", "7"),
    ),
    "peak-mantle": (
        # The Waveform Horizon draws the last two seconds. A click on the Clip page's Bark 24 shows the bands.
        Shot("master-streaming-glue", "2", ("tick 60", "down 821 479", "up 821 479", "tick 135")),
        Shot("bass-dispersive-weight", "0", ("tick 190",)),
        Shot("drums-neuro-snap", "1", ("tick 200",)),
        Shot("drums-breakbeat-ott", "1", ("tick 180", "down 798 479", "up 798 479", "tick 12")),  # Mid
        Shot("creative-bark-destroyer", "2", ("tick 195",)),
        Shot("vocal-air-ott", "3", ("tick 185",)),
        Shot("master-club-loudness", "4", ("tick 210",)),
        Shot("creative-laser-chirp", "5 0", ("tick 190",)),
    ),
    "pole-field": (
        Shot("ocean-phase-halo", "0"),
        Shot("parallel-choir", "1"),
        Shot("west-fold-serpent", "2"),
        Shot("subterranean-drift", "3"),
        Shot("env-acid-snap", "4"),
        Shot("imprint-glass-harp", "5"),
        Shot("free-drift-choir", "7 0"),
        Shot("side-phase-halo", "7 4"),
    ),
    "prism-vein": (
        # The spectrogram draws the last four seconds.
        Shot("01-iridescent-nines", "0", ("tick 300",)),
        Shot("54-jungle-carillon", "1", ("tick 300",)),
        Shot("23-endless-cloud", "0", ("tick 330",)),
        Shot("12-talking-reese", "0", ("tick 290",)),
        Shot("78-emergency-broadcast", "0", ("tick 310",)),
        Shot("94-arctic-sirens", "2", ("tick 320",)),
        Shot("17-yoi-wobble", "3", ("tick 300",)),
        Shot("59-bell-tower-dub", "8 4", ("tick 300",)),
    ),
    "resolvent": (
        # The Field draws the last three seconds.
        Shot("tune-chord-snap", "0", ("tick 180",)),
        Shot("echo-chord-echo", "3", ("tick 180",)),
        Shot("stack-strummed-glass", "2", ("tick 180",)),
        Shot("choir-paper-saints", "1", ("tick 180",)),
        Shot("harmonics-overtone-drone", "1", ("tick 180",)),
        Shot("echo-octave-ladder", "3", ("tick 180",)),
        Shot("broken-tin-foil-break", "0", ("tick 180",)),
        Shot("mirage-neon-rain", "5 4", ("tick 180",)),
    ),
    "sendust": (
        Shot("spring-dub-chamber", "2"),
        Shot("re201-four-head-wash", "1"),
        Shot("ferric-bus-glue", "0"),
        Shot("reverse-spring-swell", "3"),
        Shot("octave-cascade", "2"),
        Shot("spring-dub-chamber", "3", ("tick 45", "down 1167 316", "up 1167 316", "tick 8")),  # Brake
        Shot("berlin-chord-echo", "5"),
        Shot("cathedral-of-ice", "6 0"),
    ),
    "strike-body": (
        Shot("01 Neuro Crack 185Hz", "1"),
        Shot("12 Layered Neuro Clap", "4"),
        Shot("17 Glass Bell Perc", "2"),
        Shot("30 Soft Wire Snare", "3"),
        Shot("02 Steel Snap", "5"),
        Shot("27 Digital Wrap Cyber Rim", "6"),
        Shot("21 Timpani Sub Roll", "0"),
        Shot("104 Laser Triplet", "8 7"),
    ),
    "torus-glide": (
        Shot("21 Sidewinder Neuro Notch 4Bar", "0"),
        Shot("61 Turbine Alley", "1"),
        Shot("14 Quartal Drift Pad", "2"),
        Shot("20 Mobius Risset Stutter", "3"),
        Shot("26 Mobius Space Cathedral", "4"),
        Shot("11 Just Intonation Glass", "5"),
        Shot("91 Optical Staircase", "6"),
        Shot("75 Pale Blue Steel", "7"),
    ),
    "varactor": (
        Shot("01-acid-303-squelch", "0"),
        Shot("50-golden-ratio-bell", "1"),
        Shot("48-cds-wood-marimba", "2"),
        Shot("02-berlin-warehouse-16", "3"),
        Shot("15-velvet-dub-chord-seq", "4"),
        Shot("88-micro-ratchet-matrix", "5"),
        Shot("95-crystal-ladder-epiano", "6"),
        Shot("98-obsidian-chamber-keys", "6 4"),
    ),
    "vitrelith": (
        Shot("28-koto-dispersion-harp", "0"),
        Shot("21-quartz-marimba-keys", "1"),
        Shot("41-breath-formant-choir", "2"),
        Shot("81-cello-in-the-wall", "3"),
        Shot("42-bowed-crystal-cathedral", "4"),
        Shot("06-polyrhythm-free-eg", "5"),
        Shot("94-metro-ratchet", "6"),
        Shot("86-red-neon-viols", "6 4"),
    ),
}


def run(*command: str | Path) -> None:
    subprocess.run([str(part) for part in command], check=True)


def take(harness: Path, slug: str, shot: Shot, png: Path) -> None:
    script = png.with_suffix(".txt")
    script.write_text("\n".join(("note on", f"focus {shot.page}", *shot.then, f"shot {png}", *shot.after)) + "\n")
    preset = REPO / "products" / slug / "presets" / f"{shot.preset}.json"
    run(harness, "--script", script, preset, "--display-scale", "2")


def encode(png: Path, webp: Path, quality: int) -> None:
    run("cwebp", "-quiet", "-m", "5", "-q", str(quality), "-sharp_yuv", png, "-o", webp)


def take_all(slug: str, folder: Path, pool: ThreadPoolExecutor) -> list[Path]:
    build = REPO / "products" / slug / "build" / "dev"
    if slug == "afterbar":
        case = "Screenshots: the website's gallery"
        tests = str(build / "tests" / "afterbar-tests")
        subprocess.run([tests, case], check=True, env={**os.environ, "AB_SHOTS": str(folder)})
        return sorted((folder / "website").glob("*.png"))
    harness = next((h for folder in (build / "ui", build) for h in folder.glob("*-ui-snapshot")), None)
    if harness is None:
        raise SystemExit(f"Build {slug}'s editor-harness first; the top of this file has the commands.")
    pngs = [folder / f"{number}.png" for number in range(1, len(SHOTS[slug]) + 1)]
    list(pool.map(lambda shot, png: take(harness, slug, shot, png), SHOTS[slug], pngs))
    return pngs


def main() -> int:
    slugs = ("afterbar", *SHOTS)
    if len(sys.argv) != 2 or sys.argv[1] not in slugs:
        raise SystemExit(f"usage: gallery.py {{{','.join(slugs)}}}")
    slug = sys.argv[1]
    media = REPO / "web" / "public" / "media" / slug
    with tempfile.TemporaryDirectory() as temporary, ThreadPoolExecutor(4) as pool:
        folder = Path(temporary)
        pngs = take_all(slug, folder, pool)
        webps = [media / "gallery" / f"{number}.webp" for number in range(1, len(pngs) + 1)]
        list(pool.map(lambda png, webp: encode(png, webp, 91), pngs, webps))
        # Afterbar's first screen is its empty start; its card is the editor at work.
        front = pngs[2] if slug == "afterbar" else pngs[0]
        card = folder / "card.png"
        fit = "scale=1728:1080:force_original_aspect_ratio=decrease:flags=lanczos,pad=1920:1080:-1:-1:0x090a0c"
        run("ffmpeg", "-v", "error", "-y", "-i", front, "-vf", fit, card)
        encode(card, media / f"{slug}-card.webp", 93)
        press = REPO / "products" / slug / "press" / "screenshots" / f"{slug}-interface.png"
        if press.exists():
            fit = "scale=1920:1200:flags=lanczos"
            run("ffmpeg", "-v", "error", "-y", "-i", front, "-vf", fit, "-compression_level", "9", press)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
