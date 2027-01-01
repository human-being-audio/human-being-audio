#!/usr/bin/env python3
"""Build a scratch C++ program against the shared headers or a product's engine, and run it.

python3 factory/quality/probe.py "$TMPDIR/try.cpp"                     the headers of modules/ and every product
python3 factory/quality/probe.py "$TMPDIR/try.cpp" --product diptych   and Diptych's core and engine linked in
python3 factory/quality/probe.py "$TMPDIR/try.cpp" --compiler ftlc     optional fast build for a DSP experiment
python3 factory/quality/probe.py modules/dsp/tests/GainTests.cpp        a file of Catch2 tests, with Catch2's main
python3 factory/quality/probe.py "$TMPDIR/try.cpp" --check             only compile it, as CI's clang does: clang 22,
                                                                       warnings, and what [[clang::nonblocking]] may call

It leaves nothing in the checkout. What follows -- goes to the program.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from collections.abc import Sequence
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CPM = Path(os.environ.get("CPM_SOURCE_CACHE", Path.home() / ".cache/CPM"))
HEADERS = ("modules/*/include", "modules/*/core/include", "modules/*/testing/include")
OTHERS = ("modules/dsp/third_party/hiir",)
PRODUCTS = ("products/*/core/include", "products/*/engine/include")
# What CI builds the studio's own code with, and the check for allocation and locks in code marked nonblocking.
WARNINGS = ("-Wall", "-Wextra", "-Wpedantic", "-Wconversion", "-Wshadow", "-Wfunction-effects", "-Werror")
PACKAGES = ("nlohmann_json/*/include", "pocketfft_source/*", "signalsmith_linear/*", "signalsmith_stretch/*")
LLVM_22 = ("/opt/homebrew/opt/llvm@22/bin/clang++", "/usr/lib/llvm-22/bin/clang++")
# clang 22 loses <cfloat> with the macOS 27 SDK.
SDK_26 = Path("/Library/Developer/CommandLineTools/SDKs/MacOSX26.sdk")


def includes(product: str | None) -> list[str]:
    found = [path for pattern in (*HEADERS, *PRODUCTS) for path in sorted(ROOT.glob(pattern))]
    if product:
        found += [ROOT / "products" / product / part for part in ("engine/src", "src")]
    others = [path for pattern in OTHERS for path in sorted(ROOT.glob(pattern))]
    others += [path for pattern in PACKAGES for path in sorted(CPM.glob(pattern)) if path.is_dir()]
    return [*(f"-I{path}" for path in found), *(f"-isystem{path}" for path in others)]


def sources(product: str) -> list[Path]:
    folder = ROOT / "products" / product
    return [
        path for part in ("core/src", "engine/src", "src/engine") for path in sorted((folder / part).glob("**/*.cpp"))
    ]


def uses_catch2(source: Path) -> bool:
    return bool(re.search(r"#include\s*<catch2/", source.read_text(encoding="utf-8")))


def catch2(source: Path, folder: Path) -> tuple[list[str], list[Path]]:
    """The includes and the source a file of Catch2 tests needs, from the version the build pins."""
    if not uses_catch2(source):
        return [], []
    pinned = re.search(
        r"NAME Catch2\s+VERSION ([\d.]+)", (ROOT / "cmake/StudioDependencies.cmake").read_text(encoding="utf-8")
    )
    version = re.compile(rf"\bVERSION {re.escape(pinned.group(1) if pinned else '')}\b(?!\.)")
    for package in sorted(CPM.glob("catch2/*")):
        listed = package / "CMakeLists.txt"
        if listed.is_file() and version.search(listed.read_text(encoding="utf-8")):
            settings = (package / "src/catch2/catch_user_config.hpp.in").read_text(encoding="utf-8")
            settings = re.sub(r"(?m)^#cmakedefine .*$", "", settings).replace("@CATCH_CONFIG_CONSOLE_WIDTH@", "80")
            (folder / "catch2").mkdir()
            written = folder / "catch2/catch_user_config.hpp"
            written.write_text(settings.replace("@CATCH_CONFIG_DEFAULT_REPORTER@", "console"), encoding="utf-8")
            return ["-DCATCH_CONFIG_NO_COUNTER", f"-isystem{folder}", f"-isystem{package / 'src'}"], [
                package / "extras/catch_amalgamated.cpp"
            ]
    sys.exit("probe.py: Catch2 is not in the CPM cache yet. Configure any product once and it will be.")


def check(source: Path, product: str | None) -> int:
    clang = next((path for path in LLVM_22 if Path(path).exists()), "clang++")
    sdk = ["-isysroot", str(SDK_26)] if SDK_26.exists() else []
    with tempfile.TemporaryDirectory() as folder:
        tests, _ = catch2(source, Path(folder))
        command = [clang, "-std=c++20", "-fsyntax-only", *sdk, *WARNINGS, *includes(product), *tests, str(source)]
        return subprocess.run(command, check=False).returncode


def run_ftlc(source: Path, product: str | None, arguments: Sequence[str]) -> int:
    ftlc = shutil.which("ftlc")
    if not ftlc:
        sys.exit("probe.py: ftlc not found on PATH. Install FTLC or omit --compiler ftlc to use Clang.")
    with tempfile.TemporaryDirectory() as folder:
        program = str(Path(folder) / "probe")
        files = [source, *(sources(product) if product else [])]
        command = [ftlc, "-j4", "-std=c++20", "-O2", *includes(product), *map(str, files), "-o", program]
        if subprocess.run(command, check=False).returncode:
            return 1
        return subprocess.run([program, *arguments], check=False).returncode


def run(source: Path, product: str | None, arguments: Sequence[str]) -> int:
    with tempfile.TemporaryDirectory() as folder:
        tests, runner = catch2(source, Path(folder))
        compiler = [*filter(None, [shutil.which("ccache")]), "clang++", "-std=c++20", "-O2", *includes(product), *tests]
        files = [source, *(sources(product) if product else []), *runner]
        objects = [Path(folder) / f"{n}-{path.stem}.o" for n, path in enumerate(files)]

        def build(pair: tuple[Path, Path]) -> int:
            return subprocess.run([*compiler, "-c", str(pair[0]), "-o", str(pair[1])], check=False).returncode

        with ThreadPoolExecutor(max_workers=4) as pool:
            if any(pool.map(build, zip(files, objects))):
                return 1
        program = Path(folder) / "probe"
        frameworks = ["-framework", "Accelerate"] if sys.platform == "darwin" else []
        if subprocess.run(["clang++", *map(str, objects), *frameworks, "-o", str(program)], check=False).returncode:
            return 1
        return subprocess.run([str(program), *arguments], check=False).returncode


def main(argv: Sequence[str]) -> int:
    own, _, rest = "\0".join(argv).partition("\0--\0")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", type=Path)
    parser.add_argument(
        "--product", choices=sorted(path.parent.parent.name for path in ROOT.glob("products/*/core/src"))
    )
    parser.add_argument(
        "--compiler",
        choices=("clang", "ftlc"),
        default="clang",
        help="Clang by default. FTLC is for standalone experiments only and does not enforce nonblocking checks.",
    )
    parser.add_argument("--check", action="store_true", help="only compile it, as strictly as CI with Clang")
    options = parser.parse_args(own.split("\0") if own else [])
    if options.compiler == "ftlc" and (options.check or uses_catch2(options.source)):
        parser.error("--check and Catch2 tests require Clang. Omit --compiler ftlc.")
    if options.check:
        return check(options.source, options.product)
    execute = run_ftlc if options.compiler == "ftlc" else run
    return execute(options.source, options.product, rest.split("\0") if rest else [])


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
