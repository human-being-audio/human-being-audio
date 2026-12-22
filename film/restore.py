"""Bring media saved before a product was renamed back under the product's present slug.

restore.py <saved folder> <destination> copies a saved folder and gives its files and folders their present names.
"""

import argparse
import json
import shutil
from pathlib import Path

NAMES = Path(__file__).resolve().parents[1] / "factory/release/former-names.json"


def renamed():
    return json.loads(NAMES.read_text())


def take(work, file):
    """A recording in the media cache, whose folders keep the slug a product had when it was recorded."""
    path = work / file
    if path.exists():
        return path
    slug, _, rest = str(file).partition("/")
    saved = [work / old["slug"] / rest for old in renamed().get(slug, [])]
    return next((old for old in saved if old.exists()), path)


def restore(source, destination):
    present = {old["slug"]: slug for slug, names in renamed().items() for old in names}
    for path in source.rglob("*"):
        if path.is_file():
            parts = [part.partition(".") for part in path.relative_to(source).parts]
            target = destination.joinpath(*(present.get(name, name) + dot + end for name, dot, end in parts))
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    if not args.source.is_dir():
        parser.error(f"{args.source} is not a folder")
    restore(args.source, args.destination)
