"""What each product's latest release shipped by name: its parameters' choice labels and its factory presets (name
and category, which a favourite's key joins). A later build loads every one, by its old name through the product's
renamed.h. Refresh after tagging a release:

    python3 factory/release/released_names.py [slug ...]
"""
from __future__ import annotations

import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FIXTURES = Path(__file__).with_name("fixtures") / "released-names"


def _git(*args: str) -> str:
    return subprocess.run(["git", *args], cwd=ROOT, check=True, capture_output=True, text=True).stdout


def latest_tag(slug: str) -> str | None:
    """The product's newest release tag, <slug>/vX.Y.Z, or None if it has not been released (or tags were not
    fetched)."""
    pattern = re.compile(rf"{re.escape(slug)}/v(\d+)\.(\d+)\.(\d+)")
    tags = [(tuple(int(part) for part in m.groups()), tag)
            for tag in _git("tag", "--list", f"{slug}/v*").split() if (m := pattern.fullmatch(tag))]
    return max(tags)[1] if tags else None


def shipped(slug: str, tag: str) -> dict:
    parameters = json.loads(_git("show", f"{tag}:products/{slug}/docs/parameters.json"))["parameters"]
    presets = []
    for path in _git("ls-tree", "-r", "--name-only", tag, "--", f"products/{slug}/presets/").splitlines():
        if path.endswith(".json"):
            preset = json.loads(_git("show", f"{tag}:{path}"))
            presets.append({"name": preset["name"], "category": preset.get("category", "")})
    return {
        "tag": tag,
        "choices": {p["id"]: p["choices"] for p in parameters if p.get("choices")},
        "presets": sorted(presets, key=lambda p: (p["category"], p["name"])),
    }


def write(slug: str) -> Path | None:
    tag = latest_tag(slug)
    if tag is None:
        return None
    FIXTURES.mkdir(parents=True, exist_ok=True)
    path = FIXTURES / f"{slug}.json"
    path.write_text(json.dumps(shipped(slug, tag), indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return path


def main(argv: list[str]) -> int:
    slugs = argv or sorted(p.name for p in (ROOT / "products").iterdir() if (p / "docs/parameters.json").is_file())
    for slug in slugs:
        path = write(slug)
        print(f"{slug}: {path.relative_to(ROOT) if path else 'no release tag'}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
