"""Use the studio catalogue and the actual CMake compilation databases for native tools."""
import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SHARED = {".clang-format", ".clang-format-ignore", ".clang-tidy", ".clangd", "studio.json",
          ".github/workflows/native.yml", "factory/release/standalone-linux.py"}
VENDOR = {"third_party", "libs", "build", "_deps", ".cpm-cache"}
TRANSLATIONS = {".c", ".cc", ".cpp", ".cxx", ".m", ".mm"}
# Products whose build compiles another product's code: Ligature's studio voices build these instruments' core and
# engine directories and embed their factory presets (products/ligature/voices/CMakeLists.txt).
BUILDS_FROM = {"ligature": ("torus-glide", "lineage", "datum", "strike-body")}
BORROWED_PARTS = ("core/", "engine/", "presets/")
# Engines compiled into studio-showcase by factory/showcase/CMakeLists.txt (verified in factory.yml).
SHOWCASE_SOURCES = (
    "modules/core/",
    "modules/dsp/",
    "cmake/",
    "products/livecut-redux/src/engine/",
    *(f"products/{p}/{part}"
      for p in ("tract-form", "pole-field", "cutline", "torus-glide", "strike-body", "prism-vein")
      for part in ("core/", "engine/")),
)
# Repository files outside web/ that the website's own tests read (web/tests/*.test.mjs and release_manifests.py).
WEBSITE_INPUTS = re.compile(
    r"products/[^/]+/presets/|products/cutline/(patterns|fills)/|"
    r"products/pole-field/core/src/factory_cubes_data\.cpp$|factory/release/release\.py$")


def affected(products, changes):
    if changes is None or any(p in SHARED or p.startswith(("cmake/", "modules/", "factory/quality/")) for p in changes):
        return products
    def touches(name, p):
        if p.startswith(f"products/{name}/"):
            return not p.endswith(".md") and not p.startswith(f"products/{name}/press/")
        return any(p.startswith(f"products/{dep}/{part}") for dep in BUILDS_FROM.get(name, ()) for part in BORROWED_PARTS)

    return [name for name in products if any(touches(name, p) for p in changes)]


def plan_checks(products, changes, version_only=()):
    paths = set(changes or [])
    full = changes is None or ".github/workflows/native.yml" in paths or any(p.startswith("factory/quality/") for p in paths)
    windows_toolchain = {p for p in paths if p.startswith("cmake/patches/windows/") or p == "cmake/windows-release.ps1"}
    windows_editor_tests = {p for p in paths if p.startswith("modules/plugin-host/tests/windows/")}
    cross_platform = paths.difference(version_only, windows_toolchain, windows_editor_tests)
    native = affected(products, None if changes is None else cross_platform)
    macos = [p for p in native if p != "livecut-redux"]
    if ".github/workflows/macos-product.yml" in paths:
        macos = [p for p in products if p != "livecut-redux"]
    windows_products = set(products if windows_toolchain else native)
    # A full Torus Glide build already includes the shared target.
    windows_editor_only = bool(windows_editor_tests) and "torus-glide" not in windows_products
    if windows_editor_only:
        windows_products.add("torus-glide")
    windows = [p for p in products if p in windows_products and p != "livecut-redux"]
    jobs = ["ubuntu", "format", "realtime"] if native else []
    if not native and (windows_editor_tests or any(p.startswith("research/") and Path(p).suffix in
            TRANSLATIONS | {".h", ".hh", ".hpp", ".hxx", ".inl"} for p in paths)):
        jobs.append("format")
    if full or any(p.startswith(("modules/", "cmake/")) for p in cross_platform):
        jobs.append("modules")
    if windows:
        jobs.append("windows")
    if macos:
        jobs.append("macos")
    livecut_all_platforms = "livecut-redux" in native or ".github/workflows/livecut.yml" in paths
    livecut_windows_only = "livecut-redux" in windows_products and not livecut_all_platforms
    if livecut_all_platforms or livecut_windows_only:
        jobs.append("livecut")
    if full or "studio.json" in paths or any(p.startswith(("web/", "design/studio/")) or
            "/press/screenshots/" in p or p == ".github/workflows/website.yml" or WEBSITE_INPUTS.match(p)
            for p in paths):
        jobs.append("website")
    if full or "studio.json" in paths or any(p.startswith(("factory/", "design/studio/")) or "/docs/releases/" in p or
            (p.startswith("products/") and len(Path(p).parts) == 3 and p.endswith("/CMakeLists.txt")) or
            p in {".github/workflows/factory.yml", ".github/workflows/release.yml"} for p in paths) or any(
            p.startswith(SHOWCASE_SOURCES) for p in cross_platform):
        jobs.append("factory")
    return {"products": native, "macos": macos, "windows": windows,
            "windows_editor_only": windows_editor_only, "livecut_windows_only": livecut_windows_only, "jobs": jobs}


def lint_inputs(product, sources, changes):
    if changes is None:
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
        version_only = version_only_projects(products, changes, args.base)
        for name, value in plan_checks(products, changes, version_only).items():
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
