"""Run the deterministic, zero-media film unit tests from the film/ project root.

Tests that depend on locally rendered WAVs, Ableton caches, or built C++ binaries remain local-only
in LOCAL_MEDIA_TESTS so every test_*.py under film/ is explicitly classified.
"""

from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

FILM_ROOT = Path(__file__).resolve().parents[1]

CI_TESTS: tuple[str, ...] = (
    "tests/test_delivery.py",
    "tests/test_edit.py",
    "tests/test_restore.py",
    "tests/test_review.py",
    "tests/test_walkthroughs.py",
    "blender/test_shots.py",
    "footage/test_footage.py",
    "kindred/test_scenes.py",
    "prism-vein/test_prism.py",
    "learn/audio/test_parts.py",
    "learn/audio/test_practice.py",
    "learn/blender/test_measure.py",
    "learn/test_lessons.py",
    "learn/track/blender/test_kinetics.py",
    "learn/track/live/test_renew.py",
    "learn/track/test_direct.py",
    "series/screening/test_screening.py",
    "series/takes/test_takes.py",
    "series/test_motion.py",
    "series/test_reel.py",
    "series/test_sessions.py",
    "series/test_web_encode.py",
)

# Require local rendered audio/sessions, Ableton caches, or compiled print-instrument binaries.
LOCAL_MEDIA_TESTS: tuple[str, ...] = (
    "learn/audio/test_loops.py",
    "learn/track/live/test_live.py",
    "learn/track/score/test_score.py",
    "livecut/test_mix.py",
    "hx/test_mix.py",
    "music/test_score.py",
    "series/effects/test_dub.py",
    "series/effects/test_score_fx.py",
    "series/instruments/test_scores.py",
)


def _discovered_tests() -> set[str]:
    return {
        path.relative_to(FILM_ROOT).as_posix()
        for path in FILM_ROOT.rglob("test_*.py")
        if ".venv" not in path.parts and "node_modules" not in path.parts
    }


def main() -> int:
    classified = set(CI_TESTS) | set(LOCAL_MEDIA_TESTS)
    overlap = set(CI_TESTS) & set(LOCAL_MEDIA_TESTS)
    if overlap:
        print(f"Tests listed in both CI_TESTS and LOCAL_MEDIA_TESTS: {sorted(overlap)}", file=sys.stderr)
        return 1
    discovered = _discovered_tests()
    unclassified = sorted(discovered - classified)
    stale = sorted(classified - discovered)
    if unclassified or stale:
        if unclassified:
            print(
                f"Unclassified film test files (add to CI_TESTS or LOCAL_MEDIA_TESTS): {unclassified}", file=sys.stderr
            )
        if stale:
            print(f"Missing film test files listed in run_ci.py: {stale}", file=sys.stderr)
        return 1

    for rel in CI_TESTS:
        path = FILM_ROOT / rel
        env = os.environ.copy()
        # Keep the test directory first so sibling imports resolve, without shadowing footage/footage.py.
        search = [str(path.parent)]
        if path.parent.name != "footage":
            search.append(str(FILM_ROOT))
        env["PYTHONPATH"] = os.pathsep.join(search)
        result = subprocess.run(
            [sys.executable, "-m", "unittest", path.stem],
            cwd=FILM_ROOT,
            env=env,
            check=False,
            capture_output=True,
            text=True,
        )
        lines = [line for line in result.stderr.splitlines() if line.strip()]
        summary = " | ".join(lines[-2:]) if lines else "no output"
        print(f"{rel:38s} {summary}")
        if result.returncode != 0:
            if result.stdout:
                print(result.stdout, file=sys.stderr)
            if result.stderr:
                print(result.stderr, file=sys.stderr)
            return result.returncode
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
