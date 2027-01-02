"""Use the studio catalogue and the actual CMake compilation databases for native tools."""

from __future__ import annotations

import argparse
import datetime
import functools
import itertools
import json
import os
import posixpath
import re
import shlex
import subprocess
import sys
import tempfile
import urllib.parse
from collections.abc import Callable, Collection, Iterable, Iterator, Mapping, Sequence
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import Literal, NamedTuple, TypedDict

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import catalog

Event = Literal["pull_request", "merge_group", "main"]
Lane = Literal["ubuntu", "realtime", "windows", "macos"]
ProductListKey = Literal["products", "realtime", "windows", "macos"]


class PlanBase(TypedDict):
    products: list[str]
    realtime: list[str]
    macos: list[str]
    windows: list[str]
    windows_editor_only: bool
    windows_skip_tests: bool
    cache_only: bool
    livecut_windows_only: bool
    livecut_build_only: bool
    research_gain: bool
    jobs: list[str]


class Plan(PlanBase):
    ubuntu_batches: list[str]
    realtime_batches: list[str]
    windows_batches: list[str]
    macos_batches: list[str]
    lint_shared: str


class JobResult(NamedTuple):
    name: str
    conclusion: str | None
    passed_steps: frozenset[str]


class PassedRun(NamedTuple):
    url: str
    jobs: list[JobResult]


class AllowanceRow(TypedDict):
    product: str
    test: str
    seconds: int
    reason: str


ROOT = Path(__file__).resolve().parents[2]
NATIVE_WORKFLOW = (
    ".github/actions/queue-guard/",
    ".github/workflows/native.yml",
    ".github/actions/ubuntu-product/",
    ".github/actions/realtime-product/",
    ".github/actions/windows-product/",
)
SHARED = ("studio.json", *NATIVE_WORKFLOW)
# The mark every product's About page draws, compiled into its hba_studio_ui (cmake/StudioProduct.cmake).
STUDIO_MARK = "design/studio/mark.png"
TEST_ALLOWANCE = "cmake/test-budget/allowance.json"
# Tool settings that one job alone reads: clang-format's by the format job, and clang-tidy's by the Ubuntu job's
# studio-lint, which then checks every translation unit of every product.
FORMAT_SETTINGS = {".clang-format", ".clang-format-ignore"}
TIDY_SETTINGS = {".clang-tidy"}
NO_BUILD_INPUTS = {
    ".clangd",
    "factory/quality/ci_health.py",
    "factory/quality/probe.py",
    "factory/quality/ready.py",
    "factory/quality/repo_rules.py",
}
# What agents read and the evals they are tested with. The repo's rules check them, and no build reads them.
AGENT_FILES = re.compile(r"^(modules|cmake|products/[^/]+)/(AGENTS|CLAUDE)\.md$|^factory/agent-evals/")
# Python configuration and lockfiles that trigger the Python checks job without rebuilding C++ products.
PYTHON_CONFIG_INPUTS = {
    "pyproject.toml",
    "film/pyproject.toml",
    "film/uv.lock",
    "film/music/requirements.txt",
}
JOB_ORDER = (
    "ubuntu",
    "format",
    "python",
    "realtime",
    "modules",
    "windows-modules",
    "windows",
    "macos",
    "livecut",
    "stage-app",
    "website",
    "factory",
)
# The Stage Screen, an Electron app inside a product's folder. No C++ build reads it and the plug-ins' tests never open
# it, so a change there runs its own job and builds no plug-in.
STAGE_APP = "products/stage/app/"
VENDOR = {"third_party", "libs", "build", "_deps", ".cpm-cache"}
TRANSLATIONS = {".c", ".cc", ".cpp", ".cxx", ".m", ".mm"}
HEADERS = {".h", ".hh", ".hpp", ".hxx", ".inl"}
CPP_SOURCES = TRANSLATIONS | HEADERS | {".inc"}
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"]([^">]+)[">]', re.M)
CMAKE_SOURCE_RE = re.compile(r"([A-Za-z0-9_./-]+\.(?:cpp|cxx|cc|mm|c|m))(?![\w.-])")
# Public and testing include directories declared under modules/ (checked against modules/**/CMakeLists.txt in tests).
MODULE_INCLUDE_ROOTS = (
    "modules/dsp/include",
    "modules/dsp/third_party/hiir",
    "modules/core/include",
    "modules/core/testing/include",
    "modules/visage-ui/include",
    "modules/plugin-host/core/include",
    "modules/plugin-host/include",
    "modules/plugin-host/testing/include",
)
# Module source files that CMake compiles on one platform alone (checked against modules/*/CMakeLists.txt in tests).
MACOS_ONLY_MODULE_SOURCES = frozenset({"modules/plugin-host/src/MacSurface.mm"})
LINUX_ONLY_MODULE_SOURCES = frozenset({"modules/visage-ui/src/x11_file_drag.cpp"})
# Files under modules/ that only the standalone modules suite reads, never a product build.
MODULES_ONLY_FILES = frozenset({"modules/CMakeLists.txt"})
# Module trees and product-local trees never compiled or read under HBA_RTSAN (which forces <NS>_BUILD_PLUGIN=OFF).
NON_REALTIME_MODULES = ("modules/visage-ui/", "modules/plugin-host/")
NON_REALTIME_PRODUCT_DIRS = ("ui/", "plugin/", "tests/ui/", "tests/plugin/", "brand/", "docs/")
# Trees whose changed C++ lines the format job checks.
FORMATTED = ("products/", "modules/", "research/", "factory/showcase/")
# Shared test sources. Each consumer compiles them by path ("../../modules/<module>/tests/<file>" or the directory that
# holds them), so a change rebuilds only the products whose CMake names it, plus the modules job if modules/CMakeLists.txt
# lists it. Other files there (helper headers) count for any CMake reference into their module's tests/ tree.
SHARED_TESTS = re.compile(r"modules/[^/]+/tests/")
# Linux-only CI inputs: the Ubuntu job's packages, headless window manager and Linux plug-in checks.
LINUX_TOOLCHAIN = {
    "cmake/ubuntu-26.04-packages.txt",
    "cmake/with-window-manager.sh",
    "factory/release/standalone-linux.py",
    "factory/release/linux_runtime.py",
    "factory/release/linux-distros.sh",
}
# How every Linux job installs its packages, and the action through which the Ubuntu, RealtimeSanitizer and modules
# jobs install them from main's cache.
LINUX_APT = ("cmake/apt-install.sh", ".github/actions/apt-packages/")
# macOS-only CI inputs: the cached ccache copy and the Visage patch StudioDependencies.cmake applies only on Apple.
MACOS_TOOLCHAIN = ("cmake/macos-build-tools.sh", "cmake/patches/macos/")
# StudioDependencies.cmake applies these on iOS alone, and no job here builds for iOS: the apps are another repository's.
IOS_ONLY = "cmake/patches/ios/"
# What the modules job compiles (modules/CMakeLists.txt), in addition to public module headers and shared tests.
MODULES_JOB_SOURCES = (
    "modules/dsp/",
    "modules/core/",
    "modules/plugin-host/core/",
    "modules/visage-ui/src/movement_edit.cpp",
    "modules/visage-ui/src/kit/model.cpp",
    "modules/CMakeLists.txt",
    "cmake/",
)
# Products whose engines factory/showcase/CMakeLists.txt compiles into studio-showcase.
SHOWCASE_PRODUCTS = (
    "livecut-redux",
    "tract-form",
    "pole-field",
    "cutline",
    "torus-glide",
    "strike-body",
    "prism-vein",
    "subprint",
    "diptych",
    "resolvent",
    "sendust",
)
ENGINE_PARTS = {"livecut-redux": ("src/engine/",)}
SHOWCASE_SOURCES = (
    "modules/core/",
    "modules/dsp/",
    "cmake/",
    *(f"products/{p}/{part}" for p in SHOWCASE_PRODUCTS for part in ENGINE_PARTS.get(p, ("core/", "engine/"))),
)
# Diptych embeds these marks in its editor. Only its filter headers reach studio-showcase.
DIPTYCH_MARKS = {
    f"products/{p}/brand/logo/{p}-mark-on-dark.svg" for p in ("nitride", "kymogram", "tract-form", "hba-2x9")
}
# What research/gain compiles and calls directly: Livecut's Cutter and pad programs with its test drum loop, and
# Tract Form's engine. The factory job builds its render-gain target when one of these changes.
RESEARCH_GAIN_SOURCES = (
    "research/gain/",
    "cmake/",
    "products/livecut-redux/CMakeLists.txt",
    "products/livecut-redux/src/engine/",
    "products/livecut-redux/tests/engine/DrumLoop.h",
    "products/tract-form/CMakeLists.txt",
    "products/tract-form/core/",
    "products/tract-form/engine/",
    ".github/workflows/factory.yml",
)
# macOS products, longest first (median minutes of each product's step; ci_health.py reports drift).
# Used for macOS ranking checks and as the fallback ordering when a lane has no measured weight for a product.
MACOS_LONGEST_FIRST = (
    "kindred",
    "hba-g96",
    "diptych",
    "kymogram",
    "sendust",
    "stage",
    "subprint",
    "strike-body",
    "tract-form",
    "cutline",
    "orbit-tension",
    "timeslip",
    "apside",
    "nitride",
    "kick-stencil",
    "pole-field",
    "torus-glide",
    "prism-vein",
    "hba-2x9",
    "hatflux",
    "hitglide",
    "wakefield",
    "varactor",
    "peak-mantle",
    "vitrelith",
    "hba-3x12",
    "phase-weld",
    "lumenverb",
    "backplane",
    "drive-braid",
    "skewline",
    "resolvent",
    "isotidal",
    "afterbar",
)
# Per-lane median step seconds (measured over successful builds to 18 December 2026, Stage's to the 23rd, Skewline's to
# the 25th) used by greedy
# LPT bin-packing so each runner in a lane finishes near the same wall time. A product missing here gets the lane's
# largest weight so new products lead and spread across distinct batches.
LANE_SECONDS: dict[Lane, Mapping[str, int]] = {
    "ubuntu": {
        "livecut-redux": 708,
        "kindred": 605,
        "diptych": 470,
        "stage": 393,
        "tract-form": 368,
        "sendust": 368,
        "hba-g96": 366,
        "strike-body": 366,
        "cutline": 358,
        "subprint": 286,
        "hatflux": 281,
        "lumenverb": 272,
        "hitglide": 268,
        "kymogram": 263,
        "phase-weld": 254,
        "kick-stencil": 252,
        "backplane": 250,
        "torus-glide": 250,
        "orbit-tension": 237,
        "varactor": 233,
        "skewline": 230,
        "wakefield": 230,
        "timeslip": 215,
        "apside": 215,
        "pole-field": 228,
        "prism-vein": 218,
        "drive-braid": 214,
        "nitride": 213,
        "hba-2x9": 204,
        "hba-3x12": 204,
        "peak-mantle": 203,
        "resolvent": 200,
        "vitrelith": 200,
        "isotidal": 197,
        "afterbar": 78,
    },
    "macos": {
        "kindred": 437,
        "hba-g96": 376,
        "stage": 329,
        "sendust": 272,
        "kymogram": 256,
        "tract-form": 252,
        "cutline": 212,
        "drive-braid": 210,
        "diptych": 208,
        "strike-body": 208,
        "vitrelith": 208,
        "subprint": 202,
        "hatflux": 200,
        "orbit-tension": 199,
        "torus-glide": 199,
        "isotidal": 196,
        "kick-stencil": 195,
        "pole-field": 188,
        "prism-vein": 188,
        "phase-weld": 182,
        "lumenverb": 178,
        "hitglide": 178,
        "varactor": 174,
        "skewline": 173,
        "wakefield": 173,
        "timeslip": 170,
        "apside": 170,
        "peak-mantle": 170,
        "backplane": 164,
        "hba-2x9": 162,
        "resolvent": 162,
        "hba-3x12": 160,
        "nitride": 154,
        "afterbar": 37,
    },
    "windows": {
        "kindred": 323,
        "hba-g96": 258,
        "tract-form": 250,
        "strike-body": 226,
        "sendust": 189,
        "cutline": 184,
        "diptych": 180,
        "orbit-tension": 180,
        "stage": 178,
        "kymogram": 178,
        "torus-glide": 174,
        "kick-stencil": 162,
        "subprint": 160,
        "prism-vein": 152,
        "drive-braid": 152,
        "pole-field": 150,
        "hba-3x12": 148,
        "lumenverb": 144,
        "peak-mantle": 143,
        "hba-2x9": 141,
        "skewline": 140,
        "wakefield": 140,
        "timeslip": 138,
        "apside": 138,
        "hitglide": 138,
        "vitrelith": 138,
        "phase-weld": 137,
        "nitride": 136,
        "resolvent": 136,
        "hatflux": 134,
        "isotidal": 134,
        "varactor": 129,
        "backplane": 126,
        "afterbar": 118,
    },
    "realtime": {
        "livecut-redux": 157,
        "cutline": 68,
        "kindred": 62,
        "sendust": 52,
        "orbit-tension": 42,
        "kick-stencil": 35,
        "diptych": 34,
        "kymogram": 33,
        "hba-g96": 31,
        "pole-field": 31,
        "strike-body": 30,
        "tract-form": 29,
        "prism-vein": 26,
        "hba-3x12": 24,
        "hba-2x9": 20,
        "stage": 19,
        "vitrelith": 18,
        "skewline": 17,
        "wakefield": 17,
        "timeslip": 16,
        "apside": 16,
        "subprint": 16,
        "torus-glide": 16,
        "drive-braid": 14,
        "peak-mantle": 14,
        "hitglide": 12,
        "backplane": 12,
        "resolvent": 12,
        "phase-weld": 11,
        "hatflux": 10,
        "lumenverb": 10,
        "varactor": 10,
        "nitride": 10,
        "isotidal": 10,
        "afterbar": 4,
    },
}
# A job of the Ubuntu, RealtimeSanitizer, Windows or macOS lane is a batch: its runner builds, tests and validates up
# to BATCH[lane] products in turn, one step each, and the lane's job (macos-product.yml's for macOS) has a step for
# each place. Under GitHub Team, the org has 60 concurrent standard jobs (Linux and Windows) and 5 concurrent macOS
# jobs. A build of every product deals macOS 4 batches, which with Livecut's job fill those 5 and no more: macOS is the
# lane that ends such a build (docs/ci-audit-2026-11-30.md, finding 18). Ubuntu uses 6 batches of 6, Windows 4 batches
# of 9, and RealtimeSanitizer 3 batches of 12 (leaving ample headroom within the 60-job cap).
BATCH: dict[Lane, int] = {"ubuntu": 6, "realtime": 12, "windows": 9, "macos": 9}
# Pull requests use the same batch sizes.
PULL_REQUEST_BATCH: dict[Lane, int] = {**BATCH}
# The plan's products that each lane's batches are dealt from.
BATCHED: dict[Lane, ProductListKey] = {
    "ubuntu": "products",
    "realtime": "realtime",
    "windows": "windows",
    "macos": "macos",
}
# Platform tooling PRs sample Windows. Leave the five macOS runners to the queue and main, which both
# build every affected product. The sample covers a MIDI effect, an instrument and a sidechain effect.
PR_SAMPLE = ("cutline", "hba-2x9", "pole-field")
EVENTS: tuple[Event, ...] = ("pull_request", "merge_group", "main")
# What only the macOS, Windows, Livecut and RealtimeSanitizer jobs read: the workflows that define them, their
# toolchains and patches, pluginval's and clap-validator's fetch, and plugin-host's macOS- and Windows-only tests. A
# pull request runs those jobs, macOS's excepted, only when it changes one of these, since then they are what is under
# test; otherwise the merge queue runs them.
MACOS_WORKFLOW = (
    ".github/workflows/macos-product.yml",
    ".github/actions/macos-plugin/",
    "factory/release/auval.sh",
)
PLATFORM_CI_INPUTS = (
    *NATIVE_WORKFLOW,
    *MACOS_WORKFLOW,
    ".github/workflows/livecut.yml",
    "cmake/windows-release.ps1",
    "cmake/patches/windows/",
    "cmake/patches/macos/",
    "cmake/macos-build-tools.sh",
    "factory/release/pluginval.sh",
    "factory/release/clap-validator.sh",
    "modules/plugin-host/tests/windows/",
    "modules/plugin-host/tests/Windows",
    "modules/plugin-host/tests/Mac",
)
PLATFORM_JOBS = ("realtime", "windows", "windows-modules", "macos", "livecut")
# test_released_names.py reads the current choices, factory presets and compatibility tables.
RELEASED_NAME_INPUTS = re.compile(
    r"products/[^/]+/(?:docs/parameters\.json|presets/[^/]+\.json|core/include/[^/]+/renamed\.h)$"
)
# The film's five engine hosts and the interfaces they call. The factory job compiles the hosts.
FILM_HOST_INPUTS = re.compile(
    r"film/(?:[^/]+/)*(?:CMakeLists\.txt|[^/]+\.cpp)$|products/[^/]+/(?:core|engine)/include/"
)
# Repository files outside web/ that the website's own tests read (web/tests/*.test.ts and release_manifests.py,
# which reads release.py and the catalog it reads).
# The Field Guide also quotes Pole Field sources and adaa.h (web/tests/guide-excerpts.test.ts), each
# plug-in's manual is built from its parameter reference (web/lib/manuals.ts), its changelog and the digest from
# its release notes (web/lib/changelog-fs.ts), and the site's Afterbar text names the controls in Afterbar's sources
# (web/tests/afterbar-words.test.ts). The videos' order, chapters and lengths are the film's (web/lib/youtube-fs.ts), and
# each Audio Unit's type is its CMakeLists.txt's (web/tests/requirements.test.ts).
WEBSITE_INPUTS = re.compile(
    r"products/[^/]+/presets/|products/[^/]+/docs/releases/|products/cutline/(patterns|fills)/|"
    r"products/pole-field/(core|engine)/src/|"
    r"products/afterbar/(?:[^/]+\.(?:h|cpp)|tests/WordsTests\.cpp)$|"
    r"products/[^/]+/(?:docs/parameters\.json|ui/src/theme\.h|LICENSE|README\.md)$|"
    r"products/[^/]+/(?:plugin/)?src/(?:(?:PluginProcessor|Processor|Presets)\.(?:h|cpp)|PluginModel\.cpp)$|"
    r"products/[^/]+/(?:plugin/|ui/)?CMakeLists\.txt$|"
    r"film/series/.*\.json$|film/src/(?:Root|Sessions)\.tsx$|"
    r"\.claude/skills/hba-product-media/scripts/profiles\.json$|"
    r"products/[^/]+/core/.*params\.(?:h|cpp)$|"
    r"modules/dsp/include/hba/dsp/adaa\.h$|modules/core/include/hba/core/mutate\.h$|"
    r"modules/core/include/hba/core/history\.h$|cmake/Product\.cpp\.in$|"
    r"modules/plugin-host/include/hba/host/studio_preset_bank\.h$|"
    r"factory/catalog\.py$|factory/release/(?:release\.py|store\.py|linux\.sh|linux-bundle\.sh|pluginval\.sh|"
    r"clap-validator\.sh|former-names\.json|installer-history\.json|fixtures/store/)"
)
# The lessons and the course, which quote product code: _selected_checks reads them for the files they quote.
QUOTING_LESSONS = ("web/lib/practice.ts", "web/lib/blind-corner.ts")
# What the film's tests read besides Python (film/tests/run_ci.py, in the python job).
FILM_TEST_INPUTS = re.compile(
    r"film/.*\.(?:json|txt|html|js|css)$|\.claude/skills/hba-product-media/scripts/profiles\.json$|"
    r"factory/release/former-names\.json$|web/lib/practice-charts\.json$|"
    r"web/public/learn/[^/]+/(?:part\.mid|audio/[^/]+\.flac)$"
)


@functools.cache
def cmake_text(path: Path) -> str:
    """A CMake file, or every CMakeLists.txt and .cmake file under a directory, skipping vendored and build trees."""
    if path.is_file():
        return path.read_text(errors="replace")
    chunks: list[str] = []
    for parent, dirs, files in os.walk(path):
        dirs[:] = sorted(d for d in dirs if d not in VENDOR)
        chunks += [
            (Path(parent) / name).read_text(errors="replace")
            for name in sorted(files)
            if name == "CMakeLists.txt" or name.endswith(".cmake")
        ]
    return "\n".join(chunks)


def names_shared_test(text: str, path: str, prefix: str) -> bool:
    """Whether CMake text compiles the shared test `path`, spelled from the repository ("modules/") or from modules/ ("")."""
    relative = path.removeprefix("modules/")
    match = SHARED_TESTS.match(path)
    if match is None:
        return False
    tree = match.group().removeprefix("modules/")
    if Path(path).suffix in TRANSLATIONS or Path(path).name == "CMakeLists.txt":
        # The file itself, or a directory between it and tests/ that a consumer adds whole.
        parts = Path(relative).parts
        spellings = ["/".join(parts[:end]) for end in range(len(parts), 1, -1)]
        return any(
            (prefix + s) in text and re.search(rf"(?<![\w.-]){re.escape(prefix + s)}(?![\w./-])", text)
            for s in spellings
        )
    return (prefix + tree) in text and re.search(rf"(?<![\w.-]){re.escape(prefix + tree)}", text) is not None


def longest_first(products: Iterable[str]) -> list[str]:
    """Order macOS products by MACOS_LONGEST_FIRST, unranked products first and in catalogue order."""
    rank = {name: i for i, name in enumerate(MACOS_LONGEST_FIRST)}
    return sorted(products, key=lambda name: rank.get(name, -1))


def batches(products: Sequence[str], size: int, weights: Mapping[str, float] | None = None) -> list[str]:
    """Pack `products` into as few batches of at most `size` as hold them. Each batch is the space-separated slugs one
    job builds in order.

    When `weights` is given, uses capacity-constrained greedy Longest Processing Time (LPT) bin-packing: products are
    placed heaviest-first into whichever batch below `size` currently has the smallest total weight, unranked products
    take the lane's largest weight so they spread across batches, and batches are ordered heaviest-first so the last
    batch is always the lightest (receiving `shared_lint_product`). Without `weights`, deals in round-robin order."""
    if not products:
        return []
    count = -(-len(products) // size)
    if weights is None:
        return [" ".join(products[first::count]) for first in range(count)]
    default_weight = float(max(weights.values(), default=300))
    # Preserve input tie-break order while sorting heaviest-first.
    indexed = sorted(enumerate(products), key=lambda item: (-float(weights.get(item[1], default_weight)), item[0]))
    bins: list[list[str]] = [[] for _ in range(count)]
    loads = [0.0] * count
    for _, slug in indexed:
        target = min((i for i in range(count) if len(bins[i]) < size), key=lambda i: (loads[i], len(bins[i])))
        bins[target].append(slug)
        loads[target] += float(weights.get(slug, default_weight))
    # Heaviest batch first, lightest last so shared_lint_product picks the lightest Ubuntu batch.
    ordered_bins = [group for _, group in sorted(zip(loads, bins), key=lambda pair: -pair[0]) if group]
    return [" ".join(group) for group in ordered_bins]


def with_batches(plan: PlanBase, sizes: Mapping[Lane, int] = BATCH) -> Plan:
    """`plan` with each lane's products packed by greedy LPT into batches of at most `sizes[lane]`, `<lane>_batches`,
    and the product whose clang-tidy check reads the shared modules' units, `lint_shared`."""
    ubuntu_batches = batches(plan[BATCHED["ubuntu"]], sizes["ubuntu"], LANE_SECONDS["ubuntu"])
    realtime_batches = batches(plan[BATCHED["realtime"]], sizes["realtime"], LANE_SECONDS["realtime"])
    windows_batches = batches(plan[BATCHED["windows"]], sizes["windows"], LANE_SECONDS["windows"])
    macos_batches = batches(longest_first(plan[BATCHED["macos"]]), sizes["macos"], LANE_SECONDS["macos"])
    return {
        **plan,
        "macos": longest_first(plan["macos"]),
        "ubuntu_batches": ubuntu_batches,
        "realtime_batches": realtime_batches,
        "windows_batches": windows_batches,
        "macos_batches": macos_batches,
        "lint_shared": shared_lint_product(ubuntu_batches),
    }


def builds_plugin_modules(product: str, root: Path = ROOT) -> bool:
    """Whether `product`'s build compiles the shared editor and plug-in modules (cmake/StudioProject.cmake)."""
    path = root / "products" / product / "CMakeLists.txt"
    return path.is_file() and re.search(r"\bhba_(?:product_plugin|add_plugin_modules)\(", cmake_text(path)) is not None


def builds_recall_tests(product: str, root: Path = ROOT) -> bool:
    """Whether `product` has a saved session, without which its build leaves RECALL_TESTS out (hba_add_recall_tests)."""
    return (root / "factory/release/fixtures" / f"{product}.vststate").is_file()


def shared_lint_units(product: str, root: Path = ROOT) -> frozenset[str]:
    """The SHARED_LINT_UNITS `product` compiles as every other does. A product without the plug-in modules may compile
    some of them in its own tests, against JUCE settings of its own."""
    if not builds_plugin_modules(product, root):
        return frozenset()
    return SHARED_LINT_UNITS if builds_recall_tests(product, root) else SHARED_LINT_UNITS - {RECALL_TESTS}


def shared_lint_product(ubuntu_batches: Sequence[str], root: Path = ROOT) -> str:
    """The Ubuntu product whose clang-tidy check reads the shared modules' units for the whole run (lint): the last
    product of the last batch, which has the fewest products, that builds the plug-in modules and, if any does, the
    recall tests. Empty when none builds them: then every product checks every unit it compiles."""
    dealt = [product for batch in reversed(ubuntu_batches) for product in reversed(batch.split())]
    builders = [product for product in dealt if builds_plugin_modules(product, root)]
    return next((product for product in builders if builds_recall_tests(product, root)), next(iter(builders), ""))


def places(lane: Lane, batch: str) -> list[str]:
    """The step outputs that number a batch's products for its lane's steps: product1 to product<n>."""
    products = batch.split()
    if not 0 < len(products) <= BATCH[lane]:
        raise ValueError(
            f"'{batch}' is not 1 to {BATCH[lane]} products: a {lane} job has a step for each of "
            f"native.py's BATCH['{lane}'] places"
        )
    return [f"product{place}={product}" for place, product in enumerate(products, 1)]


def pr_products(selected: Sequence[str], own: Collection[str]) -> list[str]:
    """Windows PR coverage includes each changed product and a sample of shared consumers."""
    if set(selected) <= set(own):
        return list(selected)
    sample = [p for p in PR_SAMPLE if p in selected]
    sample += [p for p in longest_first(selected) if p not in sample][: len(PR_SAMPLE) - len(sample)]
    return [p for p in selected if p in own or p in sample]


def diptych_filter_header(path: str) -> bool:
    return path.startswith("products/kymogram/core/include/") and Path(path).suffix in HEADERS


def showcase_source(path: str) -> bool:
    """Whether studio-showcase compiles the file, or a header of it."""
    return path.startswith(SHOWCASE_SOURCES) or diptych_filter_header(path)


class _ModuleGraph(TypedDict):
    consumers: dict[str, frozenset[str]]
    realtime_consumers: dict[str, frozenset[str]]
    known_products: frozenset[str]
    known_module_cpps: frozenset[str]


def _cmake_sources(root: Path, cmake_path: Path, base_rel: str) -> set[str]:
    """Translation unit paths named in `cmake_path`, resolved relative to `base_rel` (or repo root for modules/...)."""
    if not cmake_path.is_file():
        return set()
    cleaned = "\n".join(line.split("#", 1)[0] for line in cmake_path.read_text(errors="replace").splitlines())
    cleaned = cleaned.replace("${CMAKE_CURRENT_SOURCE_DIR}/", "").replace("${HBA_STUDIO_ROOT}/", "")
    found: set[str] = set()
    for match in CMAKE_SOURCE_RE.findall(cleaned):
        rel = match if match.startswith("modules/") else f"{base_rel}/{match}"
        if (root / rel).is_file():
            found.add(rel)
    return found


def _walk_cpp(directory: Path, root: Path, *, skip_vendor: bool = True) -> list[str]:
    if not directory.is_dir():
        return []
    skip = VENDOR if skip_vendor else {"build", "_deps", ".cpm-cache"}
    out: list[str] = []
    for parent, dirs, files in os.walk(directory):
        dirs[:] = sorted(d for d in dirs if d not in skip)
        for name in sorted(files):
            path = Path(parent) / name
            if path.suffix in CPP_SOURCES:
                out.append(path.relative_to(root).as_posix())
    return out


@functools.cache
def _module_graph(root: Path) -> _ModuleGraph:
    """Static transitive `#include` map from files under `modules/` to the products that compile or include them."""
    all_files: set[str] = set()
    module_headers: dict[str, str] = {}
    for inc_root in MODULE_INCLUDE_ROOTS:
        inc_dir = root / inc_root
        if not inc_dir.is_dir():
            continue
        for rel in _walk_cpp(inc_dir, root, skip_vendor=False):
            all_files.add(rel)
            module_headers[Path(rel).relative_to(inc_root).as_posix()] = rel
    for rel in _walk_cpp(root / "modules", root):
        all_files.add(rel)

    products_dir = root / "products"
    known_products: set[str] = set()
    product_include_maps: dict[str, dict[str, str]] = {}
    global_product_headers: dict[str, str] = {}
    product_files: dict[str, list[str]] = {}
    if products_dir.is_dir():
        for entry in sorted(products_dir.iterdir()):
            if not entry.is_dir() or entry.name in VENDOR:
                continue
            slug = entry.name
            known_products.add(slug)
            files = _walk_cpp(entry, root)
            product_files[slug] = files
            all_files.update(files)
            prefix = f"products/{slug}/"
            local_map: dict[str, str] = {}
            for sub in ("core/include/", "engine/include/", "ui/include/", "plugin/include/"):
                full_sub = prefix + sub
                for rel in files:
                    if rel.startswith(full_sub):
                        key = rel.removeprefix(full_sub)
                        local_map.setdefault(key, rel)
                        global_product_headers.setdefault(key, rel)
            for sub in (
                "core/src/",
                "engine/src/",
                "ui/src/",
                "ui/tools/",
                "plugin/src/",
                "tools/",
                "core/",
                "engine/",
                "ui/",
                "plugin/",
                "src/",
                "tests/",
                "",
            ):
                full_sub = prefix + sub
                for rel in files:
                    if rel.startswith(full_sub):
                        local_map.setdefault(rel.removeprefix(full_sub), rel)
            product_include_maps[slug] = local_map

    include_cache: dict[tuple[str, str | None], frozenset[str]] = {}

    def direct_includes(rel: str, product: str | None) -> frozenset[str]:
        key = (rel, None if rel.startswith("modules/") else product)
        cached = include_cache.get(key)
        if cached is not None:
            return cached
        full = root / rel
        deps: set[str] = set()
        if full.is_file():
            parent_dir = posixpath.dirname(rel)
            local_map = product_include_maps.get(key[1], {}) if key[1] is not None else {}
            for inc in INCLUDE_RE.findall(full.read_text(errors="replace")):
                cand = posixpath.normpath(posixpath.join(parent_dir, inc))
                if cand in all_files:
                    deps.add(cand)
                elif inc in local_map:
                    deps.add(local_map[inc])
                elif inc in module_headers:
                    deps.add(module_headers[inc])
                elif inc in global_product_headers:
                    deps.add(global_product_headers[inc])
        result = frozenset(deps)
        include_cache[key] = result
        return result

    module_closure_cache: dict[str, frozenset[str]] = {}

    def module_closure(start: str) -> frozenset[str]:
        cached = module_closure_cache.get(start)
        if cached is not None:
            return cached
        seen: set[str] = set()
        stack = [start]
        while stack:
            cur = stack.pop()
            if cur in seen:
                continue
            seen.add(cur)
            stack.extend(direct_includes(cur, None) - seen)
        result = frozenset(p for p in seen if p.startswith("modules/"))
        module_closure_cache[start] = result
        return result

    def reach_modules(roots: Iterable[str], product: str) -> set[str]:
        seen: set[str] = set()
        modules_reached: set[str] = set()
        stack = list(roots)
        while stack:
            cur = stack.pop()
            if cur in seen:
                continue
            seen.add(cur)
            if cur.startswith("modules/"):
                modules_reached |= module_closure(cur)
                continue
            stack.extend(direct_includes(cur, product) - seen)
        return modules_reached

    visage_sources = _cmake_sources(root, root / "modules/visage-ui/CMakeLists.txt", "modules/visage-ui")
    host_sources = _cmake_sources(root, root / "modules/plugin-host/CMakeLists.txt", "modules/plugin-host")
    alloc_sources = _cmake_sources(root, root / "modules/core/CMakeLists.txt", "modules/core")
    modules_only_sources = _cmake_sources(root, root / "modules/CMakeLists.txt", "modules")
    studio_proj_sources = _cmake_sources(root, root / "cmake/StudioProject.cmake", "modules")
    format_probe_sources = {p for p in studio_proj_sources if "/testing/" in p}
    program_test_sources = {p for p in studio_proj_sources if "/tests/" in p}
    known_module_cpps = frozenset(
        visage_sources | host_sources | alloc_sources | modules_only_sources | studio_proj_sources
    )

    shared_test_ref = re.compile(r"modules/[^/\s\"']+/tests/[^\s\"')]+\.(?:cpp|cxx|cc|mm|c|m)(?![\w.-])")
    consumers_mut: dict[str, set[str]] = {}
    rt_consumers_mut: dict[str, set[str]] = {}

    for slug in sorted(known_products):
        cm = cmake_text(products_dir / slug)
        all_roots = list(product_files[slug])
        rt_prefix = f"products/{slug}/"
        rt_roots = [
            f for f in product_files[slug] if not f.removeprefix(rt_prefix).startswith(NON_REALTIME_PRODUCT_DIRS)
        ]

        for ref in sorted(set(shared_test_ref.findall(cm))):
            if ref.startswith("modules/plugin-host/tests/windows/") or not (root / ref).is_file():
                continue
            all_roots.append(ref)
            if not ref.startswith(NON_REALTIME_MODULES):
                rt_roots.append(ref)

        if builds_plugin_modules(slug, root):
            all_roots.extend(visage_sources)
            all_roots.extend(host_sources)
        if "hba_allocation_probe" in cm:
            all_roots.extend(alloc_sources)
            rt_roots.extend(alloc_sources)
        product_tests = re.search(r"\bhba_product_tests\s*\(", cm)
        if product_tests:
            all_roots.extend(program_test_sources)
        if product_tests or re.search(r"\bhba_enable_catch2_tests\s*\(", cm):
            all_roots.extend(format_probe_sources)

        for dep in reach_modules(all_roots, slug):
            consumers_mut.setdefault(dep, set()).add(slug)
        for dep in reach_modules(rt_roots, slug):
            if not dep.startswith(NON_REALTIME_MODULES):
                rt_consumers_mut.setdefault(dep, set()).add(slug)

    return {
        "consumers": {k: frozenset(v) for k, v in consumers_mut.items()},
        "realtime_consumers": {k: frozenset(v) for k, v in rt_consumers_mut.items()},
        "known_products": frozenset(known_products),
        "known_module_cpps": known_module_cpps,
    }


def module_consumers(
    path: str,
    products: Sequence[str],
    root: Path = ROOT,
    *,
    realtime: bool = False,
) -> list[str] | None:
    """The subset of `products` that transitively compile or include `path` under `modules/`.
    Returns None when `path` cannot be scoped precisely (deleted, non-C++, or unrecognized compiled unit),
    telling the caller to fall back conservatively to every product."""
    if path in MODULES_ONLY_FILES:
        return []
    if realtime and path.startswith(NON_REALTIME_MODULES):
        return []
    suffix = Path(path).suffix
    if suffix not in CPP_SOURCES or not (root / path).is_file():
        return None
    graph = _module_graph(root.resolve())
    if suffix in TRANSLATIONS and path not in graph["known_module_cpps"]:
        return None
    table = graph["realtime_consumers"] if realtime else graph["consumers"]
    matched = table.get(path, frozenset())
    known = graph["known_products"]
    return [name for name in products if name in matched or name not in known]


def reads_manual(product: Path, path: str, *, realtime: bool) -> bool:
    tests = cmake_text(product / "tests")
    for target, manual in re.findall(r'\bhba_test_input\s*\(\s*(\S+)\s+\S+\s+"?([^"\s)]+)"?\s*\)', tests):
        if manual == path and (
            not realtime or re.search(rf"\bhba_realtime_suite\s*\(\s*{re.escape(target)}(?=[\s)])", tests)
        ):
            return True
    return False


def affected(
    products: Sequence[str],
    changes: Collection[str] | None,
    root: Path = ROOT,
    direct: Collection[str] = (),
    *,
    realtime: bool = False,
) -> list[str]:
    if changes is None or any(p.startswith(SHARED) or p.startswith(("cmake/", "factory/quality/")) for p in changes):
        return list(products)
    # hba_product_tests (cmake/StudioProject.cmake) builds some shared tests into every product.
    studio = cmake_text(root / "cmake")
    selected: set[str] = set(direct)
    for p in changes:
        if p == STUDIO_MARK and not realtime:
            return list(products)
        if p.startswith("modules/") and not SHARED_TESTS.match(p):
            scoped = module_consumers(p, products, root, realtime=realtime)
            if scoped is None:
                return list(products)
            selected.update(scoped)
            continue
        if SHARED_TESTS.match(p):
            if realtime and p.startswith(NON_REALTIME_MODULES):
                continue
            if names_shared_test(studio, p, "modules/"):
                return list(products)
            for name in products:
                if names_shared_test(cmake_text(root / "products" / name), p, "modules/"):
                    selected.add(name)
            continue
        if p in ("factory/showcase/showcase_sources.cpp", "factory/showcase/showcase_common.h"):
            selected.add("livecut-redux")
            continue
        if diptych_filter_header(p) or p == "products/nitride/core/include/hl/params.h":
            selected.add("diptych")
        elif not realtime and p in DIPTYCH_MARKS:
            selected.add("diptych")
        for name in products:
            prefix = f"products/{name}/"
            if (
                p.startswith(prefix)
                and (
                    not p.endswith(".md")
                    or reads_manual(root / "products" / name, p.removeprefix(prefix), realtime=realtime)
                )
                and not p.startswith((f"{prefix}press/", STAGE_APP))
                and p != f"{prefix}LICENSE"
                and (not realtime or not p.removeprefix(prefix).startswith(NON_REALTIME_PRODUCT_DIRS))
            ):
                selected.add(name)

    return [name for name in products if name in selected]


def modules_job_source(path: str) -> bool:
    if path.startswith(MODULES_JOB_SOURCES):
        return True
    p = Path(path)
    return (
        len(p.parts) >= 4
        and p.parts[0] == "modules"
        and p.parts[2] == "include"
        and p.suffix in HEADERS
        and not VENDOR.intersection(p.parts)
    )


def changes_python(paths: Iterable[str] | None) -> bool:
    """Whether any changed path affects Python code, what the film's tests read, Python tooling config, or the Python
    CI gate."""
    if paths is None:
        return True
    return any(
        p.endswith((".py", ".pyi"))
        or p in PYTHON_CONFIG_INPUTS
        or p in {"studio.json", ".github/workflows/native.yml"}
        or FILM_TEST_INPUTS.match(p)
        for p in paths
    )


def changes_cpp(paths: Iterable[str]) -> bool:
    """Whether any path compiles as C++ (a source/header outside web/, CMake settings, or studio.json)."""
    return any(
        p == "studio.json"
        or (
            not p.startswith("web/")
            and (Path(p).suffix in TRANSLATIONS | HEADERS | {".inc"} or COMPILE_SETTINGS.search(p) is not None)
        )
        for p in paths
    )


def base_json(root: Path, base: str, path: str) -> object:
    return json.loads(
        subprocess.check_output(["git", "cat-file", "blob", f"{base}:{path}"], cwd=root, stderr=subprocess.PIPE)
    )


def catalogue_products(studio: object) -> dict[str, dict[str, object]]:
    fields = {
        "publisher",
        "website",
        "repository",
        "formerRepository",
        "store",
        "platforms",
        "formatsNotOffered",
        "aaxManufacturerCode",
        "products",
        "archive",
    }
    if not isinstance(studio, dict) or studio.keys() - fields:
        raise ValueError("unrecognised studio.json structure")
    items = studio["products"]
    archive = studio.get("archive", {})
    if not isinstance(items, dict) or not items or not isinstance(archive, dict):
        raise ValueError("studio.json needs product and archive records keyed by slug")
    if items.keys() & archive.keys():
        raise ValueError("a retired product cannot be active")

    def has_strings(record: object, keys: Collection[str]) -> bool:
        return isinstance(record, dict) and all(isinstance(record.get(k), str) and record[k] for k in keys)

    companion = {"name", "bundle", "pluginCode"}
    identity = companion | {"manufacturerCode", "license"}
    known = identity | {"artifacts", "tier", "kind", "stage", "price", "firstEdition", "companions"}
    validated: dict[str, dict[str, object]] = {}
    for slug, item in (items | archive).items():
        if not isinstance(slug, str) or not isinstance(item, dict):
            raise ValueError(f"studio.json has an incomplete product record for {slug}")
        required = identity | ({"artifacts", "tier"} if slug in items else {"finalRelease", "retired"})
        if not has_strings(item, required):
            raise ValueError(f"studio.json has an incomplete product record for {slug}")
        catalog.stage(item)
        companions = item.get("companions", {})
        if (
            item.keys() - known - required
            or not isinstance(companions, dict)
            or any(
                not has_strings(c, companion)
                or c.keys() - companion - {"artifacts"}
                or ("artifacts" in c and not has_strings(c, {"artifacts"}))
                for c in companions.values()
            )
        ):
            raise ValueError(f"unrecognised product fields in studio.json for {slug}")
        if slug in items:
            validated[slug] = item
    return validated


def changed_catalogue(root: Path, base: str, products: Sequence[str]) -> set[str]:
    previous = base_json(root, base, "studio.json")
    old = catalogue_products(previous)
    assert isinstance(previous, dict)
    current = catalog.studio(root)
    new = catalogue_products(current)
    if list(new) != list(products):
        raise ValueError("product list differs from studio.json")

    # Only active records build. The website and factory still check retirement and store contracts.
    if old.keys() - new.keys() - current.get("archive", {}).keys():
        raise ValueError("removed products must appear in the archive")

    def global_settings(studio: Mapping[str, object]) -> dict[str, object]:
        return {k: v for k, v in studio.items() if k not in ("products", "archive")}

    if global_settings(previous) != global_settings(current):
        return set(products)
    return {name for name in new if old.get(name) != new[name]}


def allowance_records(data: object, products: Collection[str]) -> dict[tuple[str, str], AllowanceRow]:
    if not isinstance(data, dict) or data.keys() != {"allowance"} or not isinstance(data["allowance"], list):
        raise ValueError("expected an allowance list")
    records: dict[tuple[str, str], AllowanceRow] = {}
    for index, row in enumerate(data["allowance"], 1):
        if not isinstance(row, dict) or row.keys() != {"product", "test", "seconds", "reason"}:
            raise ValueError(f"invalid allowance at entry {index}")
        product = row["product"]
        test_name = row["test"]
        reason = row["reason"]
        seconds = row["seconds"]
        if (
            not isinstance(product, str)
            or not product.strip()
            or not isinstance(test_name, str)
            or not test_name.strip()
            or not isinstance(reason, str)
            or not reason.strip()
            or product not in products
            or type(seconds) is not int
            or seconds <= 0
        ):
            raise ValueError(f"invalid allowance at entry {index}")
        key = (product, test_name)
        if key in records:
            raise ValueError(f"duplicate allowance for {key}")
        records[key] = {"product": product, "test": test_name, "seconds": seconds, "reason": reason}
    return records


def changed_allowances(root: Path, base: str, products: Collection[str]) -> set[str]:
    old = allowance_records(base_json(root, base, TEST_ALLOWANCE), products)
    new = allowance_records(json.loads((root / TEST_ALLOWANCE).read_text(encoding="utf-8")), products)
    return {key[0] for key in old.keys() | new.keys() if old.get(key) != new.get(key)}


def recall_readers(root: Path, paths: set[str], products: Sequence[str], base: str | None) -> set[str]:
    """Sessions are opened by the plug-in tests, outside the engine sanitizer suite."""
    prefix = "factory/release/fixtures/"
    tables = {prefix + "parameters.json", prefix + "earlier.json"} & paths
    sessions = {p for p in paths if p.startswith(prefix) and p.endswith(".vststate")}
    readers: set[str] = set()
    try:
        if sessions:
            owners = {f"{prefix}{slug}.vststate": slug for slug in products}
            versions = json.loads((root / prefix / "earlier.json").read_text(encoding="utf-8"))
            for slug, entries in versions.items():
                for version in entries:
                    path = f"{prefix}{slug}-{version}.vststate"
                    if path in owners or slug not in products:
                        raise ValueError(f"ambiguous session {path}")
                    owners[path] = slug
            readers.update(owners[path] for path in sessions)
        for path in tables:
            if not base:
                raise ValueError(f"no comparison base for {path}")
            old = base_json(root, base, path)
            new = json.loads((root / path).read_text(encoding="utf-8"))
            if not isinstance(old, dict) or not isinstance(new, dict):
                raise ValueError(f"invalid table {path}")
            keys = old.keys() | new.keys()
            if keys.difference(products):
                raise ValueError(f"unknown session owner in {path}")
            readers.update(k for k in keys if k not in old or k not in new or old[k] != new[k])
    except (OSError, subprocess.CalledProcessError, ValueError, KeyError, TypeError, AttributeError) as error:
        print(f"Checking all plug-ins because recall inputs cannot be scoped: {error}", file=sys.stderr)
        return set(products)
    return readers


def plan_checks(
    products: Sequence[str],
    changes: Sequence[str] | None,
    version_only: Collection[str] = (),
    root: Path = ROOT,
    event: str = "main",
    keys_changed: Callable[[str], bool] = lambda path: True,
    base: str | None = None,
    queue_passed: bool = False,
) -> Plan:
    """Only pull requests can shorten the checks. A merge group must pass main's plan before landing, here or in the
    pull request's own run of the same tree (without_passed_lanes), so main's own build repeats none of it when the
    queue passed every commit in its range (passed_by_queue)."""
    if event not in EVENTS:
        raise ValueError(f"unknown event {event!r}; expected one of {EVENTS}")
    if event == "pull_request":
        return _selected_checks(products, changes, version_only, root, pull_request=True, base=base)
    return main_checks(
        products, changes, version_only, root, keys_changed, base=base, cache_only=event == "main" and queue_passed
    )


def _selected_checks(
    products: Sequence[str],
    changes: Sequence[str] | None,
    version_only: Collection[str],
    root: Path,
    *,
    pull_request: bool,
    base: str | None,
) -> Plan:
    python = changes_python(changes)
    if changes is not None:
        changes = [
            p
            for p in changes
            if p not in NO_BUILD_INPUTS
            and not AGENT_FILES.match(p)
            and not (re.fullmatch(r"factory/quality/test_\w+\.py", p) and (root / p).is_file())
        ]
    scoped: dict[str, set[str]] = {}
    for path, compare in (("studio.json", changed_catalogue), (TEST_ALLOWANCE, changed_allowances)):
        if not base or path not in (changes or ()):
            continue
        try:
            scoped[path] = compare(root, base, products)
        except (OSError, subprocess.CalledProcessError, ValueError, KeyError) as error:
            print(f"Checking all inputs because {path} cannot be compared: {error}", file=sys.stderr)
            changes = None
            break
    python = python or changes is None
    paths = set(changes or [])
    full = changes is None or any(p.startswith((*NATIVE_WORKFLOW, "factory/quality/")) for p in paths)
    windows_toolchain = {p for p in paths if p.startswith("cmake/patches/windows/") or p == "cmake/windows-release.ps1"}
    windows_editor_tests = {p for p in paths if p.startswith("modules/plugin-host/tests/windows/")}
    linux_toolchain = paths.intersection(LINUX_TOOLCHAIN)
    linux_only_modules = paths.intersection(LINUX_ONLY_MODULE_SOURCES)
    linux_apt = {p for p in paths if p.startswith(LINUX_APT)}
    macos_toolchain = {p for p in paths if p.startswith(MACOS_TOOLCHAIN)}
    ios_only = {p for p in paths if p.startswith(IOS_ONLY)}
    macos_only_modules = paths.intersection(MACOS_ONLY_MODULE_SOURCES)
    format_settings = paths.intersection(FORMAT_SETTINGS)
    tidy_settings = paths.intersection(TIDY_SETTINGS)
    cross_platform = paths.difference(
        version_only,
        windows_toolchain,
        windows_editor_tests,
        linux_toolchain,
        linux_only_modules,
        linux_apt,
        macos_toolchain,
        ios_only,
        macos_only_modules,
        format_settings,
        tidy_settings,
    )
    cross_platform.difference_update(scoped)
    direct: set[str] = {p for ps in scoped.values() for p in ps}
    readers = recall_readers(root, paths, products, base)
    native = affected(products, None if changes is None else cross_platform, root, direct | readers)
    realtime_native = affected(products, None if changes is None else cross_platform, root, direct, realtime=True)
    macos_module_consumers = affected(products, macos_only_modules, root) if macos_only_modules else []
    linux_module_consumers = affected(products, linux_only_modules, root) if linux_only_modules else []
    macos = [p for p in products if (p in native or p in macos_module_consumers) and p != "livecut-redux"]
    if any(p.startswith(MACOS_WORKFLOW) for p in paths) or macos_toolchain:
        macos = [p for p in products if p != "livecut-redux"]
    windows_products = set(products if windows_toolchain else native)
    windows = [p for p in products if p in windows_products and p != "livecut-redux"]
    if pull_request and not windows_toolchain:
        own = affected(products, [p for p in cross_platform if p.startswith("products/")], root, direct)
        windows = pr_products(windows, own)
    # A full Torus Glide build already includes the shared target.
    windows_editor_only = (
        bool(windows_editor_tests or "torus-glide" in windows_products) and "torus-glide" not in windows
    )
    if windows_editor_only:
        windows = [p for p in products if p in windows or p == "torus-glide"]
    # The Ubuntu job alone installs the Linux package list, runs under the headless window manager and runs clang-tidy.
    ubuntu = (
        list(products)
        if linux_toolchain or linux_apt or tidy_settings
        else [p for p in products if p in native or p in linux_module_consumers]
    )
    realtime = list(products) if linux_apt else realtime_native
    jobs = ["ubuntu"] if ubuntu else []
    if (
        native
        or windows_editor_tests
        or format_settings
        or linux_apt
        or any(p.startswith(FORMATTED) and Path(p).suffix in TRANSLATIONS | HEADERS for p in paths)
    ):
        jobs.append("format")
    if python:
        jobs.append("python")
    if realtime:
        jobs.append("realtime")
    shared_tests = {p for p in cross_platform if SHARED_TESTS.match(p)}
    modules_changed = (
        full
        or any(modules_job_source(p) for p in cross_platform - shared_tests)
        or any(names_shared_test(cmake_text(root / "modules" / "CMakeLists.txt"), p, "") for p in shared_tests)
    )
    if modules_changed or linux_apt:
        jobs.append("modules")
    if modules_changed or "cmake/windows-release.ps1" in paths:
        jobs.append("windows-modules")
    if windows:
        jobs.append("windows")
    livecut_macos = "livecut-redux" in native or (
        not pull_request and bool(macos_toolchain or "livecut-redux" in macos_module_consumers)
    )
    if pull_request:
        macos = []
    if macos:
        jobs.append("macos")
    # livecut.yml is the cheapest job that fetches pluginval and clap-validator through their scripts on macOS and
    # Windows.
    livecut_all_platforms = livecut_macos or bool(
        paths.intersection(
            {".github/workflows/livecut.yml", "factory/release/pluginval.sh", "factory/release/clap-validator.sh"}
        )
    )
    livecut = livecut_all_platforms or "livecut-redux" in windows_products
    livecut_windows_only = livecut and (pull_request or not livecut_all_platforms)
    if livecut:
        jobs.append("livecut")
    if full or linux_apt or any(p.startswith((STAGE_APP, ".github/workflows/stage-app.yml")) for p in paths):
        jobs.append("stage-app")
    # The website job installs Playwright's Ubuntu packages through apt-install.sh (web/scripts/playwright-deps.sh).
    sources = json.loads((ROOT / "web/lib/native-sources.json").read_text())
    website_sources = {*sources["lessonEngines"].values(), *sources["testMacros"]}
    quoted = "".join((ROOT / path).read_text() for path in QUOTING_LESSONS)
    if (
        full
        or linux_apt
        or "studio.json" in paths
        or any(
            p.startswith(("web/", "design/studio/"))
            or p in website_sources
            or (p.startswith(("modules/", "products/")) and p in quoted)
            or "/press/screenshots/" in p
            or p == ".github/workflows/website.yml"
            or WEBSITE_INPUTS.match(p)
            for p in paths
        )
    ):
        jobs.append("website")
    research_gain = full or any(p.startswith(RESEARCH_GAIN_SOURCES) for p in cross_platform)
    if (
        full
        or research_gain
        or linux_apt
        or "studio.json" in paths
        or any(
            p.startswith(("factory/", "design/studio/", ".github/workflows/"))
            or "/docs/releases/" in p
            or RELEASED_NAME_INPUTS.match(p)
            or FILM_HOST_INPUTS.match(p)
            or (
                p.startswith("products/")
                and (p.endswith("/CMakeLists.txt") or (p.endswith("/LICENSE") and len(Path(p).parts) == 3))
            )
            or p == "THIRD-PARTY-NOTICES.txt"
            # test_live_layouts.py holds its table of excluded controls to the parameters.
            or p == "docs/Host-Automation.md"
            for p in paths
        )
        or any(showcase_source(p) for p in cross_platform - shared_tests)
    ):
        jobs.append("factory")
    platform_ci = changes is None or any(p.startswith(PLATFORM_CI_INPUTS) for p in paths)
    windows_skip_tests = False
    livecut_build_only = False
    if pull_request and not platform_ci:
        cpp_paths = {p for p in cross_platform if changes_cpp([p])}
        cpp_direct = scoped.get("studio.json", set())
        if cpp_paths or cpp_direct:
            # C++ pull requests compile only the products whose C++ changed (plus PR_SAMPLE for shared C++, and the
            # modules suite when touched) on Windows without running ctest or plug-in validators, catching
            # MSVC-STL/Clang incompatibilities before the merge queue.
            cpp_native = set(affected(products, cpp_paths, root, cpp_direct))
            cpp_own = affected(products, [p for p in cpp_paths if p.startswith("products/")], root, cpp_direct)
            windows = pr_products([p for p in products if p in cpp_native and p != "livecut-redux"], cpp_own)
            windows_editor_only = "torus-glide" in cpp_native and "torus-glide" not in windows
            if windows_editor_only:
                windows = [p for p in products if p in windows or p == "torus-glide"]
            livecut_cpp = "livecut-redux" in cpp_native
            livecut_windows_only = livecut_cpp
            livecut_build_only = livecut_cpp
            macos = []
            realtime = []
            kept = set(jobs) - {"realtime", "macos", "windows", "livecut"}
            if windows:
                kept.add("windows")
            if livecut_cpp:
                kept.add("livecut")
            jobs = [job for job in JOB_ORDER if job in kept]
            windows_skip_tests = "windows" in kept or "windows-modules" in kept
        else:
            macos = windows = realtime = []
            windows_editor_only = livecut_windows_only = False
            jobs = [job for job in jobs if job not in PLATFORM_JOBS]
    return with_batches(
        {
            "products": ubuntu,
            "realtime": realtime,
            "macos": macos,
            "windows": windows,
            "windows_editor_only": windows_editor_only,
            "windows_skip_tests": windows_skip_tests,
            "cache_only": False,
            "livecut_windows_only": livecut_windows_only,
            "livecut_build_only": livecut_build_only,
            "research_gain": research_gain,
            "jobs": jobs,
        },
        PULL_REQUEST_BATCH if pull_request else BATCH,
    )


# Inputs that set a saved CI cache's key or contents, and the jobs that save those caches. Pull requests restore caches
# from main but never from each other, so main's build also reruns every job whose cache its range left stale.
EVERY_NATIVE_CACHE = ("ubuntu", "realtime", "modules", "windows-modules", "windows", "macos", "livecut", "factory")
WINDOWS_CACHES = ("windows-modules", "windows", "livecut-windows")
CACHE_INPUTS = {
    "cmake/CPM.cmake": EVERY_NATIVE_CACHE,
    "cmake/StudioDependencies.cmake": EVERY_NATIVE_CACHE,
    "cmake/StudioHelpers.cmake": EVERY_NATIVE_CACHE,
    "cmake/StudioProject.cmake": EVERY_NATIVE_CACHE,
    "cmake/native-presets.json": EVERY_NATIVE_CACHE,
    "cmake/realtime/library_inline.h": ("realtime",),
    "cmake/ubuntu-26.04-packages.txt": ("ubuntu",),
    # The Ubuntu packages' cache key hashes the script, and the action spells the key.
    "cmake/apt-install.sh": ("ubuntu", "realtime", "modules"),
    ".github/actions/apt-packages/action.yml": ("ubuntu", "realtime", "modules"),
    "cmake/macos-build-tools.sh": ("macos", "livecut"),
    "cmake/windows-release.ps1": WINDOWS_CACHES,
    "web/package-lock.json": ("website",),
    # Workflow and action files count only when a changed line touches a cache key, pinned tool version, compiler or
    # ccache setting.
    ".github/workflows/native.yml": ("ubuntu", "realtime", "modules", "windows-modules", "windows"),
    ".github/actions/ubuntu-product/action.yml": ("ubuntu",),
    ".github/actions/realtime-product/action.yml": ("realtime",),
    ".github/actions/windows-product/action.yml": ("windows",),
    ".github/workflows/macos-product.yml": ("macos",),
    ".github/actions/macos-plugin/action.yml": ("macos",),
    ".github/workflows/livecut.yml": ("livecut",),
    ".github/workflows/factory.yml": ("factory",),
    ".github/workflows/website.yml": ("website",),
}
CACHE_KEY_LINE = re.compile(r"(?i:cache)|\bkey:|restore-keys:|\b[A-Z0-9_]+_(?:VERSION|TAG|COMMIT):|^\s*(?:CC|CXX):")
# Comments, and the actions a step uses: a cache is versioned by its paths and compression, not by the version of
# actions/cache that saved it, so bumping an action (or a comment that mentions a cache) leaves every key as it was.
NOT_A_CACHE_KEY = re.compile(r"^\s*(?:#|(?:-\s+)?uses:\s)")


def changes_cache_key(line: str) -> bool:
    return not NOT_A_CACHE_KEY.match(line) and CACHE_KEY_LINE.search(line) is not None


def cache_keys_changed(base: str, path: str, head: str = "HEAD") -> bool:
    diff = subprocess.check_output(["git", "diff", "--no-renames", "-U0", base, head, "--", path], cwd=ROOT, text=True)
    return any(
        line.startswith(("+", "-")) and not line.startswith(("+++", "---")) and changes_cache_key(line[1:])
        for line in diff.splitlines()
    )


def refresh_checks(
    products: Sequence[str],
    changes: Sequence[str] | None,
    keys_changed: Callable[[str], bool] = lambda path: True,
) -> Plan:
    """The jobs whose saved caches a change to main made stale. Unknown changes refresh them all."""
    if changes is None:
        stale = {*EVERY_NATIVE_CACHE, "website"}
    else:
        stale = set()
        for p in changes:
            if p.startswith((".github/workflows/", ".github/actions/")) and not keys_changed(p):
                continue
            if p.startswith(IOS_ONLY):
                continue
            if p.startswith("cmake/patches/windows/"):
                stale.update(("windows", "livecut-windows"))
            elif p.startswith("cmake/patches/macos/"):
                stale.update(("macos", "livecut"))  # only the macOS CPM keys hash the macOS patches
            elif p.startswith("cmake/patches/"):
                stale.update(EVERY_NATIVE_CACHE)
            else:
                stale.update(CACHE_INPUTS.get(p, ()))
    plugins = [p for p in products if p != "livecut-redux"]
    livecut_windows_only = "livecut-windows" in stale and "livecut" not in stale
    if livecut_windows_only:
        stale.add("livecut")
    order = ("ubuntu", "realtime", "modules", "windows-modules", "windows", "macos", "livecut", "website", "factory")
    return with_batches(
        {
            "products": list(products) if "ubuntu" in stale else [],
            "realtime": list(products) if "realtime" in stale else [],
            "macos": plugins if "macos" in stale else [],
            "windows": plugins if "windows" in stale else [],
            "windows_editor_only": False,
            "windows_skip_tests": False,
            "cache_only": False,
            "livecut_windows_only": livecut_windows_only,
            "livecut_build_only": False,
            "research_gain": False,
            "jobs": [job for job in order if job in stale],
        }
    )


# Jobs that only check: main's build saves nothing from them unless refresh_checks finds their cache stale.
CHECKS_WITHOUT_A_CACHE = frozenset({"format", "python", "stage-app", "website"})


def queue_heads() -> set[str]:
    """The head commit of each recent green merge-queue run. None while main's newest finished build is red, which must
    pass whole before main counts as green, and none when GitHub does not answer: main then tests everything."""

    def runs(*query: str) -> list[str]:
        command = ["gh", "run", "list", "--workflow", "native.yml", *query]
        return subprocess.run(command, cwd=ROOT, check=True, capture_output=True, text=True).stdout.split()

    try:
        newest = runs(
            "--branch", "main", "--status", "completed", "--limit", "1", "--json", "conclusion", "-q", ".[].conclusion"
        )
        if newest != ["success"]:
            return set()
        green = ("--event", "merge_group", "--status", "success", "--limit", "200")
        return set(runs(*green, "--json", "headSha", "-q", ".[].headSha"))
    except (OSError, subprocess.CalledProcessError) as error:
        print(f"Testing everything because the merge queue's runs cannot be read: {error}", file=sys.stderr)
        return set()


def passed_by_queue(base: str | None, green: Collection[str], cwd: Path = ROOT) -> bool:
    """Whether the merge queue passed every commit since `base`. The queue plans a candidate as main_checks does, leaves
    out only what a pull request's run passed on that very tree (without_passed_lanes), and main then moves to that
    very commit, so the head of a green queue run (`green`) is a tree main need not test again. No base, no commits or
    one commit without a green run answers no."""
    if not base:
        return False
    found = subprocess.run(["git", "rev-list", f"{base}..HEAD"], cwd=cwd, check=False, capture_output=True, text=True)
    commits = found.stdout.split()
    return found.returncode == 0 and bool(commits) and set(commits) <= set(green)


GATE = "Studio PR checks"
# The lanes a queue run may leave to the pull request's own run, and what each calls its jobs: these run the same steps,
# at the same depth, for both. Windows, macOS and Livecut sample or skip their tests for a pull request, and the factory
# job compiles the gain study for one only when the change reaches it.
REUSABLE_LANES = {
    "ubuntu": "Ubuntu x64",
    "format": "format",
    "python": "Python checks",
    "realtime": "RealtimeSanitizer",
    "modules": "Shared C++ modules",
    "stage-app": "stage-app",
    "website": "website",
}
# The runner image, Ubuntu's packages and the releases that the Python and website tests read all move on, so an older
# pass says less about now.
REUSE_WITHIN = datetime.timedelta(hours=3)
# The most of a pull request's events that GitHub gives at once.
EVENTS_READ = 100


def record_name(base: str | None, cwd: Path = ROOT) -> str:
    """What a pull request's run calls the artifact that says which tree it tests, and against which commit: GitHub's
    API gives such a run the pull request's head, never the merge it checked out. The same tree on the same base is the
    same change, so both runs select, lint and format-check the same lines."""
    tree = subprocess.check_output(["git", "rev-parse", "HEAD^{tree}"], cwd=cwd, text=True).strip()
    return f"studio-tree-{tree}-{base}"


def passed_by_pull_request(record: str) -> PassedRun | None:
    """The green run that left `record`, the queue candidate's tree and base, for the queued pull request.
    None, which tests everything, when GitHub does not answer or the newest such run leaves any doubt. An earlier
    commit's run is in doubt: it followed that commit's own workflow, which could name any tree. So is one against
    another base, which followed that branch's workflow, and one that could read a cache only an earlier commit's
    workflow can have saved. So is a run that someone re-ran: a check may have failed on this tree before it passed."""
    try:
        repo = os.environ["GITHUB_REPOSITORY"]
        queued = re.fullmatch(r"refs/heads/gh-readonly-queue/main/pr-(\d+)-\w+", os.environ["GITHUB_REF"])
        if not queued:
            raise ValueError(f"{os.environ['GITHUB_REF']} is not a pull request's place in main's queue")
        number = int(queued[1])

        def read(path: str, *options: str) -> dict:
            command = ["gh", "api", f"repos/{repo}/{path}", *options]
            answer = subprocess.run(command, cwd=ROOT, check=True, capture_output=True, text=True, timeout=60)
            return json.loads(answer.stdout)

        records = read(f"actions/artifacts?name={record}")["artifacts"]
        if not records:
            raise ValueError("no pull request's run tested this tree on this base")
        run = read(f"actions/runs/{max(records, key=lambda found: found['id'])['workflow_run']['id']}")
        listed = read(f"actions/runs/{run['id']}/jobs?per_page=100")
        jobs = [
            JobResult(
                job["name"],
                job["conclusion"],
                frozenset(step["name"] for step in job["steps"] if step["conclusion"] == "success"),
            )
            for job in listed["jobs"]
        ]
        history = read(f"issues/{number}/events?per_page={EVENTS_READ}", "--jq", "{events: [.[].event]}")["events"]
        caches = read(f"actions/caches?ref=refs/pull/{number}/merge")["total_count"]
        # Every one the run's branch ever had, closed ones too: the run says only which are open now.
        branch = urllib.parse.quote(f"{repo.split('/')[0]}:{run['head_branch']}", safe="")
        ever = read(f"pulls?state=all&head={branch}", "--jq", "{pulls: [.[] | [.number, .base.ref]]}")["pulls"]
        # GitHub lists each open pull request with the head it has now, not the one the run tested.
        heads = {(pr["number"], pr["head"]["sha"]) for pr in run["pull_requests"]}
        created = datetime.datetime.fromisoformat(run["created_at"].replace("Z", "+00:00"))
        age = datetime.datetime.now(datetime.timezone.utc) - created
        for trusted, doubt in (
            (run["event"] == "pull_request", "is not a pull request's"),
            (run["path"] == ".github/workflows/native.yml", "is another workflow's"),
            (run["head_repository"]["full_name"] == repo, "comes from a fork"),
            ((number, run["head_sha"]) in heads, "did not test the queued pull request's last commit"),
            (ever == [[number, "main"]], "may have tested another pull request of its branch"),
            (
                len(history) < EVENTS_READ and not any("base" in event for event in history),
                "may be from before the pull request's base changed",
            ),
            (caches == 0, "could read a cache its own pull request saved"),
            (run["run_attempt"] == 1, "was run again"),
            (age < REUSE_WITHIN, f"is over {REUSE_WITHIN} old"),
            (listed["total_count"] == len(jobs), "has more jobs than were read"),
            ((GATE, "success") in [(job.name, job.conclusion) for job in jobs], f"has not passed {GATE}"),
        ):
            if not trusted:
                raise ValueError(f"{run['html_url']} {doubt}")
        return PassedRun(run["html_url"], jobs)
    except (OSError, subprocess.SubprocessError, ValueError, LookupError, TypeError, AttributeError) as error:
        print(f"Testing everything because no earlier run can stand in: {error!r}", file=sys.stderr)
        return None


def passed_lanes(plan: Plan, jobs: Sequence[JobResult]) -> list[str]:
    """The lanes of `plan` that `jobs`, an earlier run's of the same tree, passed whole: every job of the lane
    succeeded and, in a lane of products, so did the step of each product the plan asks for."""

    def passed(lane: str, name: str) -> bool:
        ran = [job for job in jobs if job.name == name or job.name.startswith((f"{name} (", f"{name} / "))]
        steps = {step for job in ran for step in job.passed_steps}
        products = {"ubuntu": plan["products"], "realtime": plan["realtime"]}.get(lane, [])
        return {job.conclusion for job in ran} == {"success"} and all(f"{p} · {name}" in steps for p in products)

    return [lane for lane in plan["jobs"] if lane in REUSABLE_LANES and passed(lane, REUSABLE_LANES[lane])]


def without_passed_lanes(plan: Plan, record: str) -> Plan:
    """The queue's `plan` less the lanes that the pull request's own run passed on the candidate's very tree."""
    run = passed_by_pull_request(record)
    lanes = passed_lanes(plan, run.jobs) if run else []
    if not run or not lanes:
        return plan
    note = f"Not run again, because {run.url} passed them on this tree: {', '.join(lanes)}."
    print(note, file=sys.stderr)
    with open(os.environ.get("GITHUB_STEP_SUMMARY", os.devnull), "a", encoding="utf-8") as summary:
        summary.write(note + "\n")
    return {**plan, "jobs": [job for job in plan["jobs"] if job not in lanes]}


def main_checks(
    products: Sequence[str],
    changes: Sequence[str] | None,
    version_only: Collection[str] = (),
    root: Path = ROOT,
    keys_changed: Callable[[str], bool] = lambda path: True,
    *,
    base: str | None = None,
    cache_only: bool = False,
) -> Plan:
    """Plan main's build: every product the change selects, on every platform and with its tests, and every job whose
    saved cache it made stale. `cache_only` still builds them all, for the caches only main can save, and leaves out
    the tests, lint and validators."""
    built = _selected_checks(products, changes, version_only, root, pull_request=False, base=base)
    fresh = refresh_checks(products, changes, keys_changed)

    def union(key: ProductListKey) -> list[str]:
        return [p for p in products if p in built[key] or p in fresh[key]]

    jobs = [
        job
        for job in JOB_ORDER
        if job in fresh["jobs"] or (job in built["jobs"] and not (cache_only and job in CHECKS_WITHOUT_A_CACHE))
    ]
    windows = union("windows")
    livecut_macos = any("livecut" in plan["jobs"] and not plan["livecut_windows_only"] for plan in (built, fresh))
    return with_batches(
        {
            "products": union("products"),
            "realtime": union("realtime"),
            "macos": union("macos"),
            "windows": windows,
            "windows_editor_only": built["windows_editor_only"] and "torus-glide" not in fresh["windows"],
            "windows_skip_tests": cache_only,
            "cache_only": cache_only,
            "livecut_windows_only": "livecut" in jobs and not livecut_macos,
            "livecut_build_only": False,
            "research_gain": built["research_gain"],
            "jobs": jobs,
        }
    )


# What every check reads beyond the units' own files: clang-tidy's settings, the Ubuntu packages that pin the system
# headers, and native.yml and the Ubuntu action, which name the clang and clang-tidy that compile and check every unit.
LINT_SETTINGS = TIDY_SETTINGS | {
    "cmake/ubuntu-26.04-packages.txt",
    ".github/workflows/native.yml",
    ".github/actions/ubuntu-product/action.yml",
}
# Files that set how a translation unit compiles (its flags, definitions and generated headers) or how clang-tidy runs,
# not what it includes.
COMPILE_SETTINGS = re.compile(
    r"(?:^|/)(?:CMakeLists\.txt|CMakePresets\.json|[^/]+\.cmake|[^/]+\.in)$|"
    r"^cmake/native(?:-test)?-presets\.json$"
)


def lint_inputs(
    product: str,
    sources: set[str],
    changes: Sequence[str] | None,
    depends: Mapping[str, Collection[str]] | None = None,
) -> set[str]:
    """The studio translation units clang-tidy checks for `changes` (None: unknown, so all of them). `depends` maps a
    unit to the repository files its last compilation read, from Ninja's deps log: a unit is checked when it or one of
    those changed. A unit `depends` does not cover is checked when any header the product reads changed."""
    if changes is None or LINT_SETTINGS.intersection(changes):
        return sources
    relevant = [p for p in changes if affected([product], [p])]
    if any(COMPILE_SETTINGS.search(p) for p in relevant):
        return sources
    changed = set(changes)
    header_changed = any(Path(p).suffix in HEADERS | {".inc"} or VENDOR.intersection(Path(p).parts) for p in relevant)
    depends = depends or {}
    return {
        s for s in sources if s in changed or (changed.intersection(depends[s]) if s in depends else header_changed)
    }


def build_depends(
    build: str | Path,
    outputs: Mapping[str, Iterable[str]],
    root: Path = ROOT,
    ninja: str | None = None,
) -> dict[str, set[str]] | None:
    """{translation unit: the repository files its last compilation read} from the Ninja deps log of `build`, for the
    units whose object files `outputs` maps them to. None when Ninja cannot list it."""
    ninja = ninja or cmake_cache_value(build, "CMAKE_MAKE_PROGRAM") or "ninja"
    try:
        listing = subprocess.run([ninja, "-C", str(build), "-t", "deps"], capture_output=True, text=True, check=True)
    except (OSError, subprocess.CalledProcessError):
        return None
    base, top = os.path.realpath(build), os.path.realpath(root) + os.sep
    read: dict[str, set[str]] = {}
    current: set[str] | None = None
    for line in listing.stdout.splitlines():
        if not line.strip():
            continue
        if not line[0].isspace():
            current = read.setdefault(os.path.normpath(os.path.join(base, line.split(": #deps", 1)[0])), set())
        elif current is not None:
            path = os.path.normpath(os.path.join(base, line.strip()))
            if path.startswith(top):
                current.add(path[len(top) :].replace(os.sep, "/"))
    return {
        source: set().union(*(read[o] for o in objects))
        for source, objects in outputs.items()
        if all(o in read for o in objects)
    }


def cmake_cache_value(build: str | Path, name: str) -> str | None:
    cache = Path(build) / "CMakeCache.txt"
    if cache.is_file():
        for line in cache.read_text(errors="replace").splitlines():
            if line.startswith(f"{name}:"):
                return line.partition("=")[2] or None
    return None


def commit_exists(ref: str | None, cwd: Path = ROOT) -> bool:
    if not ref or set(ref) == {"0"}:
        return False
    return (
        subprocess.run(
            ["git", "cat-file", "-e", f"{ref}^{{commit}}"],
            cwd=cwd,
            check=False,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        ).returncode
        == 0
    )


def changed_files(base: str | None) -> list[str] | None:
    if not commit_exists(base):
        return None
    assert base is not None
    output = subprocess.check_output(["git", "diff", "--no-renames", "--name-only", "-z", base, "HEAD"], cwd=ROOT)
    return [os.fsdecode(p) for p in output.split(b"\0") if p]


PROJECT_VERSION = re.compile(rb"^(project\(\w+[ \t]+VERSION[ \t]+)\d+\.\d+\.\d+(?=[ \t])", re.I | re.M)


def only_project_version_changed(before: bytes, after: bytes) -> bool:
    if before == after:
        return False
    old, old_count = PROJECT_VERSION.subn(rb"\1", before)
    new, new_count = PROJECT_VERSION.subn(rb"\1", after)
    return old_count == new_count == 1 and old == new


def version_only_projects(
    products: Sequence[str],
    changes: Sequence[str] | None,
    base: str | None,
    head: str = "HEAD",
) -> set[str]:
    candidates = set(changes or ()).intersection(f"products/{slug}/CMakeLists.txt" for slug in products)
    if not candidates or base is None:
        return set()
    # New, deleted, renamed and type-changed project files need normal native builds.
    modified = subprocess.check_output(
        ["git", "diff", "--no-renames", "--diff-filter=M", "--name-only", "-z", base, head, "--", *sorted(candidates)],
        cwd=ROOT,
    )

    def blob(ref: str, path: str) -> bytes:
        return subprocess.check_output(["git", "cat-file", "blob", f"{ref}:{path}"], cwd=ROOT)

    paths = (os.fsdecode(name) for name in modified.split(b"\0") if name)
    return {path for path in paths if only_project_version_changed(blob(base, path), blob(head, path))}


def studio_commands(root: Path, product: str, build: Path) -> Iterator[tuple[str, str, dict[str, object]]]:
    root = root.resolve()
    raw: object = json.loads((build / "compile_commands.json").read_text())
    if not isinstance(raw, list):
        return
    for command in raw:
        if not isinstance(command, dict):
            continue
        entry: dict[str, object] = {str(k): v for k, v in command.items()}
        directory = entry.get("directory")
        file_name = entry.get("file")
        if not isinstance(directory, str) or not isinstance(file_name, str):
            continue
        absolute = str(os.path.abspath(os.path.join(directory, file_name)))
        path = Path(absolute).resolve()
        if not path.is_relative_to(root):
            continue
        relative = path.relative_to(root)
        if (relative.parts[:2] == ("products", product) or relative.parts[:1] == ("modules",)) and (
            path.suffix in TRANSLATIONS and not VENDOR.intersection(relative.parts)
        ):
            yield relative.as_posix(), absolute, entry


def editor_commands(
    root: Path,
    products: Sequence[str],
    skip_missing: bool = False,
    *,
    preset: str = "dev",
) -> tuple[list[dict[str, object]], list[str]]:
    commands: dict[str, dict[str, object]] = {}
    indexed: list[str] = []
    for product in products:
        build = root / "products" / product / "build" / preset
        db = build / "compile_commands.json"
        if skip_missing and not db.exists():
            continue
        found = False
        for path, _, command in studio_commands(root, product, build):
            commands.setdefault(path, command)
            found = True
        if found:
            indexed.append(product)
    if not commands:
        raise ValueError("No studio source files in the selected compilation databases")
    return list(commands.values()), indexed


SHARED_LINT_TARGETS = frozenset({"hba_studio_kit", "hba_visage_ui", "hba_clap_probe"})
# The plug-in host's units that every product building the plug-in modules compiles in its own targets, from the same
# text (same_text), so one product's check reads them for all. A file only some products compile is never listed: the
# shared product may not be one of them, and nobody would check it.
RECALL_TESTS = "modules/plugin-host/tests/RecallTests.cpp"
SHARED_LINT_UNITS = frozenset(
    {
        "modules/plugin-host/src/midi_expression.cpp",
        "modules/plugin-host/src/system_trash.cpp",
        "modules/plugin-host/testing/src/x11_errors.cpp",
        "modules/plugin-host/testing/vst3_probe.cpp",
        "modules/plugin-host/tests/AboutTests.cpp",
        "modules/plugin-host/tests/EditorDialogTests.cpp",
        "modules/plugin-host/tests/EditorMenuTests.cpp",
        "modules/plugin-host/tests/HostFormatTests.cpp",
        "modules/plugin-host/tests/MidiLearnTests.cpp",
        "modules/plugin-host/tests/ModelEditTests.cpp",
        "modules/plugin-host/tests/ProgramListTests.cpp",
        RECALL_TESTS,
        "modules/plugin-host/tests/RenderTests.cpp",
        "modules/plugin-host/tests/StereoAnalysisTests.cpp",
        "modules/plugin-host/tests/UndoTests.cpp",
    }
)
# What a product's build folder holds that is the same in every product's: the dependencies' and shared modules' own
# generated headers, and the studio mark.
NEUTRAL_OUTPUT = re.compile(
    r"^products/[^/]+/build/(?:[^/]+/)+?(?:_deps|studio-[\w-]+|juce_binarydata_hba_studio_art)/"
)


def compiling_targets(objects: Iterable[str]) -> set[str | None]:
    """The CMake targets that compile a unit into `objects`, its compile_commands.json outputs (None for one outside a
    target's CMakeFiles folder)."""
    return {
        str(match.group(1)) if (match := re.search(r"/CMakeFiles/([^/]+)\.dir/", "/" + obj)) else None
        for obj in objects
    }


def checked_elsewhere(
    product: str,
    units: Iterable[str],
    shared: str | None,
    outputs: Mapping[str, Iterable[str]] | None = None,
    depends: Mapping[str, Iterable[str]] | None = None,
    changes: Sequence[str] | None = None,
    root: Path = ROOT,
) -> set[str]:
    """The units of `units` that the run's shared lint product checks instead of `product`: those every object file of
    which a SHARED_LINT_TARGETS target compiles, and the SHARED_LINT_UNITS that `shared` compiles too, when their last
    compilation (`depends`, build_depends) read no file of `product`'s own. A unit with no recorded outputs or
    dependencies stays `product`'s, and so do the SHARED_LINT_UNITS when `changes` holds its own compile settings, whose
    definitions reach them there and which `shared`'s check does not read."""
    if not shared or shared == product:
        return set()
    empty: dict[str, Iterable[str]] = {}
    output_map = outputs if outputs is not None else empty
    depend_map = depends if depends is not None else empty
    alike = shared_lint_units(product, root) & shared_lint_units(shared, root)
    if any(path.startswith(f"products/{product}/") and COMPILE_SETTINGS.search(path) for path in changes or ()):
        alike = frozenset()

    def shared_compile(unit: str) -> bool:
        targets = compiling_targets(output_map.get(unit, ()))
        return (
            bool(targets)
            and (targets <= SHARED_LINT_TARGETS or unit in alike)
            and unit in depend_map
            and not any(
                path.startswith(f"products/{product}/") and not NEUTRAL_OUTPUT.match(path) for path in depend_map[unit]
            )
        )

    return {unit for unit in units if shared_compile(unit)}


def preprocessed(command: Mapping[str, object]) -> str:
    """What the compiler reads for one compile_commands.json entry once every include and macro is expanded."""
    arguments = shlex.split(str(command["command"]))
    if Path(arguments[0]).name == "ccache":
        del arguments[0]
    output = arguments.index("-o")
    del arguments[output : output + 2]
    arguments.remove("-c")
    return subprocess.run(
        [*arguments, "-E", "-P", "-w"], cwd=str(command["directory"]), check=True, capture_output=True, text=True
    ).stdout


def same_text(product: str, commands: Mapping[str, Sequence[Mapping[str, object]]], folder: Path) -> None:
    """Hold every product this runner builds to one text for each of `commands`' units: the first product writes it to
    `folder` and each after it must preprocess the same. It is what lets one product's check stand for the others', and
    ccache hand one object to them all."""
    folder.mkdir(parents=True, exist_ok=True)

    def check(unit: str) -> str | None:
        kept = folder / f"{unit.replace('/', '-')}.txt"
        for text in sorted({preprocessed(command) for command in commands[unit]}):
            if not kept.is_file():
                kept.write_text(f"{product}\n{text}", encoding="utf-8")
                continue
            first, _, expected = kept.read_text(encoding="utf-8").partition("\n")
            if text != expected:
                here, there = next(
                    pair
                    for pair in itertools.zip_longest(text.splitlines(), expected.splitlines())
                    if pair[0] != pair[1]
                )
                return f"{unit}\n  {product}: {(here or '').strip()[:200]}\n  {first}: {(there or '').strip()[:200]}"
        return None

    with ThreadPoolExecutor(max_workers=os.cpu_count()) as pool:
        apart = [difference for difference in pool.map(check, sorted(commands)) if difference]
    if apart:
        raise SystemExit(
            "These shared units compile differently in two products, so each product compiles its own and one's "
            "clang-tidy check no longer stands for the other's. Declare the value and define it in one product-owned "
            "file, as studio/Product.h does, or take the unit out of native.SHARED_LINT_UNITS:\n" + "\n".join(apart)
        )


def lint(
    product: str,
    build: Path,
    changes: Sequence[str] | None,
    runner: str,
    tidy: str,
    shared: str | None = None,
    text_folder: Path | None = None,
) -> None:
    paths: dict[str, set[str]] = {}
    outputs: dict[str, set[str]] = {}
    alike: dict[str, list[Mapping[str, object]]] = {}
    shared_units = shared_lint_units(product)
    for path, absolute, command in studio_commands(ROOT, product, build):
        paths.setdefault(path, set()).add(absolute)
        if path in shared_units:
            alike.setdefault(path, []).append(command)
        output_name = command.get("output")
        directory_name = command.get("directory")
        if isinstance(output_name, str) and isinstance(directory_name, str):
            directory = os.path.realpath(directory_name)
            outputs.setdefault(path, set()).add(os.path.normpath(os.path.join(directory, output_name)))
    if not paths:
        raise SystemExit(f"No studio translation units in {build} for {product}")
    depends = build_depends(build, outputs)
    elsewhere = checked_elsewhere(product, set(paths), shared, outputs, depends, changes)
    if text_folder:
        due = lint_inputs(product, set(alike), changes, depends)
        same_text(product, {unit: alike[unit] for unit in due}, text_folder)
    selected = sorted(lint_inputs(product, set(paths) - elsewhere, changes, depends))
    print(
        f"{product}: checking {len(selected)} of {len(paths)} studio translation units"
        + ("" if changes is None else " (the change's, and those that read a changed file)")
        + (f"; {shared}'s check reads the shared modules' other {len(elsewhere)}" if elsewhere else ""),
        flush=True,
    )
    if selected:
        pattern = "^(?:" + "|".join(re.escape(alias) for path in selected for alias in sorted(paths[path])) + ")$"
        subprocess.run(
            [sys.executable, runner, "-clang-tidy-binary", tidy, "-p", str(build), "-quiet", "-source-filter", pattern],
            check=True,
        )


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    plan = actions.add_parser("plan")
    plan.add_argument("--base")
    plan.add_argument(
        "--event",
        choices=EVENTS,
        required=True,
        help="pull requests run focused checks; the merge queue and main run the full plan",
    )
    plan.add_argument(
        "--trust-queue",
        action="store_true",
        help="with --event main: only refresh main's caches when the merge queue passed every commit since --base",
    )
    plan.add_argument(
        "--trust-pull-request",
        action="store_true",
        help="with --event merge_group: leave out the Linux lanes the pull request's own run passed on this very tree",
    )
    number = actions.add_parser("places", help="number a batch's products as step outputs for its lane's steps")
    number.add_argument("lane", choices=tuple(BATCH))
    number.add_argument("products", nargs="*")
    check = actions.add_parser("lint")
    check.add_argument("product")
    check.add_argument("build", type=Path)
    check.add_argument("--base", default=os.environ.get("HBA_QUALITY_BASE"))
    check.add_argument(
        "--shared",
        default=os.environ.get("HBA_LINT_SHARED"),
        help="the run's product that checks the shared modules' units; unset, every product does",
    )
    check.add_argument(
        "--same-text",
        type=Path,
        default=os.environ.get("HBA_SAME_TEXT") or None,
        help="a folder the products of one runner share, to hold their shared units to one preprocessed text",
    )
    check.add_argument("--runner", required=True)
    check.add_argument("--tidy", required=True)
    editor = actions.add_parser("editor", help="index configured builds for clangd")
    editor.add_argument(
        "--preset", choices=("dev", "engine"), default="dev", help="build preset to index (default: dev)"
    )
    editor.add_argument(
        "--available", action="store_true", help="skip products without a database for the selected preset"
    )
    editor.add_argument("products", nargs="*")
    args = parser.parse_args()
    products = list(catalog.products())
    if args.action == "plan":
        changes = changed_files(args.base)
        version_only = version_only_projects(products, changes, args.base)
        result = plan_checks(
            products,
            changes,
            version_only,
            event=args.event,
            base=args.base,
            keys_changed=lambda path: cache_keys_changed(args.base, path),
            queue_passed=args.trust_queue and passed_by_queue(args.base, queue_heads()),
        )
        if args.trust_pull_request:
            result = without_passed_lanes(result, record_name(args.base))
        if args.event == "pull_request":
            print(f"record={record_name(args.base)}")
        for name, value in result.items():
            print(f"{name}={json.dumps(value, separators=(',', ':'))}")
    elif args.action == "places":
        try:
            print("\n".join(places(args.lane, " ".join(args.products))))
        except ValueError as error:
            print(f"::error title={args.lane} batch::{error}")
            sys.exit(1)
    elif args.action == "lint":
        changes = changed_files(args.base)
        lint(args.product, args.build, changes, args.runner, args.tidy, args.shared, args.same_text)
    else:
        selected = args.products or products
        if set(selected) - set(products):
            parser.error("unknown studio product")
        try:
            commands, indexed = editor_commands(ROOT, selected, skip_missing=args.available, preset=args.preset)
        except FileNotFoundError as e:
            parser.exit(
                1,
                f"Missing {e.filename}. Configure that product with cmake --preset {args.preset} (or pass --available).\n",
            )
        except ValueError as e:
            parser.exit(1, f"{e}. Configure at least one product with cmake --preset {args.preset}.\n")
        with tempfile.NamedTemporaryFile(mode="w", dir=ROOT, delete=False) as output:
            json.dump(commands, output)
        os.replace(output.name, ROOT / "compile_commands.json")
        print(f"Indexed {len(commands)} {args.preset} compile commands for {', '.join(indexed)}.")


if __name__ == "__main__":
    main()
