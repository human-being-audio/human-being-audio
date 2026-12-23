#!/usr/bin/env python3
"""Compile the iOS-only code of the shared modules and one product's editor, without an iOS app.

    python3 .claude/skills/hba-touch-editor/scripts/ios_syntax.py <product folder> [--build <build folder>] [--all]

Nothing on main builds for iOS, so an error under `#if JUCE_IOS` or `TARGET_OS_IOS` passes every other check. This
takes the product's dev build (configured, on a Mac with Xcode), points its own compile commands at the iPhone SDK and
at a scratch copy of its Visage with the studio's iOS patch, and checks the syntax of each source that includes such
code: the plug-in's editor, Visage's hosts in the kit, and the files only an iOS build has. --all checks every kit, plug-in host and product UI source.
It links and runs nothing: a pass says the code compiles, not that it works under a finger.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
IOS_PATCH = ROOT / "cmake/patches/ios/visage-1.0.0-ios.patch"
SHARED = ("modules/visage-ui/src/", "modules/plugin-host/")
# The sources that reach the iOS branches: the plug-in's editor (hba/host/plugin_editor.h) and the kit's hosts.
FEW = re.compile(
    r"^products/[^/]+/(plugin/)?src/PluginEditor\.(cpp|mm)$|ui/src/editor\.cpp$"
    r"|modules/visage-ui/src/(kit/(shell|editor|field|top_bar)|touch_router|menu)\.cpp$|modules/plugin-host/.*\.(cpp|mm)$"
)
# A Mac build lists no iOS-only file, so each is checked with the command of the Mac file it stands in for.
IOS_FOR_MAC = {"modules/plugin-host/src/MacSurface.mm": "modules/plugin-host/src/IosSurface.mm"}
VISAGE_IOS_FOR_MAC = {
    "visage_windowing/macos/windowing_macos.mm": "visage_windowing/ios/windowing_ios.mm",
    "visage_graphics/gpu/gpu_metal.mm": "visage_graphics/gpu/gpu_metal.mm",
}
DROPPED = ("-c", "-MD", "-MMD", "-mmacosx-version-min")
DROPPED_WITH_VALUE = {"-o", "-arch", "-isysroot", "-MF", "-MT", "-MQ"}


def ios_command(command: str, moved: dict[str, str], sdk: str) -> list[str]:
    """The compile command as a syntax check for a real iPad, each folder in `moved` taken from its new place."""
    words = shlex.split(command)
    if Path(words[0]).name == "ccache":
        words = words[1:]
    kept, skip = [], False
    for word in words[1:]:
        if skip:
            skip = False
        elif word in DROPPED_WITH_VALUE:
            skip = True
        elif not word.startswith(DROPPED) and "/MacOSX.platform/" not in word:
            for old, new in moved.items():
                word = word.replace(old, new)
            kept.append(word)
    return [
        "xcrun",
        "clang++",
        "-target",
        "arm64-apple-ios17.0",
        "-isysroot",
        sdk,
        "-fsyntax-only",
        "-DHBA_EDITOR_DOCK=1",
        "-DVISAGE_IOS=1",
        *kept,
    ]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("product", type=lambda given: Path(given).name, help="its folder, such as nitride")
    parser.add_argument("--build", type=Path, help="its build folder (products/<product>/build/dev)")
    parser.add_argument("--all", action="store_true", help="every kit, plug-in host and product UI source")
    args = parser.parse_args()

    build = args.build or ROOT / "products" / args.product / "build/dev"
    database = build / "compile_commands.json"
    if not database.is_file():
        print(f"No {database}: configure the product's dev preset first (`cmake --preset dev`).", file=sys.stderr)
        return 2
    sdk = subprocess.run(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"], capture_output=True, text=True, check=True)

    # Livecut Redux keeps its plug-in in src/, every other product in plugin/src/.
    plugin = (f"products/{args.product}/plugin/src/", f"products/{args.product}/src/")
    own = (*plugin, f"products/{args.product}/ui/src/")
    chosen: dict[str, dict[str, str]] = {}
    stand_ins = {**IOS_FOR_MAC, **VISAGE_IOS_FOR_MAC}
    for entry in json.loads(database.read_text()):
        path = os.path.relpath(os.path.realpath(entry["file"]), os.path.realpath(ROOT))
        mac = next((name for name in stand_ins if path.endswith(name)), None)
        if mac is not None:
            ios = stand_ins[mac]
            chosen.setdefault(ios, {**entry, "command": entry["command"].replace(mac, ios)})
            continue
        if not path.startswith((*SHARED, *own)) or "/tests/" in path or "/testing/" in path:
            continue
        if args.all or FEW.search(path):
            chosen.setdefault(path, entry)
    if missing := sorted(ios for ios in stand_ins.values() if ios not in chosen):
        print(f"{database} has no Mac file to check {', '.join(missing)} by.", file=sys.stderr)
        return 2
    if not any(path.startswith(plugin) for path in chosen):
        print(
            f"{database} builds no plug-in editor for {args.product}: configure it whole, from this checkout.",
            file=sys.stderr,
        )
        return 2
    visage = next(
        (m.group(1) for e in chosen.values() if (m := re.search(r"(/\S*/visage/1\.0\.0-[0-9a-f]+)", e["command"]))),
        None,
    )
    if visage is None:
        print("No Visage in the compile commands: is this a kit product?", file=sys.stderr)
        return 2

    with tempfile.TemporaryDirectory(prefix="hba-ios-visage-") as scratch:
        patched = str(Path(scratch) / "visage")
        shutil.copytree(visage, patched, symlinks=True)
        subprocess.run(["patch", "-p1", "-s", "-i", str(IOS_PATCH)], cwd=patched, check=True, stdin=subprocess.DEVNULL)
        # Visage's <visage/ui.h> and its like are generated in the build, each naming the unpatched copy by its path.
        generated = str(build.resolve() / "_deps/visage-build/include")
        moved = {generated: str(Path(scratch) / "include"), visage: patched}
        shutil.copytree(generated, moved[generated])
        for header in Path(moved[generated]).rglob("*.h"):
            header.write_text(header.read_text().replace(visage, patched))

        def check(item: tuple[str, dict[str, str]]) -> tuple[str, subprocess.CompletedProcess[str]]:
            path, entry = item
            command = ios_command(entry["command"], moved, sdk.stdout.strip())
            return path, subprocess.run(command, cwd=entry["directory"], capture_output=True, text=True, check=False)

        with ThreadPoolExecutor(max(1, (os.cpu_count() or 4) // 2)) as pool:
            results = list(pool.map(check, sorted(chosen.items())))
    failed = [(path, result) for path, result in results if result.returncode != 0]
    for path, result in failed:
        print(f"FAIL {path}\n{result.stderr}", file=sys.stderr)
    print(f"{len(results) - len(failed)} of {len(results)} sources compile for iPadOS")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
