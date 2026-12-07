"""Use the studio catalogue and the actual CMake compilation databases for native tools."""
import argparse
import functools
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SHARED = {"studio.json", ".github/workflows/native.yml", "factory/release/standalone-linux.py"}
# Tool settings that one job alone reads: clang-format's by the format job, and clang-tidy's by the Ubuntu job's
# studio-lint, which then checks every translation unit of every product.
FORMAT_SETTINGS = {".clang-format", ".clang-format-ignore"}
TIDY_SETTINGS = {".clang-tidy"}
# Files no CI build reads: clangd's settings reach only editors, and the CI health report and the repo rules are run
# by hand, by the weekly task or by the plan job's unit tests on every change.
NO_BUILD_INPUTS = {".clangd", "factory/quality/ci_health.py", "factory/quality/test_ci_health.py",
                   "factory/quality/repo_rules.py", "factory/quality/test_repo_rules.py"}
VENDOR = {"third_party", "libs", "build", "_deps", ".cpm-cache"}
TRANSLATIONS = {".c", ".cc", ".cpp", ".cxx", ".m", ".mm"}
HEADERS = {".h", ".hh", ".hpp", ".hxx", ".inl"}
# Trees whose changed C++ lines the format job checks.
FORMATTED = ("products/", "modules/", "research/", "factory/showcase/")
# Shared test sources. Each consumer compiles them by path ("../../modules/<module>/tests/<file>" or the directory that
# holds them), so a change rebuilds only the products whose CMake names it, plus the modules job if modules/CMakeLists.txt
# lists it. Other files there (helper headers) count for any CMake reference into their module's tests/ tree.
SHARED_TESTS = re.compile(r"modules/[^/]+/tests/")
# Linux-only CI inputs: the Ubuntu job's packages and its headless window manager.
LINUX_TOOLCHAIN = {"cmake/ubuntu-26.04-packages.txt", "cmake/with-window-manager.sh"}
# macOS-only CI inputs: the cached ccache copy and the Visage patch StudioDependencies.cmake applies only on Apple.
MACOS_TOOLCHAIN = ("cmake/macos-build-tools.sh", "cmake/patches/macos/")
# What the modules job compiles (modules/CMakeLists.txt), in addition to public module headers and shared tests.
MODULES_JOB_SOURCES = ("modules/dsp/", "modules/core/", "modules/studio-ui/",
                       "modules/visage-ui/src/movement_edit.cpp",
                       "modules/CMakeLists.txt", "cmake/")
# Products whose build compiles another product's code: Ligature's studio voices build these instruments' core and
# engine directories and embed their factory presets (products/ligature/voices/CMakeLists.txt).
BUILDS_FROM = {"ligature": ("torus-glide", "lineage", "datum", "strike-body")}
BORROWED_PARTS = ("core/", "engine/", "presets/")
# Products whose engines factory/showcase/CMakeLists.txt compiles into studio-showcase.
SHOWCASE_PRODUCTS = ("livecut-redux", "tract-form", "pole-field", "cutline", "torus-glide", "strike-body", "prism-vein", "lineage", "diptych")
ENGINE_PARTS = {"livecut-redux": ("src/engine/",)}
SHOWCASE_SOURCES = (
    "modules/core/",
    "modules/dsp/",
    "cmake/",
    *(f"products/{p}/{part}" for p in SHOWCASE_PRODUCTS for part in ENGINE_PARTS.get(p, ("core/", "engine/"))),
)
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
# macOS plugin jobs, longest first (median minutes over 14 days of CI to 3 December 2026; ci_health.py reports drift).
# GitHub starts at most five macOS jobs at a time, so the rest queue: starting the slowest first ends the lane sooner. A
# product missing here starts first, its cost unknown.
MACOS_LONGEST_FIRST = ("continuum", "bench", "valence", "tract-form", "cutline", "lineage", "ligature", "pole-field",
                       "torus-glide", "datum", "strike-body", "prism-vein")
# Every job of every run shares twenty hosted runners, five of them macOS, so a pull request that a shared change sends
# to every product holds the merge queue back. On macOS and Windows such a pull request builds this sample in place of
# the rest (Linux builds every selected product: it alone runs RealtimeSanitizer): Valence, an instrument; Pole Field, an
# effect with a sidechain bus, whose tests hold both shared macOS-only suites (its MacAboutTests.mm and plugin-host's
# MacFileDropTests.mm); and Ligature, the largest editor, which also compiles four other instruments' engines. A change
# that selects only some of these tops the sample up from what it selects, longest first. On macOS the sample runs its
# tests, since it stands in for the products it leaves out; Windows always runs them, and builds Torus Glide's shared
# editor target when the sample leaves Torus Glide out, so it carries plugin-host's Windows editor suite too. Livecut
# Redux is never in it: on a pull request livecut.yml's macOS leg runs for Livecut's own files, livecut.yml or
# pluginval.sh only.
PR_SAMPLE = ("ligature", "valence", "pole-field")
# A pull request that changes more products' own files than this (a catalogue-wide rename) builds the sample alone.
PR_MOST = 4
# Repository files outside web/ that the website's own tests read (web/tests/*.test.mjs and release_manifests.py).
# The Field Guide also quotes Pole Field sources and adaa.h by line (web/tests/guideExcerpts.test.mjs), and each
# plug-in's manual is built from its parameter reference (web/lib/manuals.ts).
WEBSITE_INPUTS = re.compile(
    r"products/[^/]+/presets/|products/cutline/(patterns|fills)/|products/pole-field/(core|engine)/src/|"
    r"products/[^/]+/docs/parameters\.json$|modules/dsp/include/hba/dsp/adaa\.h$|factory/release/release\.py$")


@functools.lru_cache(maxsize=None)
def cmake_text(path):
    """A CMake file, or every CMakeLists.txt and .cmake file under a directory, skipping vendored and build trees."""
    if path.is_file():
        return path.read_text(errors="replace")
    chunks = []
    for parent, dirs, files in os.walk(path):
        dirs[:] = sorted(d for d in dirs if d not in VENDOR)
        chunks += [(Path(parent) / name).read_text(errors="replace") for name in sorted(files)
                   if name == "CMakeLists.txt" or name.endswith(".cmake")]
    return "\n".join(chunks)


def names_shared_test(text, path, prefix):
    """Whether CMake text compiles the shared test `path`, spelled from the repository ("modules/") or from modules/ ("")."""
    relative = path.removeprefix("modules/")
    tree = SHARED_TESTS.match(path).group().removeprefix("modules/")
    if Path(path).suffix in TRANSLATIONS or Path(path).name == "CMakeLists.txt":
        # The file itself, or a directory between it and tests/ that a consumer adds whole.
        parts = Path(relative).parts
        spellings = ["/".join(parts[:end]) for end in range(len(parts), 1, -1)]
        return any(re.search(rf"(?<![\w.-]){re.escape(prefix + s)}(?![\w./-])", text) for s in spellings)
    return re.search(rf"(?<![\w.-]){re.escape(prefix + tree)}", text) is not None


def longest_first(products):
    """Order macOS jobs by MACOS_LONGEST_FIRST, unranked products first and in catalogue order."""
    rank = {name: i for i, name in enumerate(MACOS_LONGEST_FIRST)}
    return sorted(products, key=lambda name: rank.get(name, -1))


def pull_request_products(selected, own):
    """What a pull request builds of one platform's `selected` products: those in `own`, plus PR_SAMPLE when that
    leaves some out. Returns the products to build, in `selected`'s order, and the sample ([] if none)."""
    if set(selected) <= set(own):
        return list(selected), []
    sample = [p for p in PR_SAMPLE if p in selected]
    sample += [p for p in longest_first(selected) if p not in sample][:len(PR_SAMPLE) - len(sample)]
    return [p for p in selected if p in own or p in sample], sample


def affected(products, changes, root=ROOT):
    if changes is None or any(p in SHARED or (p.startswith(("cmake/", "modules/", "factory/quality/"))
                                              and not SHARED_TESTS.match(p)) for p in changes):
        return products
    def touches(name, p):
        if SHARED_TESTS.match(p):
            return names_shared_test(cmake_text(root / "products" / name), p, "modules/")
        if p.startswith(f"products/{name}/"):
            return not p.endswith(".md") and not p.startswith(f"products/{name}/press/")
        return any(p.startswith(f"products/{dep}/{part}") for dep in BUILDS_FROM.get(name, ()) for part in BORROWED_PARTS)

    return [name for name in products if any(touches(name, p) for p in changes)]


def modules_job_source(path):
    if path.startswith(MODULES_JOB_SOURCES):
        return True
    p = Path(path)
    return (len(p.parts) >= 4 and p.parts[0] == "modules" and p.parts[2] == "include"
            and p.suffix in HEADERS and not VENDOR.intersection(p.parts))


def plan_checks(products, changes, version_only=(), root=ROOT, pull_request=False):
    """Plan a pull request or a merge-queue run. On macOS and Windows a pull request builds the products whose own files
    it changes, plus PR_SAMPLE when a shared change selects more (on macOS only the sample runs its tests); the merge
    queue then builds and tests every selected product before anything reaches main."""
    if changes is not None:
        changes = [p for p in changes if p not in NO_BUILD_INPUTS]
    paths = set(changes or [])
    full = changes is None or ".github/workflows/native.yml" in paths or any(p.startswith("factory/quality/") for p in paths)
    windows_toolchain = {p for p in paths if p.startswith("cmake/patches/windows/") or p == "cmake/windows-release.ps1"}
    windows_editor_tests = {p for p in paths if p.startswith("modules/plugin-host/tests/windows/")}
    linux_toolchain = paths.intersection(LINUX_TOOLCHAIN)
    macos_toolchain = {p for p in paths if p.startswith(MACOS_TOOLCHAIN)}
    format_settings = paths.intersection(FORMAT_SETTINGS)
    tidy_settings = paths.intersection(TIDY_SETTINGS)
    cross_platform = paths.difference(version_only, windows_toolchain, windows_editor_tests, linux_toolchain,
                                      macos_toolchain, format_settings, tidy_settings)
    native = affected(products, None if changes is None else cross_platform, root)
    macos = [p for p in native if p != "livecut-redux"]
    if ".github/workflows/macos-product.yml" in paths or macos_toolchain:
        macos = [p for p in products if p != "livecut-redux"]
    own = []
    if pull_request and changes is not None:
        own = affected(products, [p for p in cross_platform if p.startswith("products/")], root)
        if len(own) > PR_MOST:
            own = []
    windows_products = set(products if windows_toolchain else native)
    windows = [p for p in products if p in windows_products and p != "livecut-redux"]
    left_out = []
    # Only the Windows jobs prove a change to the Windows toolchain, so its pull request still builds every product.
    if pull_request and not windows_toolchain:
        selected = windows
        windows, _ = pull_request_products(windows, own)
        left_out = [p for p in selected if p not in windows]
    # A full Torus Glide build already includes the shared target.
    windows_editor_only = bool(windows_editor_tests or "torus-glide" in left_out) and "torus-glide" not in windows
    if windows_editor_only:
        windows = [p for p in products if p in windows or p == "torus-glide"]
    # The Ubuntu job alone installs the Linux package list, runs under the headless window manager and runs clang-tidy.
    ubuntu = products if linux_toolchain or tidy_settings else native
    jobs = ["ubuntu"] if ubuntu else []
    if native or windows_editor_tests or format_settings or any(
            p.startswith(FORMATTED) and Path(p).suffix in TRANSLATIONS | HEADERS for p in paths):
        jobs.append("format")
    if native:
        jobs.append("realtime")
    shared_tests = {p for p in cross_platform if SHARED_TESTS.match(p)}
    if full or any(modules_job_source(p) for p in cross_platform - shared_tests) or any(
            names_shared_test(cmake_text(root / "modules" / "CMakeLists.txt"), p, "") for p in shared_tests):
        jobs.append("modules")
    if windows:
        jobs.append("windows")
    macos_tests = products
    livecut_macos = "livecut-redux" in native or bool(macos_toolchain)
    if pull_request:
        macos, macos_tests = pull_request_products(macos, own)
        livecut_macos = "livecut-redux" in own
    if macos:
        jobs.append("macos")
    # livecut.yml is the cheapest job that fetches pluginval through factory/release/pluginval.sh on macOS and Windows.
    livecut_all_platforms = livecut_macos or bool(
        paths.intersection({".github/workflows/livecut.yml", "factory/release/pluginval.sh"}))
    livecut_windows_only = "livecut-redux" in windows_products and not livecut_all_platforms
    if livecut_all_platforms or livecut_windows_only:
        jobs.append("livecut")
    if full or "studio.json" in paths or any(p.startswith(("web/", "design/studio/")) or
            "/press/screenshots/" in p or p == ".github/workflows/website.yml" or WEBSITE_INPUTS.match(p)
            for p in paths):
        jobs.append("website")
    research_gain = full or any(p.startswith(RESEARCH_GAIN_SOURCES) for p in cross_platform)
    if full or research_gain or "studio.json" in paths or any(
            p.startswith(("factory/", "design/studio/")) or "/docs/releases/" in p or
            (p.startswith("products/") and len(Path(p).parts) == 3 and p.endswith("/CMakeLists.txt")) or
            p in {".github/workflows/factory.yml", ".github/workflows/release.yml", ".github/workflows/bundle.yml",
                  ".github/workflows/publish.yml", ".github/workflows/edition.yml",
                  ".github/workflows/note.yml"} for p in paths) or any(
            p.startswith(SHOWCASE_SOURCES) for p in cross_platform - shared_tests):
        jobs.append("factory")
    return {"products": ubuntu, "macos": longest_first(macos), "macos_tests": macos_tests, "windows": windows,
            "windows_editor_only": windows_editor_only, "livecut_windows_only": livecut_windows_only,
            "research_gain": research_gain, "jobs": jobs}


# Inputs that set a saved CI cache's key or contents, and the jobs that save those caches. Pull requests restore caches
# from main but never from each other, so a push to main (native.yml's push paths) reruns only the jobs left stale.
EVERY_NATIVE_CACHE = ("ubuntu", "realtime", "modules", "windows", "macos", "livecut", "factory")
WINDOWS_CACHES = ("windows", "livecut-windows")
CACHE_INPUTS = {
    "cmake/CPM.cmake": EVERY_NATIVE_CACHE,
    "cmake/StudioDependencies.cmake": EVERY_NATIVE_CACHE,
    "cmake/StudioHelpers.cmake": EVERY_NATIVE_CACHE,
    "cmake/StudioProject.cmake": EVERY_NATIVE_CACHE,
    "cmake/native-presets.json": EVERY_NATIVE_CACHE,
    "cmake/ubuntu-26.04-packages.txt": ("ubuntu",),
    "cmake/macos-build-tools.sh": ("macos", "livecut"),
    "cmake/windows-release.ps1": WINDOWS_CACHES,
    "web/package-lock.json": ("website",),
    # Workflow files count only when a changed line touches a cache key, pinned tool version, compiler or ccache setting.
    ".github/workflows/native.yml": ("ubuntu", "realtime", "modules", "windows"),
    ".github/workflows/macos-product.yml": ("macos",),
    ".github/workflows/livecut.yml": ("livecut",),
    ".github/workflows/factory.yml": ("factory",),
    ".github/workflows/website.yml": ("website",),
}
CACHE_KEY_LINE = re.compile(r"(?i:cache)|\bkey:|restore-keys:|\b[A-Z0-9_]+_(?:VERSION|TAG):|^\s*(?:CC|CXX):")
# Comments, and the actions a step uses: a cache is versioned by its paths and compression, not by the version of
# actions/cache that saved it, so bumping an action (or a comment that mentions a cache) leaves every key as it was.
NOT_A_CACHE_KEY = re.compile(r"^\s*(?:#|(?:-\s+)?uses:\s)")


def changes_cache_key(line):
    return not NOT_A_CACHE_KEY.match(line) and CACHE_KEY_LINE.search(line) is not None


def cache_keys_changed(base, path, head="HEAD"):
    diff = subprocess.check_output(["git", "diff", "--no-renames", "-U0", base, head, "--", path], cwd=ROOT, text=True)
    return any(line.startswith(("+", "-")) and not line.startswith(("+++", "---")) and changes_cache_key(line[1:])
               for line in diff.splitlines())


def refresh_checks(products, changes, keys_changed=lambda path: True):
    """Plan a push to main: only the jobs whose saved caches the change made stale. Unknown changes refresh them all."""
    if changes is None:
        stale = {*EVERY_NATIVE_CACHE, "website"}
    else:
        stale = set()
        for p in changes:
            if p.startswith(".github/workflows/") and not keys_changed(p):
                continue
            if p.startswith("cmake/patches/windows/"):
                stale.update(WINDOWS_CACHES)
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
    order = ("ubuntu", "realtime", "modules", "windows", "macos", "livecut", "website", "factory")
    return {"products": products if stale & {"ubuntu", "realtime"} else [],
            "macos": longest_first(plugins) if "macos" in stale else [], "macos_tests": products,
            "windows": plugins if "windows" in stale else [],
            "windows_editor_only": False, "livecut_windows_only": livecut_windows_only, "research_gain": False,
            "jobs": [job for job in order if job in stale]}


def lint_inputs(product, sources, changes):
    if changes is None or TIDY_SETTINGS.intersection(changes):
        return sources
    relevant = [p for p in changes if affected([product], [p])]
    if any(Path(p).suffix in {".h", ".hh", ".hpp", ".hxx", ".inl", ".inc", ".in", ".cmake", ".json"}
           or Path(p).name == "CMakeLists.txt" or p in SHARED or p.startswith(("cmake/", "factory/quality/"))
           or VENDOR.intersection(Path(p).parts) for p in relevant):
        return sources
    return sources.intersection(relevant)


def commit_exists(ref, cwd=ROOT):
    if not ref or set(ref) == {"0"}:
        return False
    return subprocess.run(
        ["git", "cat-file", "-e", f"{ref}^{{commit}}"],
        cwd=cwd,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    ).returncode == 0


def changed_files(base):
    if not commit_exists(base):
        return None
    output = subprocess.check_output(["git", "diff", "--no-renames", "--name-only", "-z", base, "HEAD"], cwd=ROOT)
    return [os.fsdecode(p) for p in output.split(b"\0") if p]


PROJECT_VERSION = re.compile(rb"^(project\(\w+[ \t]+VERSION[ \t]+)\d+\.\d+\.\d+(?=[ \t])", re.I | re.M)


def only_project_version_changed(before, after):
    if before == after:
        return False
    old, old_count = PROJECT_VERSION.subn(rb"\1", before)
    new, new_count = PROJECT_VERSION.subn(rb"\1", after)
    return old_count == new_count == 1 and old == new


def version_only_projects(products, changes, base, head="HEAD"):
    candidates = set(changes or ()).intersection(f"products/{slug}/CMakeLists.txt" for slug in products)
    if not candidates:
        return set()
    # New, deleted, renamed and type-changed project files need normal native builds.
    modified = subprocess.check_output(
        ["git", "diff", "--no-renames", "--diff-filter=M", "--name-only", "-z", base, head, "--", *sorted(candidates)],
        cwd=ROOT,
    )

    def blob(ref, path):
        return subprocess.check_output(["git", "cat-file", "blob", f"{ref}:{path}"], cwd=ROOT)

    paths = (os.fsdecode(name) for name in modified.split(b"\0") if name)
    return {path for path in paths if only_project_version_changed(blob(base, path), blob(head, path))}


def studio_commands(root, product, build):
    root = root.resolve()
    for command in json.loads((build / "compile_commands.json").read_text()):
        absolute = os.path.abspath(os.path.join(command["directory"], command["file"]))
        path = Path(absolute).resolve()
        if not path.is_relative_to(root):
            continue
        relative = path.relative_to(root)
        if (relative.parts[:2] == ("products", product) or relative.parts[:1] == ("modules",)) and (
                path.suffix in TRANSLATIONS and not VENDOR.intersection(relative.parts)):
            yield relative.as_posix(), absolute, command


def editor_commands(root, products, skip_missing=False):
    commands = {}
    indexed = []
    for product in products:
        build = root / "products" / product / "build/dev"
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


def lint(product, build, changes, runner, tidy):
    paths = {}
    for path, absolute, _ in studio_commands(ROOT, product, build):
        paths.setdefault(path, set()).add(absolute)
    if not paths:
        raise SystemExit(f"No studio translation units in {build} for {product}")
    selected = sorted(lint_inputs(product, set(paths), changes))
    print(f"{product}: checking {len(selected)} of {len(paths)} studio translation units", flush=True)
    if selected:
        pattern = "^(?:" + "|".join(re.escape(alias) for path in selected for alias in sorted(paths[path])) + ")$"
        subprocess.run([sys.executable, runner, "-clang-tidy-binary", tidy, "-p", str(build), "-quiet", "-source-filter", pattern], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    plan = actions.add_parser("plan")
    plan.add_argument("--base")
    plan.add_argument("--refresh", action="store_true",
                      help="plan a push to main: rerun only the jobs whose saved caches the change made stale")
    plan.add_argument("--pull-request", action="store_true",
                      help="plan a pull request: macOS and Windows build the plug-ins whose own files it changes, "
                           "plus a sample (PR_SAMPLE) when a shared change selects more")
    check = actions.add_parser("lint")
    check.add_argument("product")
    check.add_argument("build", type=Path)
    check.add_argument("--base", default=os.environ.get("HBA_QUALITY_BASE"))
    check.add_argument("--runner", required=True)
    check.add_argument("--tidy", required=True)
    editor = actions.add_parser("editor", help="index configured dev builds for clangd")
    editor.add_argument("--available", action="store_true", help="skip products without a configured build/dev directory")
    editor.add_argument("products", nargs="*")
    args = parser.parse_args()
    products = list(json.loads((ROOT / "studio.json").read_text())["products"])
    if args.action == "plan":
        changes = changed_files(args.base)
        if args.refresh:
            result = refresh_checks(products, changes, lambda path: cache_keys_changed(args.base, path))
        else:
            result = plan_checks(products, changes, version_only_projects(products, changes, args.base),
                                 pull_request=args.pull_request)
        for name, value in result.items():
            print(f"{name}={json.dumps(value, separators=(',', ':'))}")
    elif args.action == "lint":
        lint(args.product, args.build, changed_files(args.base), args.runner, args.tidy)
    else:
        selected = args.products or products
        if set(selected) - set(products):
            parser.error("unknown studio product")
        try:
            commands, indexed = editor_commands(ROOT, selected, skip_missing=args.available)
        except FileNotFoundError as e:
            parser.exit(1, f"Missing {e.filename}. Configure that product with cmake --preset dev (or pass --available).\n")
        except ValueError as e:
            parser.exit(1, f"{e}. Configure at least one product with cmake --preset dev.\n")
        with tempfile.NamedTemporaryFile(mode="w", dir=ROOT, delete=False) as output:
            json.dump(commands, output)
        os.replace(output.name, ROOT / "compile_commands.json")
        print(f"Indexed {len(commands)} compile commands for {', '.join(indexed)}.")


if __name__ == "__main__":
    main()
