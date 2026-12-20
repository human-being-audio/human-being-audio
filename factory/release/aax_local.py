"""Manage unsigned Mac development copies. Never replace a bundle without the exact previous build."""

from __future__ import annotations

import argparse
import hashlib
import shutil
import sys
import tempfile
from pathlib import Path

import aax


def files(bundle: Path) -> dict[Path, str]:
    if bundle.is_symlink() or not bundle.is_dir():
        raise ValueError(f"Expected a bundle directory at {bundle}")
    result = {}
    for path in bundle.rglob("*"):
        if path.is_symlink() or not (path.is_file() or path.is_dir()):
            raise ValueError(f"Unexpected entry in bundle: {path}")
        result[path.relative_to(bundle)] = hashlib.sha256(path.read_bytes()).hexdigest() if path.is_file() else ""
    return result


def deploy(target: Path, source: Path | None, previous: Path | None) -> None:
    if previous is None:
        if target.exists() or target.is_symlink():
            raise FileExistsError(target)
    elif previous.name != target.name or previous.samefile(target) or files(previous) != files(target):
        raise ValueError(f"Keep {target}: supply a separate, identical copy of the previous build")
    if source is None:
        if previous is None:
            raise ValueError("Removal requires the previous build")
        shutil.rmtree(target)
        return

    # Keep a failed restore outside the temporary directory so cleanup cannot destroy the original.
    backup = target.with_suffix(".aaxplugin.previous")
    if backup.exists() or backup.is_symlink():
        raise FileExistsError(backup)
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as work:
        staged = shutil.copytree(source, Path(work) / target.name, symlinks=True)
        if files(staged) != files(source):
            raise ValueError("Incomplete AAX copy")
        if previous is not None:
            target.rename(backup)
        try:
            staged.rename(target)
        except OSError:
            if previous is not None:
                backup.rename(target)
            raise
        if previous is not None:
            shutil.rmtree(backup)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["install", "upgrade", "remove"])
    parser.add_argument("product", choices=aax.PRODUCTS)
    parser.add_argument("--previous", type=Path, help="archived .aaxplugin from the previous installation")
    args = parser.parse_args()
    if sys.platform != "darwin" or (args.action == "install") != (args.previous is None):
        parser.error("use on macOS, with --previous only for upgrade and removal")
    bundle = aax.build_bundle(args.product)
    if args.action != "remove":
        aax.check(bundle, args.product, False)
    deploy(Path(aax.MAC_LOCATION) / bundle.name, None if args.action == "remove" else bundle, args.previous)
