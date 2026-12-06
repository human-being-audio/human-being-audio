"""Comment scanners and prose matchers behind the repo's rules-as-tests."""
from __future__ import annotations

import io
import json
import posixpath
import re
import subprocess
import tokenize
from pathlib import Path
from typing import Callable, Collection, Iterable

ROOT = Path(__file__).resolve().parents[2]

COMMENT_SCOPE = ("products/", "modules/", "research/", "factory/", "cmake/", "design/", ".github/")
_VENDORED_SEGMENTS = {"third_party", "libs"}

Comments = list[tuple[int, str]]

# One alternation so a single finditer pass skips every literal that could hide a comment marker.
_C_TOKENS = re.compile(
    r'(?P<line>//[^\n]*)|(?P<block>/\*.*?\*/)'
    r'|R"(?P<delim>[^()\\\s]{0,16})\(.*?\)(?P=delim)"'
    r'|"(?:\\.|[^"\\\n])*"'
    r"|(?<=\d)'(?=[0-9a-fA-F])"
    r"|'(?:\\.|[^'\\\n])*'", re.S)

_HARNESS_SCRIPT = re.compile(r"^products/[^/]+/tests/ui/scripts/[^/]+\.txt$")
_C_SUFFIXES = {".h", ".hpp", ".c", ".cpp", ".mm"}
_HASH_SUFFIXES = {".yml", ".yaml", ".sh", ".ps1"}


def c_comments(text: str) -> Comments:
    found: Comments = []
    line, last = 1, 0
    for match in _C_TOKENS.finditer(text):
        kind = match.lastgroup
        if kind not in ("line", "block"):
            continue
        line += text.count("\n", last, match.start())
        last = match.start()
        if kind == "line":
            found.append((line, match.group()[2:]))
        else:
            for offset, part in enumerate(match.group()[2:-2].split("\n")):
                found.append((line + offset, part))
    return found


def python_comments(text: str) -> Comments:
    return [(token.start[0], token.string[1:])
            for token in tokenize.generate_tokens(io.StringIO(text).readline)
            if token.type == tokenize.COMMENT]


def hash_comments(text: str, cmake: bool = False) -> Comments:
    """CMake's double-quoted strings span lines and escape with a backslash; a quote opened on one line carries on."""
    found: Comments = []
    quote = ""
    for number, line in enumerate(text.split("\n"), 1):
        if number == 1 and line.startswith("#!"):
            continue
        if not cmake:
            quote = ""
        skip = False
        for i, char in enumerate(line):
            if skip:
                skip = False
            elif quote:
                if cmake and char == "\\":
                    skip = True
                elif char == quote:
                    quote = ""
            elif char == '"' or (char == "'" and not cmake):
                quote = char
            elif char == "#" and (i == 0 or line[i - 1] in " \t"):
                found.append((number, line[i + 1:]))
                break
    return found


def cmake_comments(text: str) -> Comments:
    return hash_comments(text, cmake=True)


def comment_scanner(path: str) -> Callable[[str], Comments] | None:
    name = path.rsplit("/", 1)[-1]
    suffix = Path(name).suffix
    if suffix in _C_SUFFIXES:
        return c_comments
    if suffix == ".py":
        return python_comments
    if suffix == ".cmake" or name == "CMakeLists.txt":
        return cmake_comments
    if suffix in _HASH_SUFFIXES or _HARNESS_SCRIPT.match(path):
        return hash_comments
    return None


def history_number(comment: str) -> bool:
    return bool(re.search(
        r"\bHBA-\d+\b|\bPR\s*#\d+|\bpull request\s*#\d+|\(#\d{3,}\b|\baudit(?: item)?\s+#?\d+\b(?!\.\d)", comment, re.I))


def sync_promise(comment: str) -> bool:
    return bool(re.search(
        r"\b(?:keep|keeps|keeping|kept)\b[^.;]*?\bin (?:step|sync) with\b[^.;]*?"
        r"(?:(?<![\w.])(?:products|modules|factory|cmake|design|research|docs|web|\.github|\.claude)/"
        r"|\.(?:py|yml|yaml|h|hpp|cpp|mm|cmake|json|mjs|ts|tsx|sh|md|txt)\b)", comment, re.I))


def work_marker(comment: str) -> bool:
    return bool(re.search(r"\b(?:TODO|FIXME|XXX|HACK)\b", comment))


def tracked_files(root: Path = ROOT, vendored: bool = False) -> list[str]:
    listing = subprocess.run(["git", "ls-files", "-z"], cwd=root, check=True, capture_output=True, text=True).stdout
    return [path for path in listing.split("\0")
            if path and (vendored or not _VENDORED_SEGMENTS & set(path.split("/")))]


_PROSE_ALLOWED = re.compile("|".join((
    r"(^|/)README\.md$",
    r"(^|/)(AGENTS|CLAUDE)\.md$",
    r"^\.claude/skills/",
    r"^products/[^/]+/docs/releases/\d+\.\d+\.\d+(-(alpha|beta|rc)\.\d+)?\.md$",
    r"^products/[^/]+/press/",
    r"^docs/[^/]+\.md$",
    r"^TRADEMARKS\.md$")))


def prose_allowed(path: str) -> bool:
    return bool(_PROSE_ALLOWED.search(path))


def scan_comments(files: Iterable[str], root: Path = ROOT) -> list[tuple[str, int, str]]:
    found: list[tuple[str, int, str]] = []
    for path in files:
        scanner = comment_scanner(path) if path.startswith(COMMENT_SCOPE) else None
        if scanner is None or not (root / path).is_file():
            continue
        text = (root / path).read_text(encoding="utf-8", errors="replace")
        try:
            comments = scanner(text)
        except (tokenize.TokenError, SyntaxError) as error:
            raise ValueError(f"{path}: cannot read comments: {error}") from error
        found.extend((path, line, comment) for line, comment in comments)
    return found


TOP_LEVEL = ("products", "modules", "factory", "cmake", "design", "research", "docs", "web", ".claude", ".github")

_BACKTICKED = re.compile(r"`([^`\n]+)`")
_BARE_SOURCE_NAME = re.compile(r"[\w.+-]+\.(?:h|cpp|cmake)")


def agent_guides(files: Iterable[str]) -> list[str]:
    return [path for path in files
            if not path.startswith("web/")
            and (path.rsplit("/", 1)[-1] in ("AGENTS.md", "CLAUDE.md")
                 or (path.startswith(".claude/skills/") and path.endswith(".md")))]


def cited_paths(text: str, bare_names: bool) -> list[tuple[int, str]]:
    found: list[tuple[int, str]] = []
    for number, line in enumerate(text.split("\n"), 1):
        for token in _BACKTICKED.findall(line):
            if re.search(r"\s|[<>*{]", token) or token.startswith("~"):
                continue
            if "/" in token:
                if token.split("/", 1)[0] in TOP_LEVEL:
                    found.append((number, token))
            elif bare_names and _BARE_SOURCE_NAME.fullmatch(token):
                found.append((number, token))
    return found


def citation_resolves(token: str, guide: str, files: Collection[str]) -> bool:
    if "/" not in token:
        return any(path.rsplit("/", 1)[-1] == token for path in files)
    path = token.rstrip("/")
    here = posixpath.dirname(guide)
    for candidate in {path, posixpath.normpath(posixpath.join(here, path))}:
        if candidate in files or any(known.startswith(candidate + "/") for known in files):
            return True
    return False


def dangling_citations(files: Collection[str], root: Path = ROOT) -> list[str]:
    known = set(files)
    hits: list[str] = []
    for guide in agent_guides(files):
        if not (root / guide).is_file():
            continue
        text = (root / guide).read_text(encoding="utf-8", errors="replace")
        for line, token in cited_paths(text, bare_names=guide.rsplit("/", 1)[-1] == "AGENTS.md"):
            if not citation_resolves(token, guide, known):
                hits.append(f"{guide}:{line}: {token}")
    return hits


def studio_products(root: Path = ROOT) -> list[str]:
    return list(json.loads((root / "studio.json").read_text(encoding="utf-8"))["products"])


def parameter_reference_gaps(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    """What keeps each product's web manual from listing a parameter reference its tests generate from its
    parameter table: products/<slug>/docs/parameters.json, and a built test that calls
    hba::core::checkParameterReference."""
    gaps: list[str] = []
    for slug in slugs:
        prefix = f"products/{slug}/"
        reference = f"{prefix}docs/parameters.json"
        if reference not in files:
            gaps.append(f"{slug}: no {reference}")
        else:
            try:
                data = json.loads((root / reference).read_text(encoding="utf-8"))
            except (OSError, ValueError) as error:
                gaps.append(f"{slug}: {reference} does not read as JSON ({error})")
            else:
                if data.get("product") != slug or not data.get("parameters"):
                    gaps.append(f"{slug}: {reference} names another product or lists no parameters")
        tests = [path for path in sorted(files) if path.startswith(f"{prefix}tests/") and path.endswith(".cpp")
                 and "checkParameterReference" in (root / path).read_text(encoding="utf-8", errors="replace")]
        if not tests:
            gaps.append(f"{slug}: no test under {prefix}tests compares {reference} with the table")
        builds = "\n".join((root / path).read_text(encoding="utf-8", errors="replace") for path in sorted(files)
                           if path.startswith(prefix) and path.endswith("CMakeLists.txt"))
        gaps += [f"{slug}: no CMakeLists.txt builds {path}" for path in tests
                 if posixpath.basename(path) not in builds]
    return gaps


STUDIO_DEPENDENCIES = "cmake/StudioDependencies.cmake"
# What Visage clones with git when a product adds it, keyed by the Visage digest hba_add_visage pins: each dependency's
# FetchContent name and the tag or commit Visage asks for, which the studio's tarball URL must name. Visage also clones
# vulkan_headers, but only on Linux without vulkan/vulkan.h (the Ubuntu job installs libvulkan-dev), and Catch2, but
# only with VISAGE_BUILD_TESTS, which is off unless Visage is the top-level project.
VISAGE_GIT_FETCHES = {
    "4ad2deb0ac069c1ac070652691d7eef8ee47961748bc3859d14f49d3bd0a7335": {
        "freetype": "526ec5c47b9ebccc4754c85ac0c0cdf7c85a5e9b",  # VER-2-14-1
        "glslang": "vulkan-sdk-1.4.341.0",
        "spirv_cross": "vulkan-sdk-1.4.341.0",
    },
}
_CPM_PACKAGE = re.compile(r"CPMAddPackage\((.*?)\n\s*\)", re.S)
_CPM_FIELD = re.compile(r"^\s*(NAME|URL|URL_HASH|DOWNLOAD_ONLY)\s+(\S+)", re.M)
_PREDECLARED = re.compile(r'FetchContent_Declare\((\w+) SOURCE_DIR "\$\{(\w+)_SOURCE_DIR\}"')
_VISAGE_PIN = re.compile(r"set\(visage_sha256 ([0-9a-f]{64})\)")


def visage_clones(text: str, fetches: dict[str, dict[str, str]] = VISAGE_GIT_FETCHES) -> list[str]:
    """The dependencies Visage would still clone from git at configure, given StudioDependencies.cmake's text."""
    pin = _VISAGE_PIN.search(text)
    clones = fetches.get(pin.group(1) if pin else "")
    if clones is None:
        return ["visage: its pinned digest is not in VISAGE_GIT_FETCHES"]
    packages = {}
    for match in _CPM_PACKAGE.finditer(text):
        fields = dict(_CPM_FIELD.findall(match.group(1)))
        packages[fields.get("NAME")] = (match.start(), fields)
    visage_at = packages.get("visage", (len(text),))[0]
    declared = {match.group(1): (match.start(), match.group(2)) for match in _PREDECLARED.finditer(text)}
    problems = []
    for name, ref in clones.items():
        declared_at, source = declared.get(name, (None, None))
        downloaded_at, fields = packages.get(source, (None, {}))
        if declared_at is None or declared_at > visage_at:
            problems.append(f"{name}: no FetchContent_Declare({name} SOURCE_DIR ...) before CPMAddPackage(NAME visage)")
        elif downloaded_at is None or downloaded_at > declared_at:
            problems.append(f"{name}: no CPMAddPackage(NAME {source} ...) before its FetchContent_Declare")
        elif (ref not in fields.get("URL", "") or not fields.get("URL_HASH", "").startswith("SHA256=")
              or fields.get("DOWNLOAD_ONLY") != "YES"):
            problems.append(f"{name}: CPMAddPackage(NAME {source} ...) must download {ref} by URL with a "
                            "URL_HASH SHA256 and DOWNLOAD_ONLY YES")
    return problems
