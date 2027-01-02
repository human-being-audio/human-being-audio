"""Comment scanners and prose matchers behind the repo's rules-as-tests."""

from __future__ import annotations

import ast
import concurrent.futures
import fnmatch
import functools
import io
import json
import os
import posixpath
import re
import shlex
import struct
import subprocess
import sys
import tempfile
import tokenize
import urllib.parse
from collections import defaultdict
from collections.abc import Collection, Iterable, Iterator
from pathlib import Path
from typing import Callable

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import catalog

ROOT = Path(__file__).resolve().parents[2]
_CHECKOUT = f"{ROOT}{os.sep}"


@functools.cache
def _read_once(path: str, errors: str) -> str:
    return Path(path).read_text(encoding="utf-8", errors=errors)


def read(path: Path, errors: str = "strict") -> str:
    """A file's text. Some forty rules each read the whole tree, so a file of this checkout is read from disk once. A
    test writes its own tree elsewhere and changes it between reads, so that is read every time."""
    name = str(path)
    return _read_once(name, errors) if name.startswith(_CHECKOUT) else path.read_text(encoding="utf-8", errors=errors)


COMMENT_SCOPE = ("products/", "modules/", "research/", "factory/", "cmake/", "design/", ".github/")
_VENDORED_SEGMENTS = {"third_party", "libs"}

Comments = list[tuple[int, str]]

# One alternation so a single finditer pass skips every literal that could hide a comment marker.
_C_TOKENS = re.compile(
    r"(?P<line>//[^\n]*)|(?P<block>/\*.*?\*/)"
    r'|R"(?P<delim>[^()\\\s]{0,16})\(.*?\)(?P=delim)"'
    r'|"(?:\\.|[^"\\\n])*"'
    r"|(?<=\d)'(?=[0-9a-fA-F])"
    r"|'(?:\\.|[^'\\\n])*'",
    re.S,
)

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
    return [
        (token.start[0], token.string[1:])
        for token in tokenize.generate_tokens(io.StringIO(text).readline)
        if token.type == tokenize.COMMENT
    ]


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
                found.append((number, line[i + 1 :]))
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
    return bool(
        re.search(
            r"\bHBA-\d+\b|\bPR\s*#\d+|\bpull request\s*#\d+|\(#\d{3,}\b|\baudit(?: item)?\s+#?\d+\b(?!\.\d)",
            comment,
            re.I,
        )
    )


def sync_promise(comment: str) -> bool:
    return bool(
        re.search(
            r"\b(?:keep|keeps|keeping|kept)\b[^.;]*?\bin (?:step|sync) with\b[^.;]*?"
            r"(?:(?<![\w.])(?:products|modules|factory|cmake|design|research|docs|web|\.github|\.claude)/"
            r"|\.(?:py|yml|yaml|h|hpp|cpp|mm|cmake|json|mjs|ts|tsx|sh|md|txt)\b)",
            comment,
            re.I,
        )
    )


def work_marker(comment: str) -> bool:
    return bool(re.search(r"\b(?:TODO|FIXME|XXX|HACK)\b", comment))


def _listed(root: Path, vendored: bool) -> list[str]:
    # New files count before they are added: a rule that skips them passes here and fails in CI.
    command = ["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard", "--deduplicate"]
    listing = subprocess.run(command, cwd=root, check=True, capture_output=True, text=True).stdout
    return [
        path for path in listing.split("\0") if path and (vendored or not _VENDORED_SEGMENTS & set(path.split("/")))
    ]


_listed_once = functools.cache(_listed)


def tracked_files(root: Path = ROOT, vendored: bool = False) -> list[str]:
    return list(_listed_once(root, vendored)) if root == ROOT else _listed(root, vendored)


_PROSE_ALLOWED = re.compile(
    "|".join(
        (
            r"(^|/)README\.md$",
            r"(^|/)(AGENTS|CLAUDE)\.md$",
            r"^\.claude/skills/",
            r"^products/[^/]+/docs/releases/\d+\.\d+\.\d+(-(alpha|beta|rc)\.\d+)?\.md$",
            r"^products/[^/]+/press/",
            r"^docs/[^/]+\.md$",
            r"^TRADEMARKS\.md$",
            r"^products/stage/app/skill/(SCENE|CUT)\.md$",  # what the app tells the model that writes scenes
        )
    )
)


def prose_allowed(path: str) -> bool:
    return bool(_PROSE_ALLOWED.search(path))


def scan_comments(files: Iterable[str], root: Path = ROOT) -> list[tuple[str, int, str]]:
    found: list[tuple[str, int, str]] = []
    for path in files:
        scanner = comment_scanner(path) if path.startswith(COMMENT_SCOPE) else None
        if scanner is None or not (root / path).is_file():
            continue
        text = read(root / path, errors="replace")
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
    return [
        path
        for path in files
        if not path.startswith("web/")
        and (
            path.rsplit("/", 1)[-1] in ("AGENTS.md", "CLAUDE.md")
            or (path.startswith(".claude/skills/") and path.endswith(".md"))
        )
    ]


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
        text = read(root / guide, errors="replace")
        for line, token in cited_paths(text, bare_names=guide.rsplit("/", 1)[-1] == "AGENTS.md"):
            if not citation_resolves(token, guide, known):
                hits.append(f"{guide}:{line}: {token}")
    return hits


_FENCE = re.compile(r"^( *)(```+|~~~+).*?^ *\2[`~]*[ \t]*$", re.M | re.S)
_INLINE_CODE = re.compile(r"(`+)(?!`).*?(?<!`)\1(?!`)")
_MARKDOWN_LINK = re.compile(r"\]\(\s*<?([^)>\s]+)>?(?:\s+[\"'(][^\n]*?)?\)|^ {0,3}\[[^\]\n]+\]:\s*<?([^>\s]+)", re.M)
_HTML_LINK = re.compile(r"<(?:a|img|source)\b[^>]*?\s(?:href|src|srcset)=\"([^\"\s]+)\"")


def relative_links(text: str) -> list[tuple[int, str]]:
    """Every link and picture in a Markdown text that leads into the repo, by line, written in Markdown or HTML: no
    address, page anchor or code."""
    blank = _FENCE.sub(lambda fence: "\n" * fence.group().count("\n"), text)
    found: list[tuple[int, str]] = []
    for number, line in enumerate(blank.split("\n"), 1):
        shown = _INLINE_CODE.sub("", line)
        targets = [match.group(1) or match.group(2) for match in _MARKDOWN_LINK.finditer(shown)]
        found.extend(
            (number, target)
            for target in targets + _HTML_LINK.findall(shown)
            if not re.match(r"[a-zA-Z][a-zA-Z0-9+.-]*:|[#/]", target)
        )
    return found


def dangling_links(files: Collection[str], root: Path = ROOT) -> list[str]:
    """Links in the repo's own Markdown to a file or folder that is not in it, a moved or deleted one's old path."""
    known = set(files)
    for path in files:
        while path := posixpath.dirname(path):
            known.add(path)
    hits: list[str] = []
    for page in files:
        if not page.endswith(".md") or not (root / page).is_file():
            continue
        text = read(root / page, errors="replace")
        for line, target in relative_links(text):
            path = urllib.parse.unquote(re.split(r"[#?]", target, maxsplit=1)[0])
            if posixpath.normpath(posixpath.join(posixpath.dirname(page), path)) not in known | {"."}:
                hits.append(f"{page}:{line}: {target}")
    return hits


def studio_products(root: Path = ROOT) -> list[str]:
    """Every product, whatever its stage: the rules on code hold for all of them."""
    return list(catalog.products(root))


def slug_gaps(root: Path = ROOT) -> list[str]:
    """Products whose slug is not their name in lower case with hyphens. The slug names the folder, the targets and
    the page's address, so a second name for one product would need a lookup everywhere the two meet."""
    gaps: list[str] = []
    for slug, item in catalog.products(root).items():
        expected = re.sub(r"[^a-z0-9]+", "-", item["name"].lower()).strip("-")
        if slug != expected:
            gaps.append(f"{slug} is named {item['name']}: its slug is {expected}")
    return gaps


def preset_products(root: Path = ROOT) -> list[str]:
    """The studio parameter table, preset bank and modulation matrix apply to instruments and effects.
    A composer saves a score and tests its session recall."""
    return [slug for slug, item in catalog.products(root).items() if item.get("kind") != "composer"]


AGENTS_GUIDE = "AGENTS.md"
_PRODUCTS_LIST = re.compile(r"^- `products/`:\n((?:  - [^\n]*\n?)*)", re.M)
_PRODUCT_BULLET = re.compile(r"^  - `([^`]+)` — \S", re.M)


def product_list_gaps(root: Path = ROOT) -> list[str]:
    """Products in studio.json that AGENTS.md's `products/` list has no `<slug>` — description bullet for, and
    bullets there naming no product."""
    found = _PRODUCTS_LIST.search(read(root / AGENTS_GUIDE))
    if found is None:
        return [f"{AGENTS_GUIDE}: no '- `products/`:' list"]
    listed = _PRODUCT_BULLET.findall(found.group(1))
    products = studio_products(root)
    return [f"missing: {slug}" for slug in products if slug not in listed] + [
        f"not in studio.json: {slug}" for slug in listed if slug not in products
    ]


README = "README.md"
_IN_DEVELOPMENT = re.compile(r"^  - `([^`]+)` — .*\bin development\b", re.M)


def catalogue_fact_gaps(root: Path = ROOT) -> list[str]:
    """What README.md (how many products are released, a link to each, which are free, whether the others are on sale)
    and AGENTS.md's `products/` list (which are in development) say otherwise than studio.json and the site's switch
    for paid products."""
    products = catalog.products(root)
    released = {slug: item for slug, item in products.items() if catalog.stage(item) == catalog.RELEASED}
    readme = read(root / README)
    facts = [f"The studio makes {len(released)} plugins."]
    free = [item["name"] for item in released.values() if item.get("tier") == "free"]
    if len(free) > 1:
        facts.append(f"{', '.join(free[:-1])} and {free[-1]} are free to download")
    if paid := sum(catalog.is_sold(item) for item in released.values()):
        selling = "are" if catalog.paid_listed(root) else "aren't"
        facts.append(f"The other {paid} {selling} on sale")
    gaps = [f'{README}: say "{fact}"' for fact in facts if fact not in readme]
    gaps += [
        f"{README}: name {item['name']} beside the others, linked to products/{slug}, and what it does"
        for slug, item in released.items()
        if f"](products/{slug})" not in readme
    ]
    found = _PRODUCTS_LIST.search(read(root / AGENTS_GUIDE))
    said = set(_IN_DEVELOPMENT.findall(found.group(1))) if found else set()
    for slug, item in products.items():
        developing = catalog.stage(item) == catalog.DEVELOPMENT
        if developing and slug not in said:
            gaps.append(f'{AGENTS_GUIDE}: say "in development" in the bullet of {slug}')
        elif slug in said and not developing:
            gaps.append(f'{AGENTS_GUIDE}: drop "in development" from the bullet of {slug}')
    return gaps


# Git merges line by line: two pull requests that touch one line conflict even when their words don't overlap, so a
# line naming a whole module's headers conflicts whenever two pull requests each add a header to it. One header's
# sub-bullet, or one rule, fits well under the cap.
GUIDE_LINE_CAP = 600


def long_guide_lines(root: Path = ROOT) -> list[str]:
    """The guides' lines longer than GUIDE_LINE_CAP characters, each with its number, length and opening words."""
    return [
        f"{guide}:{number}: {len(line)} characters: {line.strip()[:60]}"
        for guide in (AGENTS_GUIDE, *(f"{folder}/{AGENTS_GUIDE}" for folder in ("modules", "cmake")))
        if (root / guide).is_file()
        for number, line in enumerate(read(root / guide).split("\n"), 1)
        if len(line) > GUIDE_LINE_CAP
    ]


CREDO_SOURCE = "docs/PRODUCT.md"
CREDO_COPIES = (AGENTS_GUIDE, "docs/HBA-Product-Brief.md", "docs/DESIGN.md")
_CREDO = re.compile(r"Invent first\. Engineer meticulously\. [^.*\n]+\.")


def credo_drift(root: Path = ROOT) -> list[str]:
    """Each missing or different copy of the product motto, with what it says."""

    def motto(rel: str) -> str | None:
        found = _CREDO.search(read(root / rel))
        return found.group(0) if found else None

    source = motto(CREDO_SOURCE)
    if source is None:
        return [f"{CREDO_SOURCE}: no 'Invent first. Engineer meticulously. ...' motto"]
    return [f"{rel}: {said or 'no motto'}" for rel in CREDO_COPIES if (said := motto(rel)) != source]


TRADEMARKS = "TRADEMARKS.md"
_MARKS_SECTION = re.compile(r"^## The marks\n(.*?)(?=^## |\Z)", re.M | re.S)


def _names(name: str, text: str) -> bool:
    return re.search(rf"(?<![\w-]){re.escape(name)}(?![\w-])", text) is not None


def _product_names(root: Path) -> dict[str, str]:
    """Each product's name, and each retired one's and its companion plug-ins' (a companion keyed
    `<slug>/<target>`): a mark outlives the product."""
    names = {slug: item["name"] for slug, item in catalog.products(root).items()}
    for slug, item in catalog.archive(root).items():
        names[slug] = item["name"]
        for target, companion in item.get("companions", {}).items():
            names[f"{slug}/{target}"] = companion["name"]
    return names


def trademark_gaps(root: Path = ROOT) -> list[str]:
    """Products, retired products and their companion plug-ins in studio.json whose names TRADEMARKS.md's "The
    marks" section does not claim."""
    marks = _MARKS_SECTION.search(read(root / TRADEMARKS))
    if marks is None:
        return [f"{TRADEMARKS}: no '## The marks' section"]
    return [f"{name} ({slug})" for slug, name in _product_names(root).items() if not _names(name, marks.group(1))]


STAGES_README = 'factory/release/README.md, "A product\'s stage"'


def stage_gaps(root: Path = ROOT) -> list[str]:
    """Products whose stage in studio.json is unknown, or whose fields don't fit it: an experiment is free, and only
    a released product has a price or a first edition."""
    gaps: list[str] = []
    for slug, item in catalog.products(root).items():
        try:
            stage = catalog.stage(item)
        except ValueError as error:
            gaps.append(str(error))
            continue
        if stage == catalog.EXPERIMENT and item.get("tier") != "free":
            gaps.append(f"{slug} is an experiment, which is always free: set its tier to free")
        if stage != catalog.RELEASED and ({"price", "firstEdition"} & set(item)):
            gaps.append(
                f"{slug} is in {stage}: remove its price and firstEdition, which only a released product "
                "has; set them in the pull request that removes its stage"
            )
    return gaps


_ARCHIVE_FIELDS = ("name", "bundle", "manufacturerCode", "pluginCode", "license", "finalRelease", "retired")
_COMPANION_FIELDS = ("name", "bundle", "pluginCode")


def archive_gaps(files: Collection[str], root: Path = ROOT) -> list[str]:
    """What is wrong with studio.json's archive of retired products: a field missing, a final release that is not
    one of the product's tags, its code still here, or one of its identifiers (slug, name, bundle ID, plug-in code,
    its companions' included) taken by a product."""
    products, retired = catalog.products(root), catalog.archive(root)

    def key(kind: str, value: str) -> tuple[str, str]:
        # A plug-in code is a four-character code, whose case counts; the rest a host or a person reads as one.
        return kind, value if kind == "plug-in code" else value.casefold()

    gaps: list[str] = []
    taken: dict[tuple[str, str], str] = {}
    for slug, item in products.items():
        for kind, value in (
            ("slug", slug),
            ("name", item.get("name", "")),
            ("bundle ID", item.get("bundle", "")),
            ("plug-in code", item.get("pluginCode", "")),
        ):
            taken[key(kind, value)] = slug
    for slug, item in retired.items():
        companions = item.get("companions", {})
        missing = [field for field in _ARCHIVE_FIELDS if field not in item] + [
            f"companions.{target}.{field}"
            for target, companion in companions.items()
            for field in _COMPANION_FIELDS
            if field not in companion
        ]
        if missing:
            gaps.append(
                f"archive.{slug} has no {', '.join(missing)}: copy each from the product's entry as it last "
                f"released ({STAGES_README})"
            )
        if not re.fullmatch(rf"{re.escape(slug)}/v\d+\.\d+\.\d+", item.get("finalRelease", "")):
            gaps.append(
                f"archive.{slug}.finalRelease is {item.get('finalRelease')!r}: name its last release's tag, "
                f"{slug}/vX.Y.Z"
            )
        if not re.fullmatch(r"\d{4}-\d{2}-\d{2}", item.get("retired", "")):
            gaps.append(f"archive.{slug}.retired is {item.get('retired')!r}: give the date it was retired, YYYY-MM-DD")
        if any(path.startswith(f"products/{slug}/") for path in files):
            gaps.append(
                f"products/{slug}/ is still here, but {slug} is retired: delete it; its final release's tag, "
                f"{item.get('finalRelease')}, keeps the code"
            )
        identities = [
            ("slug", slug),
            ("name", item.get("name", "")),
            ("bundle ID", item.get("bundle", "")),
            ("plug-in code", item.get("pluginCode", "")),
        ]
        for companion in companions.values():
            identities += [
                ("name", companion.get("name", "")),
                ("bundle ID", companion.get("bundle", "")),
                ("plug-in code", companion.get("pluginCode", "")),
            ]
        for kind, value in identities:
            if value and (holder := taken.get(key(kind, value))):
                gaps.append(
                    f"{holder} takes the {kind} {value}, which retired {slug} used: an identifier is retired "
                    "for good, so hosts never load a new plug-in as the old one; choose another"
                )
    return gaps


def former_name_gaps(root: Path = ROOT) -> list[str]:
    """Where factory/release/former-names.json names no current product, or a product in studio.json, present or
    retired, takes an identifier a renamed product had before: a slug, name, bundle ID or plug-in code."""
    products, retired = catalog.products(root), catalog.archive(root)
    taken: dict[tuple[str, str], str] = {}
    for slug, item in [*retired.items(), *products.items()]:
        for kind, value in (
            ("slug", slug),
            ("name", item["name"].casefold()),
            ("bundle ID", item["bundle"].casefold()),
            ("plug-in code", item["pluginCode"]),
        ):
            taken[kind, value] = slug
    gaps: list[str] = []
    for slug, records in catalog.former(root).items():
        if slug not in products and slug not in retired:
            gaps.append(f"{slug} is not in studio.json: key its former names by the slug it has now")
        for record in records:
            for kind, value in (
                ("slug", record["slug"]),
                ("name", record["name"].casefold()),
                ("bundle ID", record.get("bundle", "").casefold()),
                ("plug-in code", record.get("pluginCode", "")),
            ):
                holder = taken.get((kind, value))
                if value and holder is not None:
                    gaps.append(
                        f"{holder} takes the {kind} {value}, which {slug} had before it was renamed: its old "
                        "releases and sessions still name it; choose another"
                    )
                elif value:
                    taken[kind, value] = slug
    return gaps


_FORMATS = re.compile(r"^\s*FORMATS\s+([^)\n]+)", re.M)
# What each plug-in lists last in its FORMATS: AAX only in a build that asks for it with HBA_AAX
# (cmake/StudioProduct.cmake). A release builds none: it packs the signed ones it is given (release.yml).
AAX_FORMAT = "${HBA_aax_format}"

# The oldest Windows each JUCE runs on: the Windows deployment target its README states. Visage asks for Windows 10
# (WINVER 0x0A00), and the linker's subsystem version (6.00) asks for less, so JUCE's is the one that binds.
JUCE_WINDOWS_MINIMUM = {"9.0.7": "10 version 1607"}


def platform_requirement_gaps(files: Collection[str], root: Path = ROOT) -> list[str]:
    """Where studio.json's platforms, which every plug-in page prints as its system requirements, say other
    than what the build makes and the release workflow tests: the macOS deployment target and architectures,
    the oldest Windows the pinned JUCE runs on, the runner each package is built and tested on, the Linux
    archive's name, and the plug-in formats."""
    studio = catalog.studio(root)
    platforms = studio["platforms"]
    macos, linux = platforms["macos"], platforms["linux"]
    gaps: list[str] = []
    for slug in studio["products"]:
        text = read(root / "products" / slug / "CMakeLists.txt")
        target = re.search(r'CMAKE_OSX_DEPLOYMENT_TARGET\s+"(\d+)(?:\.0)*"', text)
        if target is None or target.group(1) != macos["minimum"]:
            gaps.append(
                f"products/{slug}/CMakeLists.txt: CMAKE_OSX_DEPLOYMENT_TARGET is not macOS "
                f"{macos['minimum']}, the minimum studio.json's platforms.macos states"
            )
    presets = json.loads(read(root / "cmake/native-presets.json"))["configurePresets"]
    release = next(p for p in presets if p["name"] == "release")["cacheVariables"]
    if release.get("CMAKE_OSX_ARCHITECTURES", "").split(";") != macos["architectures"]:
        gaps.append(
            "cmake/native-presets.json: the release preset's CMAKE_OSX_ARCHITECTURES is not "
            f"{';'.join(macos['architectures'])}, the architectures of studio.json's platforms.macos"
        )
    juce = re.search(r"NAME JUCE\s+VERSION (\S+)", read(root / STUDIO_DEPENDENCIES))
    version = juce.group(1) if juce else "(no version found)"
    if version not in JUCE_WINDOWS_MINIMUM:
        gaps.append(
            f"{STUDIO_DEPENDENCIES}: JUCE {version} has no row in repo_rules.JUCE_WINDOWS_MINIMUM. Add the "
            "Windows deployment target its README states, and set studio.json's platforms.windows.minimum "
            "to it"
        )
    elif platforms["windows"]["minimum"] != JUCE_WINDOWS_MINIMUM[version]:
        gaps.append(
            f"studio.json: platforms.windows.minimum is not {JUCE_WINDOWS_MINIMUM[version]}, the oldest "
            f"Windows JUCE {version} runs on"
        )
    workflow = read(root / ".github/workflows/release.yml")
    matrix = re.search(r"^\s+os: \[([^\]]+)\]", workflow, re.M)
    runners = sorted(p["runner"] for p in platforms.values())
    if matrix is None or sorted(s.strip() for s in matrix.group(1).split(",")) != runners:
        gaps.append(
            f".github/workflows/release.yml: the package matrix is not {', '.join(runners)}, the runners "
            "studio.json's platforms build and test on"
        )
    if not (root / f"cmake/{linux['runner']}-packages.txt").is_file():
        gaps.append(
            f"cmake/{linux['runner']}-packages.txt is missing: the Linux runner of studio.json's "
            "platforms.linux installs its packages from it"
        )
    distro = linux["runner"].replace("-", ":", 1)
    if distro not in [d["image"] for d in linux["runsOn"]]:
        gaps.append(
            f"studio.json's platforms.linux.runsOn doesn't name {distro}, the system the release is built and tested on"
        )
    archive = f"-{linux['runner']}-{'-'.join(linux['architectures'])}.tar.gz"
    if archive not in read(root / "factory/release/release.py"):
        gaps.append(
            f"factory/release/release.py: the Linux archive is not named *{archive} after studio.json's platforms.linux"
        )
    offered = {f for p in platforms.values() for f in p["formats"]}
    if any("AU" in p["formats"] for key, p in platforms.items() if key != "macos"):
        gaps.append("studio.json: only platforms.macos can list AU; JUCE builds Audio Units only on macOS")
    studio_product_cmake = root / "cmake/StudioProduct.cmake"
    wraps_clap = studio_product_cmake.is_file() and "hba_clap_plugins" in read(studio_product_cmake)
    for name in sorted(
        f for f in files if f.startswith("products/") and f.endswith("/CMakeLists.txt") and (root / f).is_file()
    ):
        text = read(root / name)
        built: set[str] = set()
        for match in _FORMATS.finditer(text):
            built.update(match.group(1).split())
        built.discard(AAX_FORMAT)
        if wraps_clap and re.search(r"\bhba_(?:product|clap_plugins)\s*\(", text):
            built.add("CLAP")
        if built - offered:
            gaps.append(
                f"{name}: builds {', '.join(sorted(built - offered))}, which no platform in "
                "studio.json's platforms lists in its formats"
            )
        if built & set(studio["formatsNotOffered"]):
            gaps.append(
                f"{name}: builds {', '.join(sorted(built & set(studio['formatsNotOffered'])))}, which "
                "studio.json's formatsNotOffered says isn't offered"
            )
    return gaps


# The Pro Tools categories an effect can file itself under: JUCE 9.0.7's AAX_CATEGORY names (_juce_aax_categories_to_int
# in JUCEUtils.cmake) but None, which lists it nowhere, the two generators, which are instruments, WrappedPlugin, and
# MIDIEffect, which JUCE gives a plug-in with no audio.
AAX_EFFECT_CATEGORIES = (
    "EQ",
    "Dynamics",
    "PitchShift",
    "Reverb",
    "Delay",
    "Modulation",
    "Harmonic",
    "NoiseReduction",
    "Dither",
    "SoundField",
    "Effect",
)
AAX_INSTRUMENT_CATEGORY = "SWGenerators"
_JUCE_ADD_PLUGIN = re.compile(r"(?m)^[ \t]*juce_add_plugin\((\w+)\s")


def aax_gaps(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    """Where a product's plug-in would build no AAX when HBA_AAX asks for one, or would land in the wrong Pro Tools
    menu: each juce_add_plugin lists ${HBA_aax_format} last in its FORMATS and names its AAX_CATEGORY, SWGenerators
    alone for an instrument (IS_SYNTH TRUE) and an effect's own categories otherwise, each a menu Pro Tools lists it
    in. Every AAX reports studio.json's aaxManufacturerCode."""
    gaps: list[str] = []
    code = catalog.studio(root).get("aaxManufacturerCode", "")
    if not (isinstance(code, str) and re.fullmatch(r"[ -~]{4}", code)):
        gaps.append(f"studio.json: aaxManufacturerCode is {code!r}, not the four characters Avid registered")
    for slug in slugs:
        for path in sorted(
            f
            for f in files
            if f.startswith(f"products/{slug}/") and f.endswith("CMakeLists.txt") and (root / f).is_file()
        ):
            text = _strip_cmake_comments(read(root / path))
            for call in _JUCE_ADD_PLUGIN.finditer(text):
                depth, end = 1, call.end()
                while depth and end < len(text):
                    depth += {"(": 1, ")": -1}.get(text[end], 0)
                    end += 1
                arguments = text[call.end() : end - 1]
                where = f"{path}: {call[1]}"
                formats = re.search(r"\bFORMATS\s+([^\n)]*)", arguments)
                if formats is None or formats[1].split()[-1:] != [AAX_FORMAT]:
                    gaps.append(f"{where} does not list {AAX_FORMAT} last in its FORMATS")
                category = re.search(r"\bAAX_CATEGORY((?:\s+(?![A-Z0-9_]+\b)\S+)+)", arguments)
                filed = category[1].split() if category else []
                named = [token.removeprefix("AAX_ePlugInCategory_") for token in filed]
                instrument = re.search(r"\bIS_SYNTH\s+TRUE\b", arguments) is not None
                if not named:
                    gaps.append(f"{where} names no AAX_CATEGORY")
                elif instrument and named != [AAX_INSTRUMENT_CATEGORY]:
                    gaps.append(
                        f"{where} is an instrument filed as {' '.join(filed)}, not "
                        f"AAX_ePlugInCategory_{AAX_INSTRUMENT_CATEGORY} alone"
                    )
                elif not instrument:
                    gaps.extend(
                        f"{where} is an effect filed as {token}, which is no effect's category"
                        for token, name in zip(filed, named)
                        if name not in AAX_EFFECT_CATEGORIES
                    )
    return gaps


def parameter_reference_gaps(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    """What keeps each product's web manual from listing a parameter reference its tests generate from its
    parameter table: products/<slug>/docs/parameters.json, and a built test that calls checkParameterReference, as
    HBA_PARAMETER_REFERENCE_TESTS (hba/core/test/parameter_reference.h) does."""
    gaps: list[str] = []
    for slug in slugs:
        prefix = f"products/{slug}/"
        reference = f"{prefix}docs/parameters.json"
        if reference not in files:
            gaps.append(f"{slug}: no {reference}")
        else:
            try:
                data = json.loads(read(root / reference))
            except (OSError, ValueError) as error:
                gaps.append(f"{slug}: {reference} does not read as JSON ({error})")
            else:
                if data.get("product") != slug or not data.get("parameters"):
                    gaps.append(f"{slug}: {reference} names another product or lists no parameters")
        tests = [
            path
            for path in sorted(files)
            if path.startswith(f"{prefix}tests/")
            and path.endswith(".cpp")
            and re.search(
                r"\b(checkParameterReference|HBA_PARAMETER_REFERENCE_TESTS)\b",
                strip_c(read(root / path, errors="replace")),
            )
        ]
        if not tests:
            gaps.append(f"{slug}: no test under {prefix}tests compares {reference} with the table")
        builds = "\n".join(
            read(root / path, errors="replace")
            for path in sorted(files)
            if path.startswith(prefix) and path.endswith("CMakeLists.txt")
        )
        gaps += [f"{slug}: no CMakeLists.txt builds {path}" for path in tests if posixpath.basename(path) not in builds]
    return gaps


# The products whose every parameter has its sentence: one line, true of the DSP, on what the control does to the
# sound, kept in the product's core param_help.h beside its parameter table. The table writes it into
# docs/parameters.json for the manual, and the editor shows it on hover and gives it to a screen reader. One on the
# first list keeps every sentence; every other product is on the second, still to do, so a new product joins one of
# them and a product leaves the first only by an edit here.
DESCRIBED_PRODUCTS = (
    "lumenverb",
    "backplane",
    "vitrelith",
    "phase-weld",
    "resolvent",
    "orbit-tension",
    "peak-mantle",
    "drive-braid",
    "skewline",
    "cutline",
    "kick-stencil",
    "diptych",
    "nitride",
    "kindred",
    "subprint",
    "livecut-redux",
    "pole-field",
    "prism-vein",
    "hitglide",
    "sendust",
    "hatflux",
    "isotidal",
    "hba-3x12",
    "strike-body",
    "hba-g96",
    "torus-glide",
    "tract-form",
    "hba-2x9",
    "varactor",
    "kymogram",
    "stage",
    "wakefield",
    "timeslip",
    "apside",
)
DESCRIPTIONS_TO_DO: tuple[str, ...] = ()
DESCRIPTION_MAX_CHARS = 120


def _reference_parameters(slug: str, root: Path) -> list[dict]:
    try:
        data = json.loads(read(root / f"products/{slug}/docs/parameters.json"))
    except (OSError, ValueError):
        return []
    return list(data.get("parameters") or [])


def description_gaps(
    slugs: Iterable[str], described: Collection[str], to_do: Collection[str], root: Path = ROOT
) -> list[str]:
    """A described product's parameters with no sentence, a product on neither list or on both, a to-do product
    that has them all, a listed name that is no product, and a sentence that is not one short sentence of its own."""
    slugs = list(slugs)
    gaps = [
        f"{name}: listed in {where} but not a product"
        for where, names in (("DESCRIBED_PRODUCTS", described), ("DESCRIPTIONS_TO_DO", to_do))
        for name in names
        if name not in slugs
    ]
    for slug in slugs:
        parameters = _reference_parameters(slug, root)
        missing = [str(p.get("id")) for p in parameters if not p.get("description")]
        if slug in described and slug in to_do:
            gaps.append(f"{slug}: on both DESCRIBED_PRODUCTS and DESCRIPTIONS_TO_DO")
        elif slug not in described and slug not in to_do:
            gaps.append(
                f"{slug}: on neither list; describe every parameter and add it to DESCRIBED_PRODUCTS, "
                "or add it to DESCRIPTIONS_TO_DO"
            )
        if slug in described and (missing or not parameters):
            gaps.append(f"{slug}: no sentence for {', '.join(missing) or 'any parameter'}")
        if slug in to_do and slug not in described and parameters and not missing:
            gaps.append(f"{slug}: every parameter has its sentence; move it to DESCRIBED_PRODUCTS")
        for p in parameters:
            text = str(p.get("description") or "")
            if not text:
                continue
            where = f"{slug}: {p.get('id')}'s sentence"
            if not text.endswith(".") or ". " in text:
                gaps.append(f"{where} is not one sentence ending in a full stop")
            if len(text) > DESCRIPTION_MAX_CHARS:
                gaps.append(f"{where} is {len(text)} characters, over {DESCRIPTION_MAX_CHARS}")
            name = str(p.get("name") or "")
            if name and text.lower().startswith(name.lower()):
                gaps.append(f"{where} begins with its name")
    return gaps


def tail_test_gaps(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    """Products whose processor reports a tail to the host with no test under products/<slug>/tests calling
    getTailLengthSeconds() or the engine's tailSeconds()."""
    gaps: list[str] = []
    for slug in slugs:
        prefix = f"products/{slug}/"
        sources = [
            path
            for path in sorted(files)
            if path.startswith(prefix)
            and not path.startswith(f"{prefix}tests/")
            and Path(path).suffix in _C_SUFFIXES
            and (root / path).is_file()
        ]
        if not any(
            re.search(
                r"\bgetTailLengthSeconds\s*\(\s*\)\s*const\s*override\b",
                strip_c(read(root / path, errors="replace")),
            )
            for path in sources
        ):
            continue
        tests = [
            path
            for path in sorted(files)
            if path.startswith(f"{prefix}tests/") and path.endswith(".cpp") and (root / path).is_file()
        ]
        if not any(
            re.search(
                r"\b(getTailLengthSeconds|tailSeconds)\s*\(",
                strip_c(read(root / path, errors="replace")),
            )
            for path in tests
        ):
            gaps.append(f"{slug}: no test under {prefix}tests checks the tail it reports")
    return gaps


def idle_repaint_gaps(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    """Products with scripted editor sessions but no tests/ui/scripts/idle.txt holding a `still` line, the
    harness command that fails when an idle editor (no note, pointer still) redraws anything."""
    gaps: list[str] = []
    for slug in slugs:
        scripts = f"products/{slug}/tests/ui/scripts/"
        if not any(path.startswith(scripts) and path.endswith(".txt") for path in files):
            continue
        idle = f"{scripts}idle.txt"
        if idle not in files or not (root / idle).is_file():
            gaps.append(f"{slug}: no {idle}")
        elif not re.search(r"^\s*still\b", read(root / idle), re.M):
            gaps.append(f"{idle}: no `still N` line")
    return gaps


_SCRIPT_FOCUS = re.compile(r"^[ \t]*(focus[ \t]+(-?\d+)(?:[ \t]+(-?\d+))?)", re.M)


def _enum_values(code: str, name: str) -> dict[str, int]:
    """The members of a C++ `enum class`, each with its number; empty when the code has no such enum."""
    found = re.search(rf"\benum class {re.escape(name)}\b[^{{;]*\{{([^}}]*)\}}", code)
    values: dict[str, int] = {}
    for entry in found[1].split(",") if found else []:
        member, _, given = entry.partition("=")
        if member.strip():
            values[member.strip()] = int(given, 0) if given.strip() else max(values.values(), default=-1) + 1
    return values


def _int_constant(code: str, value: str) -> int | None:
    """What a C++ integer expression comes to: a number, a `constexpr int` by name or an enum member cast to int."""
    value = value.strip()
    if value.isdigit():
        return int(value)
    if cast := re.fullmatch(r"static_cast<int>\((\w+)::(\w+)\)", value):
        return _enum_values(code, cast[1]).get(cast[2])
    defined = re.search(rf"\bconstexpr int {re.escape(value)}\s*=\s*([^;]+);", code)
    return _int_constant(code, defined[1]) if defined else None


def script_page_gaps(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    """`focus PAGE [TAB]` lines in products/<slug>/tests/ui naming a page the product's Focus does not have, a tab past
    Motion's last (Responses, one after the matrix) or a tab on a page that takes none. The editor shows the nearest
    page it has, so the script checks that one again and passes. Where an editor's own setFocus gives its stations
    tabs, those are not read."""
    gaps: list[str] = []
    for slug in slugs:
        prefix = f"products/{slug}/"
        asked = [
            (f"{path}:{text.count(chr(10), 0, line.start(1)) + 1}: {line[1]}", int(line[2]), int(line[3] or 0))
            for path in sorted(files)
            if path.startswith(f"{prefix}tests/ui/") and path.endswith(".txt") and (root / path).is_file()
            for text in [read(root / path)]
            for line in _SCRIPT_FOCUS.finditer(text)
        ]
        if not asked:
            continue
        code = "\n".join(
            strip_c(read(root / path, errors="replace"))
            for path in sorted(files)
            if path.startswith((f"{prefix}ui/src/", f"{prefix}core/include/"))
            and path.endswith((".h", ".cpp"))
            and (root / path).is_file()
        )
        pages = _enum_values(code, "Focus")
        matrix = re.search(r"\.matrixTab\s*=\s*([^,}]+)", code)
        if matrix:
            tab = _int_constant(code, matrix[1])
            last_tab = None if tab is None else tab + 1
        else:
            last_tab = max(_enum_values(code, "MotionTab").values(), default=None)
        if "motion" not in pages or last_tab is None:
            gaps.append(f"{slug}: no `enum class Focus` with a motion page, or no `.matrixTab`, read in {prefix}ui/src")
            continue
        last_page = max(pages.values())
        only_motion_has_tabs = re.search(r"::setFocus\(int focus, int tab\)\s*\{\s*impl_->context\.show\(", code)
        for where, page, tab in asked:
            if not 0 <= page <= last_page:
                gaps.append(f"{where}: the pages are 0 to {last_page}")
            elif page == pages["motion"] and not 0 <= tab <= last_tab:
                gaps.append(f"{where}: Motion's tabs are 0 to {last_tab}")
            elif page != pages["motion"] and tab and only_motion_has_tabs:
                gaps.append(f"{where}: page {page} has no tabs")
    return gaps


def mono_to_stereo_gaps(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    """Effects (built as an AU MusicEffect) with no test under products/<slug>/tests playing a mono track onto a
    stereo output through hba::host::playMonoToStereo."""
    gaps: list[str] = []
    for slug in slugs:
        prefix = f"products/{slug}/"
        builds = [
            path
            for path in sorted(files)
            if path.startswith(prefix) and path.endswith("CMakeLists.txt") and (root / path).is_file()
        ]
        if not any(
            re.search(
                r"\bAU_MAIN_TYPE\s+kAudioUnitType_MusicEffect\b",
                read(root / path, errors="replace"),
            )
            for path in builds
        ):
            continue
        tests = [
            path
            for path in sorted(files)
            if path.startswith(f"{prefix}tests/") and path.endswith(".cpp") and (root / path).is_file()
        ]
        if not any(
            re.search(r"\bplayMonoToStereo\s*\(", strip_c(read(root / path, errors="replace"))) for path in tests
        ):
            gaps.append(f"{slug}: no test under {prefix}tests plays a mono track onto a stereo output")
    return gaps


def bypass_meter_gaps(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    """Effects (built as an AU MusicEffect) whose sources play the host's bypass (processBlockBypassed) with no test
    under products/<slug>/tests metering it through hba::host::meterBypassed."""
    gaps: list[str] = []
    for slug in slugs:
        prefix = f"products/{slug}/"
        mine = [path for path in sorted(files) if path.startswith(prefix) and (root / path).is_file()]
        if not any(
            path.endswith("CMakeLists.txt")
            and re.search(
                r"\bAU_MAIN_TYPE\s+kAudioUnitType_MusicEffect\b",
                read(root / path, errors="replace"),
            )
            for path in mine
        ):
            continue
        sources = [path for path in mine if not path.startswith(f"{prefix}tests/") and path.endswith((".cpp", ".h"))]
        if not any(
            re.search(r"\bprocessBlockBypassed\s*\(", strip_c(read(root / path, errors="replace"))) for path in sources
        ):
            continue
        tests = [path for path in mine if path.startswith(f"{prefix}tests/") and path.endswith(".cpp")]
        if not any(
            re.search(
                r"\bmeterBypassed\s*(?:<[^<>]*>)?\s*\(",
                strip_c(read(root / path, errors="replace")),
            )
            for path in tests
        ):
            gaps.append(f"{slug}: no test under {prefix}tests meters its host bypass")
    return gaps


MIDI_LEARN_CORE = "modules/core/include/hba/core/midi_learn.h"
_RESERVED_CONSTANT = re.compile(r"\binline\s+const\s+MidiLearn::Reserved\s+(k\w+)\s*\{\s*(\d+)\s*,")
_LEARN_MEMBER = re.compile(r"\bMidiLearn\s+learn_\s*\{\s*\*\s*this\s*,\s*\{([^{}]*)\}")
_SINK_HANDLER = re.compile(
    r"\bvoid\s+(onModWheel|onSustain|onTimbre)\s*\([^)]*\)\s*(?:const\s*)?(?:noexcept\s*)?"
    r"(?:override\s*)?(?:final\s*)?\{(.*?)\}",
    re.S,
)
_SINK_CC = {"onModWheel": 1, "onSustain": 64, "onTimbre": 74}
_SUSTAIN_TEST = re.compile(r"\bisSustainPedal(?:On|Off)?\s*\(")
_CONTROLLER_TEST = re.compile(r"\bgetControllerNumber\s*\(\s*\)\s*==\s*(\d+)|\bisControllerOfType\s*\(\s*(\d+)\s*\)")
_RESERVED_RANGE = re.compile(r"\breserveRange\s*<\s*(\d+)\s*,\s*(\d+)\s*>\s*\(")


def played_controller_gaps(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    """Products whose MIDI learn reserves other controllers than their processor plays: the hba::core constants in
    the `learn_` member against the MidiExpressionParser sink's handlers with a body (onModWheel CC 1, onSustain
    CC 64, onTimbre CC 74, noexcept or not), sustain-pedal tests, getControllerNumber() == N and
    isControllerOfType(N), and the shared CC1 wheel routing in the plug-in's sources and its core."""
    core = strip_c(read(root / MIDI_LEARN_CORE))
    constants = {name: int(cc) for name, cc in _RESERVED_CONSTANT.findall(core)}
    never_learned = {cc for first, last in _RESERVED_RANGE.findall(core) for cc in range(int(first), int(last) + 1)}
    gaps: list[str] = []
    for slug in slugs:
        sources = [
            path
            for path in sorted(files)
            if path.startswith((f"products/{slug}/plugin/src/", f"products/{slug}/src/", f"products/{slug}/core/"))
            and Path(path).suffix in _C_SUFFIXES
            and (root / path).is_file()
        ]
        reserved: set[int] | None = None
        played: dict[int, str] = {}
        for path in sources:
            code = strip_c(read(root / path, errors="replace"))
            if member := _LEARN_MEMBER.search(code):
                names = re.findall(r"\b(k\w+)\b", member.group(1))
                unknown = [name for name in names if name not in constants]
                if unknown:
                    gaps.append(f"{slug}: {path} reserves {', '.join(unknown)}, not a constant of {MIDI_LEARN_CORE}")
                reserved = {constants[name] for name in names if name in constants}
            for handler, body in _SINK_HANDLER.findall(code):
                if body.strip():
                    played.setdefault(_SINK_CC[handler], f"{path} {handler}")
            if re.search(r"\blearn_\s*\.\s*wheel\s*\(", code):
                played.setdefault(1, f"{path} learn_.wheel")
            if _SUSTAIN_TEST.search(code):
                played.setdefault(64, f"{path} sustain pedal")
            for number, of_type in _CONTROLLER_TEST.findall(code):
                cc = number or of_type
                played.setdefault(
                    int(cc), f"{path} getControllerNumber() == {cc}" if number else f"{path} isControllerOfType({cc})"
                )
        if reserved is None:
            gaps.append(f"{slug}: no `hba::host::MidiLearn learn_{{*this, {{...}}}}` member in its plug-in sources")
            continue
        for cc, where in sorted(played.items()):
            if cc not in reserved and cc not in never_learned:
                gaps.append(f"{slug}: plays CC {cc} ({where}) but learn_ does not reserve it")
        gaps += [
            f"{slug}: learn_ reserves CC {cc}, which nothing in its MIDI handling plays"
            for cc in sorted(reserved - played.keys())
        ]
    return gaps


SHARED_PROCESSOR_TESTS = (
    "ProgramListTests.cpp",
    "AboutTests.cpp",
    "MidiLearnTests.cpp",
    "HostFormatTests.cpp",
    "UndoTests.cpp",
)
STUDIO_PROJECT_CMAKE = "cmake/StudioProject.cmake"
_PRODUCT_TESTS_MACRO = re.compile(r"\bmacro\s*\(\s*hba_product_tests\b(.*?)\bendmacro\s*\(", re.S)


def shared_processor_test_gaps(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    """Products whose build runs none of a shared processor test: hba_product_tests (cmake/StudioProject.cmake)
    builds each one against the plug-in, and a product with its own test target names each file under
    modules/plugin-host/tests."""
    project = root / STUDIO_PROJECT_CMAKE
    macro = _PRODUCT_TESTS_MACRO.search(_strip_cmake_comments(read(project)) if project.is_file() else "")
    shared = macro.group(1) if macro else ""
    gaps: list[str] = []
    for slug in slugs:
        builds = "\n".join(
            _strip_cmake_comments(read(root / path, errors="replace"))
            for path in sorted(files)
            if path.startswith(f"products/{slug}/") and path.endswith("CMakeLists.txt") and (root / path).is_file()
        )
        if re.search(r"\bhba_product_tests\s*\(", builds) and re.search(r"\bhba_product_plugin\s*\(", builds):
            gaps += [
                f"{slug}: hba_product_tests in {STUDIO_PROJECT_CMAKE} does not build modules/plugin-host/tests/{name}"
                for name in SHARED_PROCESSOR_TESTS
                if f"modules/plugin-host/tests/{name}" not in shared
            ]
            continue
        gaps += [
            f"{slug}: no test target builds modules/plugin-host/tests/{name}"
            for name in SHARED_PROCESSOR_TESTS
            if f"modules/plugin-host/tests/{name}" not in builds
        ]
    return gaps


def unlisted_module_headers(files: Collection[str], root: Path = ROOT) -> list[str]:
    """Headers under a module's include/ that its CMakeLists.txt leaves out, in a module whose CMakeLists.txt names its
    headers at all (modules/core and modules/dsp name none): an IDE's project shows only what a target names."""
    gaps: list[str] = []
    for cmake in sorted(p for p in files if re.fullmatch(r"modules/[^/]+/CMakeLists\.txt", p)):
        module = cmake[: -len("CMakeLists.txt")]
        if not (root / cmake).is_file():
            continue
        listed = _strip_cmake_comments(read(root / cmake))
        headers = sorted(
            p
            for p in files
            if p.startswith(module + "include/") and Path(p).suffix in {".h", ".hpp"} and "/third_party/" not in p
        )
        if any(h[len(module) :] in listed for h in headers):
            gaps += [f"{h}: not in {cmake}" for h in headers if h[len(module) :] not in listed]
    return gaps


# What every editor source reads: the kit's model, and a product's list of the names it changed.
LIGHT_HEADERS = re.compile(r"modules/visage-ui/include/hba/kit/model\.h|products/[^/]+/core/include/[^/]+/renamed\.h")


def json_in_light_headers(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """The LIGHT_HEADERS that reach the JSON library, each with the header that includes it."""
    headers = {p.split("/include/", 1)[1]: p for p in files if "/include/" in p and Path(p).suffix == ".h"}
    hits: list[str] = []
    for light in sorted(p for p in headers.values() if LIGHT_HEADERS.fullmatch(p)):
        seen, pending = {light}, [light]
        while pending:
            header = pending.pop()
            includes = re.findall(
                r'^\s*#\s*include\s*[<"]([^">]+)[">]', (root / header).read_text(encoding="utf-8"), re.M
            )
            if any(include.startswith("nlohmann/") for include in includes):
                hits.append(f"{light}: through {header}")
            reached = {headers[include] for include in includes if include in headers} - seen
            seen |= reached
            pending += sorted(reached)
    return hits


def shipped_probe_hits(files: Iterable[str]) -> list[str]:
    """Test probes on a module's shipped include path, where a plug-in's own code could include them."""
    return sorted(p for p in files if re.fullmatch(r"modules/[^/]+/(?:core/)?include/.*_probe\.h", p))


# A shared target and one that already brings it in, named in the same link: the second says it all.
REDUNDANT_LINKS = (("hba_studio_kit", "hba_visage_ui"), ("hba_plugin_host_headers", "hba_studio_ui"))


def redundant_link_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    hits: list[str] = []
    for path in sorted(p for p in files if re.fullmatch(r"products/.+/CMakeLists\.txt", p)):
        if not (root / path).is_file():
            continue
        text = _strip_cmake_comments(read(root / path))
        for link in re.finditer(r"\btarget_link_libraries\s*\(\s*([\w-]+)([^)]*)\)", text):
            names = set(link.group(2).split())
            hits += [
                f"{path}: {link.group(1)} links {inner} beside {outer}, which brings it in"
                for outer, inner in REDUNDANT_LINKS
                if outer in names and inner in names
            ]
    return hits


# What a product offers from the host or the kit that no shared test can hold it to, as each needs the product's own
# sound: a bounce must play something its Quality changes, and a Mutate is measured by the product's own render. The
# product's tests call the feature's probes instead.
_OFFERS_RENDER_QUALITY = re.compile(r"\bhba::host::RenderQuality\s+renderQuality\s*\{")
# A parameter's Mutate share: mutates(share), or a spec's .mutate set to anything but a literal zero (a helper such as
# Cutline's hit(spec, share) passes it through a variable).
_MARKS_MUTATE = re.compile(r"\bmutates\s*\(|\.\s*mutate\s*=(?!=)(?!\s*0(?:\.0*)?[fF]?(?![\w.]))")
# A model whose WAV pad renders the sound as it is set now.
_DRAGS_WAV = re.compile(r"\bvoid\s+prepareWavBounce\s*\([^)]*\)\s*override\b")
FEATURE_PROBES: dict[str, tuple[str, ...]] = {
    "ON RENDER": ("compareRenderQuality", "checkRenderQualitySession"),  # hba/host/render_quality_probe.h
    "Mutate": ("probeMutate",),  # hba/host/mutate_probe.h
    "a WAV to drag out": ("probeWheelExport",),  # hba/host/wheel_export_probe.h
}


def _discovered_sources(cmake: str) -> set[str]:
    text = _strip_cmake_comments(cmake)
    discovered = set(re.findall(r"\bcatch_discover_tests\s*\(\s*([^\s)]+)", text))
    return {
        source.strip('"')
        for target, sources in re.findall(r"\b(?:add_executable|target_sources)\s*\(\s*([^\s)]+)([^)]*)\)", text)
        if target in discovered
        for source in sources.split()
    }


def feature_probe_gaps(
    slugs: Iterable[str], files: Collection[str], root: Path = ROOT, *, executed: set[str] | None = None
) -> list[str]:
    """Products missing the shared ON RENDER, Mutate, WAV export or CLAP probes for features they offer."""
    gaps: list[str] = []
    for slug in slugs:
        prefix = f"products/{slug}/"
        code = {
            path: strip_c(read(root / path, errors="replace"))
            for path in sorted(files)
            if path.startswith(prefix) and Path(path).suffix in _C_SUFFIXES and (root / path).is_file()
        }
        builds = {
            str(Path(path).parent): _discovered_sources(read(root / path, errors="replace"))
            for path in sorted(files)
            if path.startswith(f"{prefix}tests/") and path.endswith("CMakeLists.txt") and (root / path).is_file()
        }
        built = [
            text
            for path, text in code.items()
            if path.startswith(f"{prefix}tests/")
            and any(
                path.startswith(f"{folder}/") and path.removeprefix(f"{folder}/") in listed
                for folder, listed in builds.items()
            )
        ]
        offers = [
            feature
            for feature, found in (
                (
                    "ON RENDER",
                    any(
                        _OFFERS_RENDER_QUALITY.search(text)
                        for path, text in code.items()
                        if not path.startswith(f"{prefix}tests/")
                    ),
                ),
                (
                    "Mutate",
                    any(_MARKS_MUTATE.search(text) for path, text in code.items() if path.startswith(f"{prefix}core/")),
                ),
                (
                    "a WAV to drag out",
                    any(_DRAGS_WAV.search(text) for path, text in code.items() if path.startswith(f"{prefix}plugin/")),
                ),
            )
            if found
        ]
        for feature in offers:
            for probe in FEATURE_PROBES[feature]:
                if not any(re.search(rf"\b{probe}\s*[<(]", text) for text in built):
                    gaps.append(f"{slug}: offers {feature}, but no test its tests/CMakeLists.txt builds calls {probe}")
                elif executed is not None and probe not in executed:
                    gaps.append(
                        f"{slug}: {feature} did not run {probe}. Restore its case in Catch discovery and run it"
                    )
        if "ON RENDER" in offers and executed is not None and "clapQuality" not in executed:
            gaps.append(f"{slug}: the CLAP host did not check quality recall during playback")

        if any(
            "::infinity" in body
            for path, text in code.items()
            if "::infinity" in text and not path.startswith(f"{prefix}tests/")
            for _, body in _function_bodies(text, r"getTailLengthSeconds|Engine\s*::\s*tailSeconds")
        ):
            settings = [
                setting
                for path in (f"{prefix}CMakeLists.txt", f"{prefix}plugin/CMakeLists.txt")
                if path in files and (root / path).is_file()
                for group in re.findall(
                    r"\bset_property\s*\(\s*TARGET\s+\S+\s+PROPERTY\s+HBA_CLAP_INFINITE_TAIL\s+([^)]+)\)",
                    _strip_cmake_comments(read(root / path)),
                )
                for setting in shlex.split(group)
                if "=" in setting
            ]
            if not settings:
                gaps.append(f"{slug}: declare the infinite tail settings in HBA_CLAP_INFINITE_TAIL")
            elif executed is not None:
                gaps.extend(
                    f"{slug}: the CLAP host did not check the infinite tail at {setting}"
                    for setting in settings
                    if f"clapInfinite {setting}" not in executed
                )
    return gaps


# APVTS's copy of a parameter: getRawParameterValue's atomic and getParameterAsValue's Value. Both follow the
# parameter only when its listeners run, which for a learned MIDI controller is on the message thread
# (hba/host/midi_learn.h): the parameter's own value is the one that plays.
_APVTS_COPY_READ = re.compile(r"\b(?:getRawParameterValue|getParameterAsValue)\s*\(")
# Each file allowed to read APVTS's copy: how many reads, and why each must stay.
APVTS_COPY_READS_ALLOWED: dict[str, tuple[int, str]] = {
    "modules/plugin-host/include/hba/host/parameters.h": (
        1,
        "ParameterReadout itself: APVTS's copy is its read for a parameter of a kind JUCE does not ship",
    ),
    "products/livecut-redux/src/PluginProcessor.cpp": (
        1,
        (
            "setStateInformation, on the message thread, aligns a discrete parameter with APVTS's copy after "
            "replaceState skipped it: that copy is what it repairs to"
        ),
    ),
}


def apvts_copy_read_gaps(files: Collection[str], root: Path = ROOT) -> list[str]:
    """Products' and modules' sources (tests aside) that read a parameter through APVTS's copy, beyond what
    APVTS_COPY_READS_ALLOWED lets each file read."""
    gaps: list[str] = []
    counted = {
        path
        for path in files
        if path.startswith(("products/", "modules/"))
        and "/tests/" not in path
        and Path(path).suffix in _C_SUFFIXES
        and (root / path).is_file()
    }
    for path in sorted(counted | APVTS_COPY_READS_ALLOWED.keys()):
        code = strip_c(read(root / path, errors="replace")) if path in counted else ""
        reads = len(_APVTS_COPY_READ.findall(code))
        allowed = APVTS_COPY_READS_ALLOWED.get(path, (0, ""))[0]
        if reads > allowed:
            gaps.append(
                f"{path}: {reads} read(s) of APVTS's copy (getRawParameterValue, getParameterAsValue)"
                + (f", {allowed} allowed" if allowed else "")
            )
        elif reads < allowed:
            gaps.append(
                f"{path}: APVTS_COPY_READS_ALLOWED allows {allowed} read(s), it has {reads}; lower the "
                "count, or drop the entry"
            )
    return gaps


RELEASE_NOTE_MIN_WORDS = 120
RELEASE_NOTE_MIN_SUMMARY_WORDS = 40
_PROJECT_VERSION = re.compile(r"(?im)^project\(\w+\s+VERSION\s+(\d+\.\d+\.\d+)\s")
_NOTE_WORD = re.compile(r"[A-Za-z0-9]+(?:['’.-][A-Za-z0-9]+)*")
_PRESET_CLAIM = re.compile(r"\b(\d+) factory (?:presets|songs)\b", re.I)
_SLOT_CLAIM = re.compile(r"\b(\d+)[- ](?:slot|route)\b|\bmatrix (?:with|of) (\d+) (?:slots|routes)\b", re.I)


def paid_products(root: Path = ROOT) -> dict[str, str]:
    """The products the store sells (released and paid), whose release notes and versions a buyer reads."""
    return {slug: item["name"] for slug, item in catalog.products(root).items() if catalog.is_sold(item)}


PAID_MINIMUM_VERSION = (1, 0, 0)
_PROJECT_NAME_VERSION = re.compile(r"(?im)^project\((\w+)\s+VERSION\s+(\d+)\.(\d+)\.(\d+)\s")


def paid_version_gaps(products: dict[str, str], root: Path = ROOT) -> list[str]:
    """Paid products whose CMake project version, the one factory/release/release.py releases, is below 1.0.0."""
    gaps: list[str] = []
    for slug, name in products.items():
        path = f"products/{slug}/CMakeLists.txt"
        project = root / path
        found = _PROJECT_NAME_VERSION.findall(read(project)) if project.is_file() else []
        if len(found) != 1:
            gaps.append(
                f"{name} ({slug}): {path} has no single project(... VERSION x.y.z); give it one, 1.0.0 or higher"
            )
            continue
        target, *parts = found[0]
        version = tuple(int(part) for part in parts)
        if version < PAID_MINIMUM_VERSION:
            shown = ".".join(parts)
            gaps.append(
                f"{name} ({slug}) is {shown}: set project({target} VERSION {shown}) in {path} to "
                f"project({target} VERSION 1.0.0) or higher"
            )
    return gaps


def release_note_gaps(products: dict[str, str], files: Collection[str], root: Path = ROOT) -> list[str]:
    """What keeps a paid product's current release note, the one factory/release/release.py publishes for its
    CMake project version, from telling a buyer what the product is and what the version changed, with counts
    that match the code."""
    capacities, _ = mod_slot_capacities(products, files, root)
    gaps: list[str] = []
    for slug, name in products.items():
        project = root / f"products/{slug}/CMakeLists.txt"
        versions = _PROJECT_VERSION.findall(read(project)) if project.is_file() else []
        if len(versions) != 1:
            gaps.append(f"products/{slug}/CMakeLists.txt: no single project(... VERSION x.y.z)")
            continue
        version = versions[0]
        path = f"products/{slug}/docs/releases/{version}.md"
        if path not in files:
            gaps.append(f"{path}: missing, and the release publishes it as {name} {version}'s notes")
            continue
        text = read(root / path)
        lines = text.strip().splitlines()
        title = f"# {name} {version}"
        if not lines or lines[0].strip() != title:
            gaps.append(f"{path}: the first line must be {title!r}")
        sections = re.split(r"(?m)^## ", text)
        summary = [line.strip() for line in sections[0].strip().splitlines()[1:] if line.strip()]
        prose = " ".join(summary)
        if (
            any(line.startswith(("-", "*", "#", ">")) for line in summary)
            or name not in prose
            or len(_NOTE_WORD.findall(prose)) < RELEASE_NOTE_MIN_SUMMARY_WORDS
        ):
            gaps.append(
                f"{path}: no summary under the title: a paragraph of at least "
                f"{RELEASE_NOTE_MIN_SUMMARY_WORDS} words that names {name} and says what it is"
            )
        heading = f"What's new in {version}"
        new = [section for section in sections[1:] if (section.splitlines() or [""])[0].strip() == heading]
        if not new or not re.search(r"(?m)^- \S", new[0]):
            gaps.append(f"{path}: no '## {heading}' section with at least one '- ' bullet")
        words = len(_NOTE_WORD.findall(text))
        if words < RELEASE_NOTE_MIN_WORDS:
            gaps.append(f"{path}: {words} words, fewer than {RELEASE_NOTE_MIN_WORDS}")
        presets = sum(1 for file in files if file.startswith(f"products/{slug}/presets/") and file.endswith(".json"))
        gaps.extend(
            f"{path}: says {match.group(0)!r}, and products/{slug}/presets holds {presets}"
            for match in _PRESET_CLAIM.finditer(text)
            if int(match.group(1)) != presets
        )
        gaps.extend(
            f"{path}: says {match.group(0)!r}, and kModSlotCount is {capacities.get(slug)}"
            for match in _SLOT_CLAIM.finditer(text)
            if int(match.group(1) or match.group(2)) != capacities.get(slug)
        )
    return gaps


# Sending a Resend broadcast: its send endpoint, the SDK's send, or creating one with send set.
_BROADCAST_SEND = re.compile(r"""broadcasts/[^\s"'`]*/send\b|broadcasts\.send\s*\(|["']?\bsend["']?\s*:\s*true\b""")


def broadcast_send_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    hits: list[str] = []
    for path in sorted(files):
        if (
            not path.startswith("web/")
            or path.startswith("web/tests/")
            or not path.endswith((".ts", ".tsx", ".js", ".mjs"))
            or not (root / path).is_file()
        ):
            continue
        text = read(root / path, errors="replace")
        for line_no, line in enumerate(text.splitlines(), 1):
            if _BROADCAST_SEND.search(line):
                hits.append(f"{path}:{line_no}: {line.strip()}")
    return hits


def tracked_text(path: str, root: Path = ROOT) -> str | None:
    """A tracked file's text, read from git's index where the checkout left it off the disk: the plan job's sparse
    checkout holds none of web/, and git fetches the one blob on demand."""
    if (root / path).is_file():
        return read(root / path)
    shown = subprocess.run(["git", "show", f":{path}"], cwd=root, check=False, capture_output=True, text=True)
    return shown.stdout if shown.returncode == 0 else None


STORE_PROMISE = ("factory/release/store.py", "NEXT_EDITION_PROMISE")
SITE_PROMISE = ("web/lib/legal.ts", "NEXT_EDITION_PROMISE")


def promise_gaps(root: Path = ROOT) -> list[str]:
    """Where the promise `store.py loyalty` holds its codes to is not, byte for byte, the one string literal the site
    states it as."""
    (store, store_name), (site, site_name) = STORE_PROMISE, SITE_PROMISE
    store_text, site_text = tracked_text(store, root), tracked_text(site, root)
    if store_text is None or site_text is None:
        return [f"{store if store_text is None else site}: cannot be read"]
    promised = next(
        (
            node.value.value
            for node in ast.parse(store_text).body
            if isinstance(node, ast.Assign)
            and isinstance(node.value, ast.Constant)
            and isinstance(node.value.value, str)
            and any(isinstance(target, ast.Name) and target.id == store_name for target in node.targets)
        ),
        None,
    )
    if promised is None:
        return [f"{store}: {store_name} is not one string"]
    stated = re.search(rf'\bexport const {site_name}\s*=\s*("(?:[^"\\\n]|\\.)*")\s*;', site_text)
    if stated is None:
        return [f"{site}: {site_name} is not one string literal"]
    if stated.group(1) != json.dumps(promised, ensure_ascii=False):
        return [
            (
                f"{site}: {site_name} is {stated.group(1)}, and {store} {store_name} is "
                f"{json.dumps(promised, ensure_ascii=False)}"
            )
        ]
    return []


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
        elif (
            ref not in fields.get("URL", "")
            or not fields.get("URL_HASH", "").startswith("SHA256=")
            or fields.get("DOWNLOAD_ONLY") != "YES"
        ):
            problems.append(
                f"{name}: CPMAddPackage(NAME {source} ...) must download {ref} by URL with a "
                "URL_HASH SHA256 and DOWNLOAD_ONLY YES"
            )
    return problems


QUEUE_WATCH = ".github/workflows/queue-watch.yml"
# Events that start a run beside the pull requests and merge-queue entries the watch reads, taking their runners. A push
# is one too, but for a push to main, which comes once a merge.
_QUEUE_WATCH_FORBIDDEN = ("pull_request", "pull_request_target", "merge_group")


def _has_top_level_concurrency_group(text: str) -> bool:
    lines = text.splitlines()
    for index, line in enumerate(lines):
        if not line.startswith("concurrency:"):
            continue
        rest = line[len("concurrency:") :].lstrip(" \t")
        if rest and not rest.startswith("#"):
            return True
        for child in lines[index + 1 :]:
            if not child or child[0] not in " \t":
                break
            stripped = child.lstrip(" \t")
            if stripped.startswith("group:"):
                val = stripped[len("group:") :].lstrip(" \t")
                if val and not val.startswith("#"):
                    return True
    return False


def queue_watch_gaps(text: str) -> list[str]:
    """What keeps queue-watch.yml from being an alarm that sounds and never competes with CI for runners."""
    on = re.search(r"^on:[ \t]*(.*)\n((?:[ \t]+.*\n|[ \t]*\n)*)", text, re.M)
    triggers = set()
    if on:
        triggers = set(re.findall(r"[\w-]+", on.group(1).split("#")[0]))
        triggers |= set(re.findall(r"^  ([\w-]+):", on.group(2), re.M))
    gaps = []
    if "schedule" not in triggers or not re.search(r"^\s+- cron: ", on.group(2) if on else "", re.M):
        gaps.append(
            f"{QUEUE_WATCH}: no schedule with a cron, so a stalled queue raises no alarm when no agent "
            "is watching. Keep `on: schedule: - cron:` in it"
        )
    if "workflow_run" not in triggers or not re.search(
        r"^\s+workflows:.*[\"']Studio checks[\"']", on.group(2) if on else "", re.M
    ):
        gaps.append(
            f"{QUEUE_WATCH}: doesn't run when a Studio checks run ends, so the alarm and main's build wait "
            "for GitHub's timer, which started this workflow once in 14 hours on 2026-12-07. Keep "
            '`on: workflow_run: workflows: ["Studio checks"]` in it'
        )
    push = re.search(r"^  push:[ \t]*\n((?:    .*\n)*)", on.group(2) if on else "", re.M)
    if "push" not in triggers:
        gaps.append(
            f"{QUEUE_WATCH}: doesn't run on a push to main, so the last merge of a burst, which lands after its "
            "own queue run ends, waits for GitHub's timer, which started this workflow 10 times in the 7 days "
            "to 2026-12-13. Keep `on: push: branches: [main]` in it"
        )
    elif not push or not re.search(r"^\s+branches:\s*(?:\[\s*main\s*\]|\n\s+-\s*main)\s*$", push.group(1), re.M):
        gaps.append(
            f"{QUEUE_WATCH}: runs on every push, so it takes a runner from the pull requests and the merge queue "
            "it watches. Run it only on a push to main: `push: branches: [main]`"
        )
    if not re.search(r"queue_status\.py\b.*--start-daily", text):
        gaps.append(
            f"{QUEUE_WATCH}: doesn't run queue_status.py with --start-daily, so the bundle and Store watch wait "
            "for GitHub's timers, which started them 7 to 17 hours late from 2026-12-06 to 12-13"
        )
    if not re.search(r"queue_status\.py\b.*--build-main", text):
        gaps.append(
            f"{QUEUE_WATCH}: doesn't run queue_status.py with --build-main, so main is built on every "
            "platform only when GitHub's timer starts native.yml, which it never did on 2026-12-07"
        )
    elif not re.search(r"^\s+actions: write\b", text, re.M):
        gaps.append(
            f"{QUEUE_WATCH}: without `permissions: actions: write` its token can't start main's build "
            "(gh workflow run native.yml)"
        )
    if not re.search(r"queue_status\.py\b.*--comment-conflicts", text):
        gaps.append(
            f"{QUEUE_WATCH}: doesn't run queue_status.py with --comment-conflicts, so two open pull requests "
            "that conflict are found only when the first lands and the queue puts the second out"
        )
    elif not re.search(r"^\s+pull-requests: write\b", text, re.M):
        gaps.append(
            f"{QUEUE_WATCH}: without `permissions: pull-requests: write` its token can't comment on a pull "
            "request that conflicts with another"
        )
    elif not re.search(r"^\s+(?:sparse-checkout|filter):", text, re.M):
        gaps.append(
            f"{QUEUE_WATCH}: checks out every file, so pairing the pull requests fetches all of main's history "
            "with its files. Keep actions/checkout's sparse-checkout, which makes the clone blob-less"
        )
    gaps.extend(
        f"{QUEUE_WATCH}: runs on {event}, so it takes a runner from the pull requests and the merge "
        "queue it watches. Remove that trigger: workflow_run, a push to main, the schedule and "
        "workflow_dispatch are enough"
        for event in sorted(triggers.intersection(_QUEUE_WATCH_FORBIDDEN))
    )
    if not _has_top_level_concurrency_group(text):
        gaps.append(
            f"{QUEUE_WATCH}: no top-level concurrency group, so two runs can overlap and file the alarm "
            "issue twice. Add `concurrency: group: studio-queue-watch`"
        )
    return gaps


def main_build_report_gaps(native: str, watch: str) -> list[str]:
    """What keeps a build of main from sounding the alarm itself when it ends."""
    gaps = []
    job = re.search(r"^  watch:\n((?:    .*\n|\n)+)", native + "\n", re.M)
    body = job.group(1) if job else ""
    if not re.search(r"gh workflow run queue-watch\.yml\b.*-f after_run=", body):
        gaps.append(
            f"{QUEUE_GUARD_WORKFLOW}: no `watch` job that runs `gh workflow run queue-watch.yml --ref main -f "
            "after_run=<this run>`. GitHub starts no workflow for an event its own token caused, so Queue "
            "watch never runs after a build of main it started itself: on 2026-12-09 one ended red and no "
            "alarm followed"
        )
    else:
        if not re.search(r"^    if: always\(\).*refs/heads/main", body, re.M):
            gaps.append(
                f"{QUEUE_GUARD_WORKFLOW}: the watch job must run `if: always() && github.ref == "
                "'refs/heads/main' ...`, so a failed build of main still starts Queue watch"
            )
        if not re.search(r"^      actions: write\b", body, re.M):
            gaps.append(
                f"{QUEUE_GUARD_WORKFLOW}: without `permissions: actions: write` the watch job's token can't "
                "start Queue watch"
            )
        jobs = native[native.index("\njobs:\n") :] if "\njobs:\n" in native else ""
        needs = {
            name: set(
                re.findall(r"[\w-]+", wanted.group(1))
                if (wanted := re.search(r"^    needs:[ \t]*(.+)$", text, re.M))
                else ()
            )
            for name, text in re.findall(r"^  ([\w-]+):\n((?:    .*\n|\n)+)", jobs + "\n", re.M)
        }
        before, reach = set(), ["watch"]
        while reach:
            for job in needs.get(reach.pop(), ()):
                if job not in before:
                    before.add(job)
                    reach.append(job)
        after = sorted(set(needs) - before - {"watch"})
        if after:
            gaps.append(
                f"{QUEUE_GUARD_WORKFLOW}: the watch job can start before {', '.join(after)} ends. Queue watch "
                "waits three minutes for the build to finish and reads past one still running, so a red "
                "build would again raise no alarm. Add every such job to the watch job's `needs`"
            )
    if not re.search(r"^\s+after_run:", watch, re.M) or not re.search(r"gh run watch\b", watch):
        gaps.append(
            f"{QUEUE_WATCH}: no `after_run` input waited out with `gh run watch`. Main's build starts the "
            "watch from its last job, a moment before the build counts as finished, so the watch would read "
            "the build before it"
        )
    return gaps


# Many rules strip the same sources: each is stripped once and kept.
@functools.cache
def strip_c(text: str, keep_strings: bool = False) -> str:
    """Replace C/C++ comments (and literals when keep_strings is False) with spaces, preserving line numbers."""

    def blank(match: re.Match[str]) -> str:
        kind = match.lastgroup
        if kind in ("line", "block") or not keep_strings:
            return re.sub(r"[^\n]", " ", match.group())
        return match.group()

    return _C_TOKENS.sub(blank, text)


def _strip_cmake_comments(text: str) -> str:
    out: list[str] = []
    quote = ""
    for line in text.split("\n"):
        skip = False
        cut = len(line)
        for i, char in enumerate(line):
            if skip:
                skip = False
            elif quote:
                if char == "\\":
                    skip = True
                elif char == quote:
                    quote = ""
            elif char == '"':
                quote = char
            elif char == "#" and (i == 0 or line[i - 1] in " \t"):
                cut = i
                break
        out.append(line[:cut])
    return "\n".join(out)


def _c_files(files: Iterable[str], prefixes: tuple[str, ...]) -> list[str]:
    return [path for path in files if path.startswith(prefixes) and Path(path).suffix in _C_SUFFIXES]


# Afterbar's JUCE editor does not build under the studio's conversion warnings.
UNWARNED_PLUGINS = frozenset({"Afterbar"})


def product_warning_gaps(files: Iterable[str], root: Path = ROOT) -> list[str]:
    gaps: list[str] = []
    for path in sorted(files):
        if not (path.startswith("products/") and Path(path).name == "CMakeLists.txt") or not (root / path).is_file():
            continue
        text = _strip_cmake_comments(read(root / path, errors="replace"))
        for match in re.finditer(r"\b(add_library|add_executable|juce_add_plugin)\s*\(([^)]+)\)", text, re.S):
            tokens = match.group(2).split()
            if not tokens or any(kind in tokens[1:] for kind in ("ALIAS", "INTERFACE", "IMPORTED")):
                continue
            target = tokens[0]
            if match.group(1) == "juce_add_plugin" and target in UNWARNED_PLUGINS:
                continue
            linked = any(
                re.search(r"\w+_warnings\b", link.group(1))
                for link in re.finditer(rf"\btarget_link_libraries\s*\(\s*{re.escape(target)}\b([^)]*)\)", text, re.S)
            )
            if not linked:
                gaps.append(f"{path}: target {target} does not link <ns>_warnings")
    return gaps


# How a plug-in's audio thread enters its engine, declared (a type before the name), not called.
_ENTRY_POINT = re.compile(
    r"\b(?!(?:return|else|new)\b)\w[\w:<>&*]*\s+(process|reset|clearAudio|noteOn|noteOff|allNotesOff)\s*\("
)


def nonblocking_gaps(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    gaps: list[str] = []
    for slug in slugs:
        prefix = f"products/{slug}/"
        cmakes = [
            path
            for path in sorted(files)
            if path.startswith(prefix) and Path(path).name == "CMakeLists.txt" and (root / path).is_file()
        ]
        has_req = any(
            re.search(
                r"\bhba_require_nonblocking\s*\(",
                _strip_cmake_comments(read(root / path, errors="replace")),
            )
            for path in cmakes
        )
        if not has_req:
            gaps.append(f"{slug}: no CMakeLists.txt calls hba_require_nonblocking(<engine-target>)")
        headers = [
            path
            for path in sorted(files)
            if (path.startswith((f"{prefix}engine/", f"{prefix}src/engine/")))
            and Path(path).suffix in {".h", ".hpp"}
            and (root / path).is_file()
        ]
        has_process = False
        for path in headers:
            code = strip_c(read(root / path, errors="replace"))
            for entry in _ENTRY_POINT.finditer(code):
                depth, end = 1, entry.end()
                while depth and end < len(code):
                    depth += {"(": 1, ")": -1}.get(code[end], 0)
                    end += 1
                if re.match(r"[^;{=]*\b[A-Z]+_NONBLOCKING\b", code[end:]):
                    has_process |= entry.group(1) == "process"
                else:
                    line = code.count("\n", 0, entry.start(1)) + 1
                    gaps.append(f"{path}:{line}: {entry.group(1)}(...) is not marked HBA_NONBLOCKING")
        if not has_process:
            gaps.append(f"{slug}: no engine header declares process(...) with HBA_NONBLOCKING or <NS>_NONBLOCKING")
    return gaps


# What a RealtimeSanitizer suite may leave out: tests that read a clock, which means nothing under instrumentation,
# and Livecut Redux's preset and factory-bank checks, which run no engine.
CLOCK_TAGS = {"timing", "benchmark"}
SWEEP_HEADER = "modules/core/testing/include/hba/core/test/sweep.h"
_REALTIME_SUITE = re.compile(r"\bhba_realtime_suite\s*\(\s*([^\s)]+)([^)]*)\)")


NONBLOCKING_HEADER = "modules/dsp/include/hba/dsp/nonblocking.h"
# What stops RealtimeSanitizer watching a function that is marked: a mark that expands to something else in its build,
# and the compiler's and the runtime's own ways to leave code out.
_UNWATCHED = re.compile(
    r"\brealtime_sanitizer\b|\bno_sanitize\w*|\b__rtsan_\w+|\b__rtsan::\w+"
    r"|^[ \t]*#[ \t]*(?:define|undef)[ \t]+HBA_NONBLOCKING\b"
    r"|^[ \t]*#[ \t]*define[ \t]+[A-Z]+_NONBLOCKING\b(?![ \t]+HBA_NONBLOCKING\b)",
    re.M,
)


def realtime_suite_gaps(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Where a product keeps a test or its code from RealtimeSanitizer: a suite that runs only the tests it names (a
    tag a test must have, a name, or Catch's "*", which runs the hidden ones too), a tag without a matching
    clock discovery or Livecut core exception, a source other than SWEEP_HEADER that reads HBA_RTSAN, and one that
    stops the sanitizer watching what is marked (_UNWATCHED)."""
    gaps: list[str] = []
    for path in sorted(files):
        if not path.startswith(("products/", "modules/")) or not (root / path).is_file():
            continue
        if Path(path).name == "CMakeLists.txt":
            text = _strip_cmake_comments(read(root / path, errors="replace"))
            gaps += [
                f"{path}:{number}: `-fno-sanitize` stops RealtimeSanitizer watching"
                for number, line in enumerate(text.splitlines(), 1)
                if "-fno-sanitize" in line
            ]
            for suite in _REALTIME_SUITE.finditer(text):
                target = suite.group(1)
                serial = {
                    tag
                    for discovery in _DISCOVERY.finditer(text)
                    if discovery.group(1) == target and _SERIAL.search(discovery.group(2))
                    for tag in _spec_tags(discovery.group(2))[0]
                }
                allowed = CLOCK_TAGS & serial
                if path == "products/livecut-redux/tests/CMakeLists.txt" and target == "LivecutEngineTests":
                    allowed = {"core", "presets"}
                spec = suite.group(2).strip().strip('"')
                if named := re.sub(r"~\[[^\]]+\]", "", spec).strip():
                    gaps.append(f"{path}: the RealtimeSanitizer suite runs only `{named}`")
                gaps += [
                    f"{path}: {target} cannot exclude [{tag}] from RealtimeSanitizer"
                    for tag in re.findall(r"~\[([^\]]+)\]", spec)
                    if tag not in allowed
                ]
        elif Path(path).suffix in _C_SUFFIXES and path != SWEEP_HEADER:
            text = read(root / path, errors="replace")
            if "HBA_RTSAN" in text:
                gaps += [
                    f"{path}:{number}: reads HBA_RTSAN"
                    for number, line in enumerate(strip_c(text).splitlines(), 1)
                    if re.search(r"\bHBA_RTSAN\b", line)
                ]
            if any(word in text for word in ("sanitize", "__rtsan", "_NONBLOCKING")) and _UNWATCHED.search(text):
                code = strip_c(text)
                gaps += [
                    f"{path}:{code.count(chr(10), 0, hit.start()) + 1}: `{hit.group().strip()}` stops "
                    "RealtimeSanitizer watching"
                    for hit in _UNWATCHED.finditer(code)
                    if path != NONBLOCKING_HEADER or "#" not in hit.group()
                ]
    return gaps


_COMPARE_EXCHANGE = re.compile(r"\bcompare_exchange_(?:strong|weak)\s*\(")


def two_order_compare_exchange_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/")):
        if not ("/engine/" in path or path.startswith("modules/")) or not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        for match in _COMPARE_EXCHANGE.finditer(code):
            depth, end = 1, match.end()
            while end < len(code) and depth:
                depth += {"(": 1, ")": -1}.get(code[end], 0)
                end += 1
            if code[match.end() : end].count("memory_order") > 1:
                hits.append(f"{path}:{code.count(chr(10), 0, match.start()) + 1}")
    return hits


_REALTIME_STL_CALL = re.compile(
    r"\bstd::(?:ranges::)?fill(?:_n)?\s*\(|(?:\.|->)\s*fill\s*\("
    r"|\bstd::(?:ranges::)?(?:max|min|minmax)\s*(?:<[^<>(){};]*>)?\s*\(\s*\{"
    r"|\bstd::(?:ranges::)?(?:nth|min|max|minmax)_element\s*\("
    r"|\bstd::ranges::(?:max|min|minmax)\s*\([^(),]*\)"
)
_NONBLOCKING_MARK = re.compile(r"\b[A-Z]+_NONBLOCKING\b|\bclang::nonblocking\b")
_SCOPE_HEAD = re.compile(r"\b(?:namespace|class|struct|union|enum)\b[^;{}()]*$")
_DIRECTIVE = re.compile(r"^[ \t]*#.*$", re.M)


def _in_nonblocking_function(code: str, pos: int) -> bool:
    """Whether a block around pos, out to the nearest namespace, class or struct, has a nonblocking mark in its head:
    a marked function or lambda, or an unmarked lambda or statement inside one."""
    while (block := _enclosing_block(code, pos)) is not None:
        open_brace = block[0]
        head = code[
            max(code.rfind(";", 0, open_brace), code.rfind("{", 0, open_brace), code.rfind("}", 0, open_brace))
            + 1 : open_brace
        ]
        head = _DIRECTIVE.sub("", head)
        if _NONBLOCKING_MARK.search(head):
            return True
        if _SCOPE_HEAD.search(head):
            return False
        pos = open_brace
    return False


def realtime_stl_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/")):
        if not (root / path).is_file():
            continue
        raw = read(root / path, errors="replace")
        if not _NONBLOCKING_MARK.search(raw):
            continue
        code = strip_c(raw)
        lines = code.split("\n")
        for match in _REALTIME_STL_CALL.finditer(code):
            if _in_nonblocking_function(code, match.start()):
                line = code.count("\n", 0, match.start())
                hits.append(f"{path}:{line + 1}: {lines[line].strip()}")
    return hits


_WRAPPING_COUNTER = re.compile(r"\bgetMillisecondCounter\s*\(")


# A plug-in's processor: every product's PluginProcessor, and Kindred's Processor. Afterbar has a Processor.h outside
# plugin/src, a worker's.
_PROCESSOR = re.compile(r"products/[^/]+/(?:(?:[^/]+/)*PluginProcessor|plugin/src/Processor)\.(?:h|cpp)$")


def updater_without_stop_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Processors that are a RealtimeAsyncUpdater and never call stopUpdates()."""
    tracked = set(files)
    hits: list[str] = []
    for header in sorted(f for f in tracked if _PROCESSOR.match(f) and f.endswith(".h")):
        if not (root / header).is_file():
            continue
        sources = [header, header[: -len(".h")] + ".cpp"]
        code = "".join(
            strip_c(read(root / f, errors="replace")) for f in sources if f in tracked and (root / f).is_file()
        )
        if "RealtimeAsyncUpdater" in code and not re.search(r"\bstopUpdates\s*\(\s*\)", code):
            hits.append(header)
    return hits


_OWN_MESSAGE_PUMP = re.compile(r"\bdispatchNextMessageOnSystemQueue\b|\bCFRunLoopRunInMode\b")


def own_message_pump_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Products' C++ tests that run the message thread with their own copy of JUCE's or CoreFoundation's pump. A Mac
    host's test in Objective-C++ (.mm) pumps Cocoa's events, which the shared helper does not."""
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/",)):
        if "/tests/" not in path or path.endswith(".mm") or not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        hits.extend(f"{path}:{code.count(chr(10), 0, match.start()) + 1}" for match in _OWN_MESSAGE_PUMP.finditer(code))
    return hits


_VISAGE_MENU = re.compile(r"\bvisage\s*::\s*PopupMenu\b\s*[&*]?\s*(\w+)\s*[;({=,)]")
# However the menu is held: only a menu's show() is given the frame it opens on.
_SHOWN_ON_A_FRAME = r"(?:\.|->)\s*show\s*\(\s*(?:this\b|&)"
_JUCE_MENU_SHOWN = r"(?:\.|->)\s*showMenuAsync\s*\("
STUDIO_MENU = ("modules/visage-ui/include/hba/ui/menu.h", "modules/visage-ui/src/menu.cpp")
_STUDIO_JUCE_MENU_SHOWN = r"\bshowJuceMenu\s*\("
# The one JUCE menu drawn as the kit's, and Afterbar, whose editor has no Visage.
JUCE_MENUS = ("modules/plugin-host/include/hba/host/juce_menu.h", "products/afterbar/")
# The shared preset and size menus open it, on a desktop only.
JUCE_MENU_OPENERS = (*JUCE_MENUS, "modules/plugin-host/include/hba/host/plugin_editor.h")


def own_menu_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """A visage::PopupMenu shown by its own show(), or a juce::PopupMenu, neither of which a finger can play."""
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/")):
        if path in STUDIO_MENU or "/tests/" in path or "/third_party/" in path or not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        patterns = [_SHOWN_ON_A_FRAME]
        if not path.startswith(JUCE_MENUS):
            patterns.append(_JUCE_MENU_SHOWN)
        if not path.startswith(JUCE_MENU_OPENERS):
            patterns.append(_STUDIO_JUCE_MENU_SHOWN)
        names = {match.group(1) for match in _VISAGE_MENU.finditer(code)}
        if names:
            patterns.append(rf"\b(?:{'|'.join(sorted(names))})\s*(?:\.|->)\s*show\s*\(")
        lines = {code.count("\n", 0, match.end()) + 1 for p in patterns for match in re.finditer(p, code)}
        hits.extend(f"{path}:{line}" for line in sorted(lines))
    return hits


_WHEEL_SIGN = re.compile(r"\bwheel_delta_[xy]\s*[<>]|[<>]=?\s*(?:\w+(?:\.|->))?(?:precise_)?wheel_delta_[xy]\b")
WHEEL_STEPS = "modules/visage-ui/include/hba/kit/wheel.h"


def wheel_sign_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """A wheel event read by its sign alone, which moves a control as far for a trackpad's point as for a notch."""
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/")):
        if path == WHEEL_STEPS or "/third_party/" in path or not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        hits.extend(f"{path}:{code.count(chr(10), 0, match.start()) + 1}" for match in _WHEEL_SIGN.finditer(code))
    return hits


_PAGE_FOLLOWS = re.compile(r"\bset(Focus|Motion)\s*\(([^;]*)")
# A press that sets a sound and brings the page along, by a page its control is given.
PAGES_THAT_FOLLOW = (("products/sendust/ui/src/stage.cpp", "openFocus_"),)


def quiet_tab_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """A stage's tab that shows its page as a stage press does: no deck put away comes back for it. A tab is told from
    a press by its page, which it takes from its station, not from the code."""
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/",)):
        if not path.endswith("/ui/src/stage.cpp") or not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        for match in _PAGE_FOLLOWS.finditer(code):
            page = match.group(2).strip()
            named = page.startswith("Focus::") or "? Focus::" in page
            follows = any(path == stage and page.startswith(given) for stage, given in PAGES_THAT_FOLLOW)
            if match.group(1) == "Motion" or not (named or follows):
                hits.append(f"{path}:{code.count(chr(10), 0, match.start()) + 1}")
    return hits


_STOCK_DIALOG = re.compile(r"\b(?:AlertWindow|NativeMessageBox)\b")


def stock_dialog_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """A question or an error in JUCE's own box or the system's, which look like no editor of the studio's."""
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/")):
        if "/third_party/" in path or not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        hits.extend(f"{path}:{code.count(chr(10), 0, match.start()) + 1}" for match in _STOCK_DIALOG.finditer(code))
    return hits


_PLAYS_SAVED_ROUTES = re.compile(
    r"\b(?:req\w*|job|candidate)\s*\.\s*routes\s*=[^;]*\broutes\s*\(\)"
    r"|(?<!modulation\.)(?<!matrix\.)\b(?:set(?:Mod)?Routes|setModMatrix|tailSeconds|renderOffline)\s*\([^;]*\b(?:processor_|matrix|modulation)"
    r"\s*\.\s*routes\s*\(\)"
)


def saved_route_render_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """An export, a picture or a tail worked out from the routes as saved, without a depth the host holds."""
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/",)):
        if "/tests/" in path or not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        hits.extend(
            f"{path}:{code.count(chr(10), 0, match.start()) + 1}" for match in _PLAYS_SAVED_ROUTES.finditer(code)
        )
    return hits


_OPENS_JUCE_WINDOW = re.compile(
    r"\b(?:getCurrentlyModalComponent|openHostPresetMenu|showJuceMenu|StudioDialogs|PresetSaveDialog)\b"
)
_JUCE_INITIALISER = re.compile(r"\bScopedJuceInitialiser_GUI\b")


def uncovered_window_test_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """A test that opens a JUCE menu or dialog on the desktop with JUCE alone, which X11 ends when another window
    closes at the wrong moment."""
    hits: list[str] = []
    for path in sorted(files):
        if not path.endswith("Tests.cpp") or not path.startswith(("products/", "modules/")):
            continue
        if not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        if _OPENS_JUCE_WINDOW.search(code):
            hits.extend(
                f"{path}:{code.count(chr(10), 0, match.start()) + 1}" for match in _JUCE_INITIALISER.finditer(code)
            )
    return hits


_VISAGE_FONT = re.compile(r"\bvisage\s*::\s*Font\b(?!\s*::)")
STUDIO_FONT = "modules/visage-ui/include/hba/ui/theme.h"
STUDIO_TEXT = (STUDIO_FONT, "modules/visage-ui/include/hba/kit/text.h", "modules/visage-ui/src/kit/text.cpp")


def unscaled_font_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """A visage::Font named anywhere but the kit's own text: only hba::ui::fontPx gives a font its display's scale.
    Its nested names (visage::Font::kLeft, a justification) are no font."""
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/", "research/", "factory/")):
        if path in STUDIO_TEXT or "/third_party/" in path or not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        hits.extend(f"{path}:{code.count(chr(10), 0, match.start()) + 1}" for match in _VISAGE_FONT.finditer(code))
    return hits


STUDIO_FONTS = "modules/visage-ui/fonts"
_UNSHIPPED = ("/tests/", "/testing/", "/tools/", "/studies/", "/third_party/")
_PAST_ASCII = re.compile(r"[^\x00-\x7f]|\\[xuU0-7]")
_C_ESCAPE = re.compile(
    r"\\(?:x(?P<hex>[0-9a-fA-F]+)|(?P<octal>[0-7]{1,3})|u(?P<short>[0-9a-fA-F]{4})|U(?P<long>[0-9a-fA-F]{8})|.)", re.S
)


def font_glyphs(font: bytes) -> set[int]:
    """The code points a TrueType font has a glyph for, read from its cmap's full Unicode table (format 12)."""
    tables = {
        tag: offset
        for tag, _, offset, _ in struct.iter_unpack(">4sLLL", font[12 : 12 + 16 * struct.unpack_from(">H", font, 4)[0]])
    }
    cmap = tables[b"cmap"]
    for index in range(struct.unpack_from(">H", font, cmap + 2)[0]):
        table = cmap + struct.unpack_from(">L", font, cmap + 8 + 8 * index)[0]
        if struct.unpack_from(">H", font, table)[0] != 12:
            continue
        groups = struct.unpack_from(">L", font, table + 12)[0]
        return {
            code
            for first, last, glyph in struct.iter_unpack(">LLL", font[table + 16 : table + 16 + 12 * groups])
            for code in range(first, last + 1)
            if glyph + code - first
        }
    raise ValueError("the font's cmap has no format 12 table; export it with one, as Inter's own releases have")


def studio_glyphs(root: Path = ROOT) -> set[int]:
    """The code points every weight of the studio font has a glyph for."""
    fonts = [font_glyphs(path.read_bytes()) for path in sorted((root / STUDIO_FONTS).glob("*.ttf"))]
    if not fonts:
        raise ValueError(f"no fonts in {STUDIO_FONTS}")
    return fonts[0].intersection(*fonts[1:])


def _c_literal_text(literal: str) -> str:
    """What a C++ string or character literal says, its escaped UTF-8 bytes and code points read."""

    def said(match: re.Match[str]) -> bytes:
        point = match["short"] or match["long"] or (match["hex"] if len(match["hex"] or "") > 2 else None)
        if point:
            return chr(int(point, 16)).encode("utf-8", "ignore")
        if match["hex"]:
            return bytes([int(match["hex"], 16)])
        return bytes([int(match["octal"], 8) & 0xFF]) if match["octal"] else b""

    out, last = b"", 0
    for match in _C_ESCAPE.finditer(literal):
        out += literal[last : match.start()].encode() + said(match)
        last = match.end()
    return (out + literal[last:].encode()).decode("utf-8", "ignore")


def missing_glyph_hits(files: Iterable[str], glyphs: Collection[int], root: Path = ROOT) -> list[str]:
    """Characters outside `glyphs` in what a shipped product or module can draw: its C++ literals and its presets."""
    hits: list[str] = []
    for path in sorted(files):
        preset = path.startswith("products/") and "/presets/" in path and path.endswith(".json")
        if not preset and not _c_files([path], ("products/", "modules/")):
            continue
        if any(part in path for part in _UNSHIPPED) or not (root / path).is_file():
            continue
        text = read(root / path, errors="ignore")
        if not _PAST_ASCII.search(text):
            continue
        for match in (_C_STRING if preset else _C_TOKENS).finditer(text):
            literal = match.group()
            if match.lastgroup in ("line", "block") or not _PAST_ASCII.search(literal):
                continue
            raw = match.lastgroup == "delim"
            drawn = json.loads(literal) if preset else literal if raw else _c_literal_text(literal)
            line = text.count("\n", 0, match.start()) + 1
            hits.extend(
                f"{path}:{line}: {char} (U+{ord(char):04X})"
                for char in dict.fromkeys(drawn)
                if ord(char) > 0x7F and ord(char) not in glyphs
            )
    return list(dict.fromkeys(hits))


_PROCESSOR_ASYNC_UPDATER = re.compile(r"\bjuce\s*::\s*AsyncUpdater\b")


def processor_async_updater_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """A plug-in processor that is a juce::AsyncUpdater: its parameter listener and session load run on the audio
    thread too, where triggerAsyncUpdate posts to the system queue and may block."""
    hits: list[str] = []
    for path in sorted(files):
        if not _PROCESSOR.match(path):
            continue
        if not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        hits.extend(
            f"{path}:{code.count(chr(10), 0, match.start()) + 1}" for match in _PROCESSOR_ASYNC_UPDATER.finditer(code)
        )
    return hits


_SESSION_RESET = re.compile(r"\bhistory\s*(?:=(?!=)|\.\s*clearHistory\s*\()|\bpresets\s*\.\s*reloadFromState\s*\(")


def processor_session_reset_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """A plug-in processor that clears its undo history or its bank's picked preset itself. A host may load a session
    on any thread, and the open editor reads both on the message thread."""
    hits: list[str] = []
    for path in sorted(files):
        if not _PROCESSOR.match(path) or not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        hits.extend(f"{path}:{code.count(chr(10), 0, match.start()) + 1}" for match in _SESSION_RESET.finditer(code))
    return hits


_MOUSE_UP = re.compile(r"\bvoid\s+(?:\w+::)*mouseUp\s*\([^)]*\)[^{};]*\{")
_RELEASE_GUARD = re.compile(r"\bbutton_id\s*!=|!\s*\w+\s*\.\s*isLeftButton\s*\(")


def cancelled_release_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """A mouseUp that turns away a release by its button before asking whether the press was cancelled. When a window
    loses a press, Visage cancels it and names no button, so the control keeps its drag and its gestures open."""
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/visage-ui/")):
        if not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        for start in _MOUSE_UP.finditer(code):
            depth, end = 1, start.end()
            while depth and end < len(code):
                depth += {"{": 1, "}": -1}.get(code[end], 0)
                end += 1
            guard = _RELEASE_GUARD.search(code, start.end(), end)
            if guard is None:
                continue
            asked = min(at for at in (code.find(";", guard.end()), code.find("{", guard.end())) if at >= 0)
            if "isCancelled" not in code[start.end() : asked]:
                hits.append(f"{path}:{code.count(chr(10), 0, guard.start()) + 1}")
    return hits


def wrapping_millisecond_counter_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/")):
        if not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        hits.extend(f"{path}:{code.count(chr(10), 0, match.start()) + 1}" for match in _WRAPPING_COUNTER.finditer(code))
    return hits


def editor_history_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/",)):
        if "/ui/" not in path and "Editor" not in Path(path).name:
            continue
        if not (root / path).is_file():
            continue
        raw = read(root / path, errors="replace")
        if "History" not in raw:
            continue
        text = strip_c(raw, keep_strings=True)
        for line_no, line in enumerate(text.split("\n"), 1):
            if re.search(r"hba/core/history\.h|\bcore::History\b", line):
                hits.append(f"{path}:{line_no}: {line.strip()}")
    return hits


def _call_arguments(code: str, open_paren: int) -> list[str]:
    depth = 0
    args: list[str] = []
    current: list[str] = []
    for char in code[open_paren:]:
        if char in "({":
            if depth > 0:
                current.append(char)
            depth += 1
        elif char in ")}":
            depth -= 1
            if depth == 0:
                arg = "".join(current).strip()
                if arg:
                    args.append(arg)
                return args
            current.append(char)
        elif char == "," and depth == 1:
            args.append("".join(current).strip())
            current = []
        elif depth > 0:
            current.append(char)
    return args


def shared_plugin_test_sources(root: Path = ROOT) -> list[str]:
    """The suite hba_product_tests (cmake/StudioProject.cmake) builds against every product's plug-in."""
    project = root / "cmake/StudioProject.cmake"
    if not project.is_file():
        return []
    match = re.search(r"add_executable\(hba_program_tests([^)]*)\)", read(project))
    return [m.group(0) for m in re.finditer(r"modules/plugin-host/tests/\w+\.cpp", match.group(1))] if match else []


def host_parameter_gaps(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    gaps: list[str] = []
    shared = "\n".join(
        strip_c(read(root / path, errors="replace"))
        for path in shared_plugin_test_sources(root)
        if (root / path).is_file()
    )
    expected_macros = [f"macro{i}" for i in range(1, 9)]
    for slug in slugs:
        prefix = f"products/{slug}/"
        ref = root / f"{prefix}docs/parameters.json"
        if ref.is_file():
            data = json.loads(read(ref))
            params = data.get("parameters", [])
            first8 = [p.get("id") for p in params[:8]]
            if first8 != expected_macros:
                gaps.append(f"{slug}: first 8 parameters are {first8}, expected {expected_macros}")
            elif not all(p.get("automatable") is True for p in params[:8]):
                gaps.append(f"{slug}: macros 1-8 must all be automatable")
        sources = [
            path
            for path in sorted(files)
            if path.startswith(prefix) and path.endswith(".cpp") and "/tests/" not in path and (root / path).is_file()
        ]
        calls: list[tuple[str, list[str]]] = []
        for path in sources:
            code = strip_c(read(root / path, errors="replace"))
            calls.extend(
                (path, _call_arguments(code, match.end() - 1))
                for match in re.finditer(r"\bhba::host::makeParameterLayout\s*\(", code)
            )
        if not calls:
            gaps.append(f"{slug}: no plug-in source calls hba::host::makeParameterLayout")
        for path, args in calls:
            # The table's own form, makeParameterLayout(specs), reads typed values through the table's parseValueText.
            if len(args) == 1:
                continue
            if len(args) < 4 or args[3] == "nullptr" or re.fullmatch(r"\d+", args[3]):
                gaps.append(f"{path}: makeParameterLayout must pass a parseValue function for host-typed values")
        tests = [
            path
            for path in sorted(files)
            if path.startswith(f"{prefix}tests/") and path.endswith(".cpp") and (root / path).is_file()
        ]
        joined = "\n".join(strip_c(read(root / path, errors="replace")) for path in tests)
        product = root / f"{prefix}CMakeLists.txt"
        if product.is_file() and re.search(r"^[ \t]*hba_product_tests\s*\(", read(product), re.MULTILINE):
            joined += "\n" + shared
        if "isAutomatable" not in joined:
            gaps.append(f"{slug}: no plugin test checks isAutomatable() (host automation contract)")
        if "getValueForText" not in joined:
            gaps.append(f"{slug}: no plugin test checks getValueForText() (host-typed values)")
    return gaps


def mod_slot_capacities(
    slugs: Iterable[str], files: Collection[str], root: Path = ROOT
) -> tuple[dict[str, int], list[str]]:
    capacities: dict[str, int] = {}
    gaps: list[str] = []
    for slug in slugs:
        prefix = f"products/{slug}/core/"
        found: int | None = None
        for path in sorted(files):
            if not (path.startswith(prefix) and Path(path).suffix in {".h", ".hpp"}) or not (root / path).is_file():
                continue
            code = strip_c(read(root / path, errors="replace"))
            match = re.search(r"\bconstexpr\s+[\w:]+\s+kModSlotCount\s*=\s*(\d+)\s*;", code)
            if match:
                found = int(match.group(1))
                break
        if found is None:
            gaps.append(f"{slug}: no kModSlotCount constant in {prefix}")
        elif found < 16:
            gaps.append(f"{slug}: kModSlotCount is {found}, minimum is 16")
        else:
            capacities[slug] = found
    return capacities, gaps


_MACRO_WORD = re.compile(r"^[A-Z][A-Za-z0-9]{0,8}$")


def preset_macro_gaps(
    slugs: Iterable[str], files: Collection[str], capacities: dict[str, int], root: Path = ROOT
) -> list[str]:
    gaps: list[str] = []
    for slug in slugs:
        cap = capacities.get(slug)
        min_free = 3 if cap == 16 else 4
        pad_file = root / "products" / slug / "tools" / "pad_axes.json"
        pad_axes = json.loads(read(pad_file)) if pad_file.is_file() else {}
        presets = [
            path
            for path in sorted(files)
            if path.startswith(f"products/{slug}/presets/") and path.endswith(".json") and (root / path).is_file()
        ]
        for path in presets:
            try:
                data = json.loads(read(root / path))
            except ValueError as error:
                gaps.append(f"{path}: invalid JSON ({error})")
                continue
            names = data.get("macroNames")
            if not isinstance(names, list) or len(names) != 8:
                gaps.append(f"{path}: macroNames must list 8 names")
            else:
                gaps.extend(
                    f"{path}: macro name {name!r} must be one capitalised word of at most 9 chars"
                    for name in names
                    if not isinstance(name, str) or not _MACRO_WORD.fullmatch(name)
                )
            values = data["params"] if isinstance(data.get("params"), dict) else data
            axes = pad_axes.get(Path(path).stem, [])
            routes = data.get("modMatrix")
            if len(axes) > 8 or any(not 0 <= x <= 1 for x in axes):
                gaps.append(f"{path}: each direct pad axis needs a normalised position")
            for i in range(1, 9):
                key = f"macro{i}"
                expected = axes[i - 1] if i <= len(axes) else 0
                if float(values.get(key, 0)) != expected:
                    gaps.append(f"{path}: {key} must open at {expected}")
                if i <= len(axes) and any(r.get("source") == f"Macro {i}" for r in (routes or [])):
                    gaps.append(f"{path}: {key} drives a pad directly and cannot also have a factory route")
            if cap is not None and isinstance(routes, list) and len(routes) > cap - min_free:
                gaps.append(f"{path}: {len(routes)} routes in a {cap}-slot matrix leaves fewer than {min_free} free")
    return gaps


def assign_macros_failures(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    targets = [
        f"products/{slug}/tools/assign_macros.py"
        for slug in slugs
        if f"products/{slug}/tools/assign_macros.py" in files
        and (root / f"products/{slug}/tools/assign_macros.py").is_file()
    ]
    if not targets:
        return []

    def check_one(rel: str) -> str | None:
        result = subprocess.run(
            [sys.executable, str(root / rel), "--check"], cwd=root, check=False, capture_output=True, text=True
        )
        if result.returncode != 0:
            detail = (result.stderr or result.stdout).strip().splitlines()[:3]
            return f"{rel} --check failed: {' | '.join(detail)}"
        return None

    workers = min(len(targets), max(1, min(8, os.cpu_count() or 4)))
    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as pool:
        return [failure for failure in pool.map(check_one, targets) if failure is not None]


def preset_builder_failures(slugs: Iterable[str], root: Path = ROOT) -> list[str]:
    """Builds each product's bank into an empty folder and compares it with the presets that ship."""
    build = (
        "import pathlib, sys; sys.path.insert(0, sys.argv[1]); import build_presets; "
        "build_presets.PRESETS_DIR = pathlib.Path(sys.argv[2]); build_presets.main()"
    )
    failures: list[str] = []
    for slug in slugs:
        shipped = root / f"products/{slug}/presets"
        with tempfile.TemporaryDirectory() as scratch:
            result = subprocess.run(
                [sys.executable, "-B", "-c", build, str(root / f"products/{slug}/tools"), scratch],
                check=False,
                capture_output=True,
                text=True,
            )
            if result.returncode != 0:
                failures.append(f"{slug}: {(result.stderr or result.stdout).strip().splitlines()[-1]}")
                continue
            built = {path.name: path.read_bytes() for path in Path(scratch).iterdir()}
        ships = {path.name: path.read_bytes() for path in shipped.iterdir()}
        failures += [
            f"products/{slug}/presets/{name}: {'not built' if name not in built else 'built differently'}"
            for name in sorted(ships.keys() | built.keys())
            if ships.get(name) != built.get(name)
        ]
    return failures


_MODULATOR = re.compile(r"mod ?(\d+)", re.IGNORECASE)


def idle_modulator_routes(slugs: Iterable[str], root: Path = ROOT) -> list[str]:
    """Factory routes from, scaled by or into a Motion modulator that the preset leaves off."""
    hits: list[str] = []
    for slug in slugs:
        table = json.loads(read(root / f"products/{slug}/docs/parameters.json"))
        switches = {p["id"]: p["default"] != "Off" for p in table["parameters"] if p["kind"] == "toggle"}
        for path in sorted((root / f"products/{slug}/presets").glob("*.json")):
            preset = json.loads(read(path))
            values = preset.get("params", preset)
            for route in preset.get("modMatrix") or ():
                for end in ("source", "via", "dest"):
                    named = _MODULATOR.match(str(route.get(end, "")))
                    switch = f"mod{named[1]}On" if named else ""
                    if switch in switches and values.get(switch, switches[switch]) in (False, "Off"):
                        name = path.relative_to(root).as_posix()
                        hits.append(f"{name}: {route['source']} to {route['dest']}, but {switch} is off")
                        break
    return hits


def repeated_routes(slugs: Iterable[str], root: Path = ROOT) -> list[str]:
    """Factory routes held in several matrix slots that one slot would play the same.

    An amount stops at 1, which moves a linear parameter by half its range, so a preset may repeat a full route to
    move one further.
    """
    hits: list[str] = []
    for slug in slugs:
        for path in sorted((root / f"products/{slug}/presets").glob("*.json")):
            amounts: defaultdict[tuple[str, str, str | None, str], list[float]] = defaultdict(list)
            for route in json.loads(read(path)).get("modMatrix") or ():
                bend = json.dumps(route.get("map") or [])
                amounts[route["source"], route["dest"], route.get("via"), bend].append(route["amount"])
            hits += [
                f"{path.relative_to(root).as_posix()}: {source} to {dest}{f' via {via}' if via else ''}, "
                f"{len(sent)} times, {sum(sent):.4g} in all"
                for (source, dest, via, _), sent in amounts.items()
                if len(sent) > 1 and abs(sum(sent)) <= 1
            ]
    return hits


def windows_crt_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Flag getenv/sscanf calls in C/C++ unless guarded off Windows (_WIN32)."""
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/")):
        if not (root / path).is_file():
            continue
        raw = read(root / path, errors="replace")
        if "getenv" not in raw and "sscanf" not in raw:
            continue
        code = strip_c(raw)
        stack: list[tuple[str, bool]] = []
        for line_no, line in enumerate(code.split("\n"), 1):
            stripped = line.lstrip()
            if stripped.startswith("#"):
                if re.match(r"#\s*if(?:def)?\s+(?:defined\s*\(\s*_WIN32\s*\)|_WIN32\b)", stripped):
                    stack.append(("win32", False))
                elif re.match(r"#\s*(?:ifndef\s+_WIN32\b|if\s+!\s*defined\s*\(\s*_WIN32\s*\))", stripped):
                    stack.append(("not_win32", False))
                elif re.match(r"#\s*if(?:n?def)?\b", stripped):
                    stack.append(("other", False))
                elif re.match(r"#\s*else\b", stripped) and stack:
                    kind, _ = stack[-1]
                    stack[-1] = (kind, True)
                elif re.match(r"#\s*elif\b", stripped) and stack:
                    stack[-1] = ("other", False)
                elif re.match(r"#\s*endif\b", stripped) and stack:
                    stack.pop()
                continue
            off_windows = any(
                (kind == "win32" and in_else) or (kind == "not_win32" and not in_else) for kind, in_else in stack
            )
            if not off_windows and re.search(r"\b(?:std::)?(?:getenv|sscanf)\s*\(", line):
                hits.append(f"{path}:{line_no}: {line.strip()}")
    return hits


_STATIC_JUCE_INITIALISER = re.compile(r"\bstatic\b[^;{}]*\bScopedJuceInitialiser_GUI\b")
_UNCOUNTED_JUCE_START = re.compile(r"\b(?:initialiseJuce_GUI|shutdownJuce_GUI)\s*\(")


_ENABLE_TESTING = re.compile(r"^[ \t]*enable_testing[ \t]*\(", re.MULTILINE | re.IGNORECASE)


def product_enable_testing_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Products whose CMake starts testing without hba_enable_catch2_tests (cmake/StudioProject.cmake), which is
    what registers the CLAP host test for each CLAP the product builds."""
    hits: list[str] = []
    for path in sorted(files):
        if not path.startswith("products/") or not (path.endswith(("CMakeLists.txt", ".cmake"))):
            continue
        if not (root / path).is_file():
            continue
        text = "\n".join(line.split("#", 1)[0] for line in read(root / path).split("\n"))
        hits.extend(f"{path}:{text.count(chr(10), 0, match.start()) + 1}" for match in _ENABLE_TESTING.finditer(text))
    return hits


def juce_initialiser_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Flag JUCE started any way but a local ScopedJuceInitialiser_GUI. A static one shuts JUCE down at exit, in
    whatever order statics die, freeing JUCE's DeletedAtShutdown list after that list is gone when a test made it
    first. initialiseJuce_GUI and shutdownJuce_GUI are not counted, so a scoped initialiser ending shuts JUCE down
    under them, and a test after it runs with no message thread."""
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/")):
        if not (root / path).is_file():
            continue
        raw = read(root / path, errors="replace")
        if "ScopedJuceInitialiser_GUI" not in raw and "Juce_GUI" not in raw:
            continue
        for line_no, line in enumerate(strip_c(raw).split("\n"), 1):
            if _STATIC_JUCE_INITIALISER.search(line) or _UNCOUNTED_JUCE_START.search(line):
                hits.append(f"{path}:{line_no}: {line.strip()}")
    return hits


# <windows.h>, which JUCE includes, defines `near` and `far` as empty macros.
_WINDOWS_MACRO_NAME = re.compile(r"\b(?:near|far)\b")
_JUCE_SIDE = re.compile(
    r"^(?:modules/plugin-host/|products/[^/]+/plugin/|products/[^/]+/tests/plugin/"
    r"|products/livecut-redux/src/(?!engine/)|products/livecut-redux/tests/(?!engine/|core/))"
)


def windows_macro_name_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Code compiled beside JUCE that names something `near` or `far`."""
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/")):
        if not _JUCE_SIDE.match(path) or not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        for line_no, line in enumerate(code.split("\n"), 1):
            if _WINDOWS_MACRO_NAME.search(line):
                hits.append(f"{path}:{line_no}: {line.strip()}")
    return hits


# A file's createInputStream() takes no argument; a URL's takes its options or the old post flag.
_NETWORK_CODE = re.compile(
    r"\bcreateInputStream\s*\(\s*[^)\s]"
    r"|\b(?:InputStreamOptions|WebInputStream|StreamingSocket|DatagramSocket|InterprocessConnection(?:Server)?"
    r"|DownloadTask|downloadToFile|readEntire(?:Text|Binary|Xml)Stream|WebBrowserComponent"
    r"|NSURLSession\w*|NSURLConnection|NSURLRequest|NSMutableURLRequest|CFHTTPMessage\w*|CFStreamCreatePairWithSocket\w*"
    r"|curl_\w+|WinHttp\w+|InternetOpen\w*|InternetConnect\w*|getaddrinfo|gethostbyname)\b"
)
_JUCE_APP = re.compile(r"\bjuce_add_(?:plugin|gui_app|console_app)\s*\(")


# Stage's plug-ins talk to the Stage Screen, an app on the same computer, and its test stands in for that app. A socket
# may open in these two files alone, and only to or on this computer's own loopback address.
LOOPBACK_FILES = ("products/stage/plugin/src/ScreenLink.cpp", "products/stage/tests/plugin/fake_screen.h")
_LOOPBACK_CALL = re.compile(r"\b(connect|createListener|bindToPort)\s*\(([^;]*?)\)")
_LOOPBACK_NAME = re.compile(r'\bkThisComputer\s*=\s*"127\.0\.0\.1"\s*;')
_HOST_LITERAL = re.compile(
    r'"(?:[a-z]+://[^"]*|\d{1,3}(?:\.\d{1,3}){3}|localhost|[\w-]+(?:\.[\w-]+)*\.[a-z]{2,})"', re.I
)


def loopback_hits(path: str, raw: str) -> list[str]:
    """What a loopback file does beyond a TCP socket to 127.0.0.1: another kind of network code, a call that names no
    loopback address, or any other host written in it."""
    code = strip_c(raw)
    hits = [
        f"{path}:{line_no}: {line.strip()}"
        for line_no, line in enumerate(code.split("\n"), 1)
        if _NETWORK_CODE.search(line.replace("StreamingSocket", ""))
    ]
    named = _LOOPBACK_NAME.search(raw) is not None
    # strip_c blanks the strings a call holds, so the calls are read from the source.
    for call in _LOOPBACK_CALL.finditer(raw):
        arguments = call[2]
        if '"127.0.0.1"' not in arguments and not (named and "kThisComputer" in arguments):
            hits.append(f"{path}:{raw.count(chr(10), 0, call.start()) + 1}: {call[0]} names no loopback address")
    hits.extend(
        f"{path}:{raw.count(chr(10), 0, host.start()) + 1}: {host[0]} is another host"
        for host in _HOST_LITERAL.finditer(raw)
        if host[0] != '"127.0.0.1"'
    )
    return hits


def network_code_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/")):
        if not (root / path).is_file():
            continue
        raw = read(root / path, errors="replace")
        if path in LOOPBACK_FILES:
            hits.extend(loopback_hits(path, raw))
            continue
        code = strip_c(raw)
        if path in {"products/afterbar/Provider.mm", "products/afterbar/Curl.cpp"}:
            # The only connected operation is a musician's explicit OpenAI request. Never follow redirects.
            guard = "completion(nil);" if path.endswith(".mm") else "set(CURLOPT_FOLLOWLOCATION, 0L);"
            if re.findall(r'https?://[^"]+', raw) != ["https://api.openai.com/v1/responses"] or guard not in code:
                hits.append(f"{path}: send only to the OpenAI Responses endpoint and reject redirects")
            continue
        for line_no, line in enumerate(code.split("\n") if _NETWORK_CODE.search(code) else (), 1):
            if _NETWORK_CODE.search(line):
                hits.append(f"{path}:{line_no}: {line.strip()}")
    for path in sorted(files):
        if not (path.startswith("products/") and Path(path).name == "CMakeLists.txt") or not (root / path).is_file():
            continue
        text = _strip_cmake_comments(read(root / path, errors="replace"))
        apps = len(_JUCE_APP.findall(text))
        hits.extend(
            f"{path}: {apps} JUCE target(s) but {text.count(flag)} {flag}"
            for flag in ("JUCE_USE_CURL=0", "JUCE_WEB_BROWSER=0")
            if apps and text.count(flag) < apps
        )
    return hits


def visage_on_resize_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/")):
        if not (root / path).is_file():
            continue
        raw = read(root / path, errors="replace")
        if "onResize" not in raw:
            continue
        code = strip_c(raw)
        for line_no, line in enumerate(code.split("\n"), 1):
            if re.search(r"\bonResize\s*\(\s*\)\s*=(?!=)", line):
                hits.append(f"{path}:{line_no}: {line.strip()}")
    return hits


def _function_bodies(code: str, name_pattern: str) -> list[tuple[int, str]]:
    """Return (start_line, body_text) for every top-level/member function whose name matches name_pattern."""
    found: list[tuple[int, str]] = []
    pattern = re.compile(rf"\b(?:{name_pattern})\s*\([^;{{}}]*\)[^{{;]*\{{", re.S)
    for match in pattern.finditer(code):
        start_line = code.count("\n", 0, match.start()) + 1
        depth = 1
        pos = match.end()
        while pos < len(code) and depth > 0:
            if code[pos] == "{":
                depth += 1
            elif code[pos] == "}":
                depth -= 1
            pos += 1
        found.append((start_line, code[match.end() : pos - 1]))
    return found


def focus_in_mouse_down_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/")):
        if not (root / path).is_file():
            continue
        raw = read(root / path, errors="replace")
        if "requestKeyboardFocus" not in raw or "mouseDown" not in raw:
            continue
        code = strip_c(raw)
        for start_line, body in _function_bodies(code, r"mouseDown"):
            for offset, line in enumerate(body.split("\n")):
                if re.search(r"\brequestKeyboardFocus\s*\(", line):
                    hits.append(f"{path}:{start_line + offset}: {line.strip()}")
    return hits


AUDIO_FILES_HEADER = "modules/plugin-host/core/include/hba/host/audio_files.h"
_C_STRING = re.compile(r'"(?:\\.|[^"\\\n])*"')


def audio_file_types(root: Path = ROOT) -> list[str]:
    """The shared list's extensions without their dots (wav, bwf, ...), as kAudioFileExtensions spells them."""
    header = root / AUDIO_FILES_HEADER
    if not header.is_file():
        return []
    listed = re.search(r"kAudioFileExtensions\s*\{([^}]*)\}", read(header))
    return [name.lower() for name in re.findall(r'"\.(\w+)"', listed.group(1))] if listed else []


def audio_format_list_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """String literals in shipped product and module code that name two or more of the shared audio file types."""
    types = audio_file_types(root)
    if not types:
        return []
    named = re.compile(r"(?<!\w)\.?(" + "|".join(types) + r")(?!\w)", re.I)
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/")):
        if path == AUDIO_FILES_HEADER or any(
            part in path for part in ("/tests/", "/tools/", "/studies/", "/third_party/")
        ):
            continue
        if not (root / path).is_file():
            continue
        raw = read(root / path, errors="replace")
        if not named.search(raw):
            continue
        for line_no, line in enumerate(strip_c(raw, keep_strings=True).split("\n"), 1):
            hits.extend(
                f"{path}:{line_no}: {literal}"
                for literal in _C_STRING.findall(line)
                if len({name.lower() for name in named.findall(literal)}) >= 2
            )
    return hits


_FORBIDDEN_QUALITY = re.compile(r"\b(?:Live|HQ)\b", re.I)


def quality_label_hits(slugs: Iterable[str], root: Path = ROOT) -> list[str]:
    hits: list[str] = []
    for slug in slugs:
        ref = root / f"products/{slug}/docs/parameters.json"
        if not ref.is_file():
            continue
        data = json.loads(read(ref))
        for param in data.get("parameters", []):
            if "quality" not in param.get("id", "").lower() and "quality" not in param.get("name", "").lower():
                continue
            hits.extend(
                f"products/{slug}/docs/parameters.json: quality choice {choice!r}"
                for choice in param.get("choices", [])
                if _FORBIDDEN_QUALITY.search(str(choice))
            )
    return hits


_MOD_SWING_ID = re.compile(r"^mod\d+Swing$")
_MOD_HZ_ID = re.compile(r"^mod\d+Hz$")
_LEADING_NUMBER = re.compile(r"^\s*([+-]?\d+(?:\.\d+)?)")


def _parse_leading_float(text: object) -> float | None:
    m = _LEADING_NUMBER.match(str(text))
    return float(m.group(1)) if m else None


def motion_parameter_range_gaps(slugs: Iterable[str], root: Path = ROOT) -> list[str]:
    gaps: list[str] = []
    for slug in slugs:
        ref = root / f"products/{slug}/docs/parameters.json"
        if not ref.is_file():
            continue
        data = json.loads(read(ref))
        for param in data.get("parameters", []):
            pid = str(param.get("id", ""))
            if _MOD_SWING_ID.match(pid):
                lo = _parse_leading_float(param.get("min", ""))
                hi = _parse_leading_float(param.get("max", ""))
                if lo != 50.0 or hi != 75.0:
                    gaps.append(
                        f"products/{slug}/docs/parameters.json: {pid} range is {param.get('min')!r}..{param.get('max')!r} "
                        "(expected 50%..75% to match hba::dsp::kLaneSwingMin..kLaneSwingMax)"
                    )
            elif _MOD_HZ_ID.match(pid):
                hi = _parse_leading_float(param.get("max", ""))
                if hi is None or hi > 20.0 + 1e-6:
                    gaps.append(
                        f"products/{slug}/docs/parameters.json: {pid} max is {param.get('max')!r} "
                        "(expected <= 20 Hz to match hba::dsp::kLaneMaxHz)"
                    )
    return gaps


# A press on a stage's pad shapes the notes a keyboard or a clip is playing; it plays one of its own only once the
# player turns Touch Play on. Where the surface is the instrument itself, it may start on or have no switch at all.
TOUCH_PLAY_ON_AT_START: dict[str, str] = {
    "kymogram": "a sampler's stage plays its sample",
}
PAD_WITHOUT_TOUCH_PLAY: dict[str, str] = {
    "cutline": "the PLAY pad is a performance surface: playing it is what it is for",
}


def touch_play_gaps(slugs: Iterable[str], root: Path = ROOT) -> list[str]:
    gaps: list[str] = []
    for slug in slugs:
        ref = root / f"products/{slug}/docs/parameters.json"
        if not ref.is_file():
            continue
        params = {str(p.get("id", "")): p for p in json.loads(read(ref)).get("parameters", [])}
        where = f"products/{slug}/docs/parameters.json"
        touch = params.get("touchPlay")
        plays = "padTouch" in params or any(
            "setTouchPlay" in read(model) for model in (root / f"products/{slug}/ui/include").glob("*/ui/model.h")
        )
        if slug in PAD_WITHOUT_TOUCH_PLAY:
            if touch is not None or not plays:
                gaps.append(f"{where}: {slug} is in PAD_WITHOUT_TOUCH_PLAY but no longer needs to be; remove it")
        elif touch is None and plays:
            gaps.append(
                f"{where}: the stage can play a note (a padTouch parameter, or setTouchPlay in its ui model) but "
                "there is no touchPlay. Add a touchPlay toggle (Off, not automatable, kept out of presets and Undo) "
                "and sound the stage's own note only while it is on; if a press on this surface is meant to play, "
                "add the product to PAD_WITHOUT_TOUCH_PLAY with the reason"
            )
        if touch is None:
            continue
        if slug in TOUCH_PLAY_ON_AT_START:
            if touch.get("default") != "On":
                gaps.append(f"{where}: {slug} is in TOUCH_PLAY_ON_AT_START but starts Off; remove it")
        elif touch.get("default") != "Off":
            gaps.append(
                f"{where}: touchPlay starts {touch.get('default')!r}. Start it Off, so a press on the stage moves the "
                "notes being played and adds none; if the stage is the instrument itself, add the product to "
                "TOUCH_PLAY_ON_AT_START with the reason"
            )
        if touch.get("automatable", False):
            gaps.append(
                f"{where}: touchPlay is automatable; it is the player's setting, so keep it off the host's list"
            )
    return gaps


# A stage's press, HOLD and chord live once, in hba::kit::TouchAudition, so a fix to how a press ends reaches every
# stage; these are the names a stage's own copy of that state goes by.
_HAND_TOUCH_STATE = re.compile(r"\b(?:touching_|heldTouch_|touchChord_|touchFiring_|chordWheel_)\b")


def touch_audition_gaps(slugs: Iterable[str], root: Path = ROOT) -> list[str]:
    gaps: list[str] = []
    for slug in slugs:
        ref = root / f"products/{slug}/docs/parameters.json"
        if not ref.is_file():
            continue
        params = {str(p.get("id", "")) for p in json.loads(read(ref)).get("parameters", [])}
        if "touchPlay" not in params:
            continue
        sources = sorted((root / f"products/{slug}/ui/src").glob("*.cpp"))
        texts = {path: read(path) for path in sources}
        code = {path: [line.split("//")[0] for line in text.splitlines()] for path, text in texts.items()}
        if not any("TouchAudition" in line for lines in code.values() for line in lines):
            gaps.append(
                f"products/{slug}/ui/src: the stage plays with Touch Play on but keeps no hba::kit::TouchAudition. "
                "Keep its press, HOLD and chord there (hba/kit/touch.h), giving it only how the product plays"
            )
        for path, lines in code.items():
            for line_no, line in enumerate(lines, 1):
                if match := _HAND_TOUCH_STATE.search(line):
                    gaps.append(
                        f"{path.relative_to(root).as_posix()}:{line_no}: {match.group(0)} is a stage's own touch "
                        "state; use the hba::kit::TouchAudition's (touching(), held(), chord(), wheel())"
                    )
    return gaps


_CLAIM_WORDS = re.compile(r"\b(?:analog|zero[- ]latency|true[- ]peak|linear[- ]phase|bit[- ]perfect)\b", re.I)

# Measured claims and established model names allowed in product README, UI and About text. Every entry must
# stay live (stale_measured_claims fails if one disappears).
MEASURED_CLAIMS: tuple[tuple[str, str], ...] = (
    ("products/backplane/README.md", "4× true-peak limiter"),
    ("products/backplane/README.md", "4× oversampled true-peak lookahead limiter"),
    ("products/backplane/ui/src/deck.cpp", "True-Peak Limiter"),
    ("products/phase-weld/README.md", "4× true-peak lookahead limiter"),
    ("products/phase-weld/ui/src/deck.cpp", "4x true-peak limiter"),
    ("products/phase-weld/ui/src/deck.cpp", "4x True-Peak Limiter"),
    ("products/resolvent/README.md", "4× true-peak limiter"),
    ("products/kick-stencil/README.md", "bridged-T analog drum resonator"),
    ("products/kick-stencil/ui/src/deck.cpp", "True peak out"),
    ("products/subprint/README.md", "7-voice analog Reese"),
    ("products/subprint/README.md", "`Analog Reese`"),
    ("products/subprint/ui/src/deck.cpp", "True-peak limiter"),
    ("products/torus-glide/README.md", "4× true-peak look-ahead limiter"),
    ("products/hba-2x9/README.md", "**Analog Ladder**"),
)


_PAD_HINTS = re.compile(r"kPerfPadHints\{([^}]*)\}")
_NOTE_NAME = re.compile(r"(?<![\w#])([A-G]#?-?\d)(?![\w#])")


def pad_midi_range_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Each line of Cutline's README or release notes that names Pad MIDI's keys names the ones
    kPerfPadHints (core/include/cl/pattern.h) says the engine reads."""
    pattern = root / "products/cutline/core/include/cl/pattern.h"
    if not pattern.is_file():
        return []
    found = _PAD_HINTS.search(read(pattern))
    if found is None:
        return ["products/cutline/core/include/cl/pattern.h: no kPerfPadHints"]
    hints = re.findall(r'"([^"]+)"', found.group(1))
    hits: list[str] = []
    for path in files:
        if path != "products/cutline/README.md" and not path.startswith("products/cutline/docs/releases/"):
            continue
        for number, line in enumerate(read(root / path).splitlines(), 1):
            if "Pad MIDI" not in line:
                continue
            names = _NOTE_NAME.findall(line)
            if names and (any(name not in hints for name in names) or not {hints[0], hints[-1]} <= set(names)):
                hits.append(f"{path}:{number}: names {', '.join(names)}; Pad MIDI is {hints[0]} to {hints[-1]}")
    return hits


def _claim_files(files: Iterable[str]) -> list[str]:
    result: list[str] = []
    for path in sorted(files):
        if not path.startswith("products/"):
            continue
        name = Path(path).name
        if name == "README.md" or (("/ui/src/" in path or "About" in name) and Path(path).suffix in _C_SUFFIXES):
            result.append(path)
    return result


def measured_claim_hits(
    files: Iterable[str], allow: Collection[tuple[str, str]] = MEASURED_CLAIMS, root: Path = ROOT
) -> tuple[list[str], list[str]]:
    by_path: dict[str, list[str]] = {}
    for path, snippet in allow:
        by_path.setdefault(path, []).append(snippet)
    seen: set[tuple[str, str]] = set()
    hits: list[str] = []
    for path in _claim_files(files):
        if not (root / path).is_file():
            continue
        raw = read(root / path, errors="replace")
        text = strip_c(raw, keep_strings=True) if Path(path).suffix in _C_SUFFIXES else raw
        allowed = by_path.get(path, [])
        for line_no, line in enumerate(text.split("\n"), 1):
            if not _CLAIM_WORDS.search(line):
                continue
            matched = [snippet for snippet in allowed if snippet in line]
            if matched:
                for snippet in matched:
                    seen.add((path, snippet))
            else:
                hits.append(f"{path}:{line_no}: {line.strip()}")
    stale = [f"{path}: {snippet!r}" for path, snippet in allow if (path, snippet) not in seen]
    return hits, stale


# Other companies' product names, and artists' names, that a studio product, preset or page never uses to say what
# it is or sounds like, in anything shipped or published. Names for what a product works with (Cutline's kit maps,
# DAWs, plug-in formats) are not listed.
OTHER_MARKS: tuple[str, ...] = (
    "Virus",
    "DSP56300",
    "Nord",
    "Clavia",
    "Kemper",
    "E-MU",
    "E-mu",
    "Morpheus",
    "Proteus",
    "Buchla",
    "MS-20",
    "Korg",
    "Moog",
    "Minimoog",
    "Roland",
    "MPC",
    "Akai",
    "Serum",
    "Omnisphere",
    "Kontakt",
    "Oberheim",
    "TB-303",
    "TR-808",
    "TR-909",
    "Rhodes",
    "Vocaloid",
)
ARTIST_NAMES: tuple[str, ...] = (
    "Mefjus",
    "SOPHIE",
    "Squarepusher",
    "Burial",
    "Photek",
    "Noisia",
    "Phace",
    "Skream",
    "Aphex Twin",
    "Goldie",
    "Calyx",
    "Teebee",
    "Dillinja",
    "Ed Rush",
    "Alix Perez",
    "Ivy Lab",
    "Billain",
    "Sub Focus",
    "Skrillex",
)
# Names of ours retired because another maker's product used them first: the Virus TI's oscillator, overdrive and
# boost names, and the pedals one of them and a module's short code echoed. The overdrive names and the code are
# ordinary words, so they stand here as the label strings and phrases that named a drive, not as the words.
_DRIVE_WORDS = ("Mint", "Curry", "Saffron", "Onion", "Pepper", "Chili")
RETIRED_NAMES: tuple[str, ...] = (
    "HyperSaw",
    "Hypersaw",
    "hypersaw",
    "Rate+Follow",
    "Analog Boost",
    "Spice",
    "Tube Screamer",
    "tube screamer",
    *(f'"{word}"' for word in (*_DRIVE_WORDS, "RAT")),
    *(
        f"{word} {kind}"
        for word in _DRIVE_WORDS
        for kind in ("Drive", "Overdrive", "Fuzz", "Bite", "Metal", "Stomp", "Screamer")
    ),
)
# Records whose drum breaks are known by the record's name. "Think" is also an ordinary word, so it stands here as the
# label string that named a pattern or preset.
RECORDING_NAMES: tuple[str, ...] = ("Amen", '"Think"', "Think Var")
# (name, glob): a file where a listed name may stand. Every entry must still match something.
ALLOWED_NAMES: tuple[tuple[str, str], ...] = (
    ("*", "products/*/core/include/*/renamed.h"),  # what a release renamed, so old presets and sessions still load
    # A published clip's or picture's file name: its URL, kept so links to it hold.
    ("Amen", "web/public/audio/*/*amen*.mp3"),
)

_SHIPPED = re.compile(
    r"^(?:products/[^/]+/(?:presets|docs|press|brand|patterns|fills|voices|packaging)/"
    r"|products/[^/]+/(?:README\.md|CMakeLists\.txt)$|design/|cmake/"
    r"|products/[^/]+/(?:core|engine|ui|plugin|src)/|modules/[^/]+/(?:core/)?(?:include|src)/"
    r"|factory/(?:release|showcase)/"
    r"|web/(?:app|lib|content|public)/|README\.md$|studio\.json$)"
)
_NOT_SHIPPED = re.compile(r"(?:^|/)(?:tests?|fixtures)/|(?:^|/)test_[^/]*$|(?:^|/)(?:LICEN[CS]E|NOTICE|COPYING)[^/]*$")
# Text an installer, a script that writes one, or a picture shows; "" is a script without a suffix.
_SHIPPED_TEXT = {
    ".md",
    ".json",
    ".ts",
    ".tsx",
    ".js",
    ".mjs",
    ".txt",
    ".html",
    ".cmake",
    ".svg",
    ".py",
    ".sh",
    ".ps1",
    ".nsi",
    ".swift",
    ".plist",
    ".in",
    "",
} | _C_SUFFIXES


def _shown_text(path: str, text: str) -> list[tuple[int, str]]:
    """What a file shows: a C++ file's string literals, a CMake file without its comments, any other file whole."""
    if Path(path).suffix in _C_SUFFIXES or path.endswith((".h.in", ".cpp.in")):
        return [
            (text.count("\n", 0, m.start()) + 1, m.group())
            for m in _C_TOKENS.finditer(text)
            if m.lastgroup not in ("line", "block") and m.group().startswith(('"', 'R"'))
        ]
    if Path(path).suffix == ".cmake" or Path(path).name == "CMakeLists.txt":
        text = _strip_cmake_comments(text)
    return list(enumerate(text.split("\n"), 1))


def other_name_hits(
    files: Iterable[str],
    names: Iterable[str] = OTHER_MARKS + ARTIST_NAMES + RETIRED_NAMES + RECORDING_NAMES,
    allow: Collection[tuple[str, str]] = ALLOWED_NAMES,
    root: Path = ROOT,
) -> tuple[list[str], list[str]]:
    """Each place a listed name stands in shipped or published text or in a shipped file's or folder's name (a
    preset's, a clip's: any case, words split by - or _), and each allowed (name, glob) that matched nothing."""
    names = tuple(names)
    in_text = {name: re.compile(rf"(?<![\w-]){re.escape(name)}(?!\w)") for name in names}
    spaced = {name: re.escape(name).replace(r"\ ", "[-_ ]") for name in names}
    in_file_name = {name: re.compile(rf"(?<![a-z0-9]){spaced[name]}(?![a-z0-9])", re.I) for name in names}
    # Every name tried on every line of every file is 40 million searches. One search says whether any name stands
    # in a file's or folder's name, and a name is tried on a file's lines only when the file's text holds it at all:
    # a line and a C++ string literal are both pieces of that text.
    any_file_name = re.compile(rf"(?<![a-z0-9])(?:{'|'.join(spaced.values())})(?![a-z0-9])", re.I)
    any_text = re.compile("|".join(re.escape(name) for name in names)) if names else None
    seen: set[tuple[str, str]] = set()
    hits: list[str] = []
    folders: set[str] = set()

    def found(path: str, mark: str, where: str) -> None:
        allowed = [(m, g) for m, g in allow if m in ("*", mark) and fnmatch.fnmatchcase(path, g)]
        if allowed:
            seen.update(allowed)
        else:
            hits.append(f"{where}: {mark}")

    for path in sorted(files):
        if not _SHIPPED.match(path) or _NOT_SHIPPED.search(path):
            continue
        entry = Path(path)
        name, stem, suffix = entry.name, entry.stem, entry.suffix
        for folder in (str(parent) for parent in entry.parents if str(parent) != "."):
            if folder not in folders:
                folders.add(folder)
                folder_name = Path(folder).name
                if any_file_name.search(folder_name):
                    for mark, pattern in in_file_name.items():
                        if pattern.search(folder_name):
                            found(folder, mark, f"{folder}/ (its name)")
        # A source file's name does not ship; what it shows does.
        if suffix not in _C_SUFFIXES and any_file_name.search(stem):
            for mark, pattern in in_file_name.items():
                if pattern.search(stem):
                    found(path, mark, f"{path} (its name)")
        if suffix not in _SHIPPED_TEXT and name != "CMakeLists.txt":
            continue
        try:
            text = read(root / path)
        except (OSError, UnicodeDecodeError):
            continue
        if any_text is None or not any_text.search(text):
            continue
        held = [(mark, pattern) for mark, pattern in in_text.items() if mark in text]
        if not held:
            continue
        for number, chunk in _shown_text(path, text):
            for mark, pattern in held:
                if pattern.search(chunk):
                    found(path, mark, f"{path}:{number}")
    stale = [f"({mark!r}, {glob!r})" for mark, glob in allow if (mark, glob) not in seen]
    return hits, stale


KIT_ALERT_HUE = 28.0
MIN_ALERT_HUE_GAP = 15.0


def preset_save_gaps(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    """Where a product saves a preset other than through the shared path: its bank is an hba::host::StudioPresetBank
    (Presets.h) or its Presets.cpp writes with hba::host::writeUserPreset, neither writing nor picking a file itself;
    its PluginModel.h derives from hba::host::StudioPluginModel or asks through hba::host::PresetSaveDialog."""
    gaps: list[str] = []
    for slug in slugs:
        prefix = f"products/{slug}/"
        own = [
            path
            for path in sorted(files)
            if path.startswith(prefix) and "/tests/" not in path and "/tools/" not in path
        ]
        presets = [path for path in own if Path(path).name == "Presets.cpp"]
        models = [path for path in own if Path(path).name == "PluginModel.h"]
        if not presets:
            gaps.append(f"{prefix}: no Presets.cpp")
        if not models:
            gaps.append(f"{prefix}: no PluginModel.h")
        for path in presets:
            if not (root / path).is_file():
                continue
            code = strip_c(read(root / path, errors="replace"))
            header = (root / path).with_suffix(".h")
            shared_bank = header.is_file() and re.search(
                r"\bStudioPresetBank\s*<", strip_c(read(header, errors="replace"))
            )
            if not shared_bank and "writeUserPreset(" not in code:
                gaps.append(f"{path}: does not save through hba::host::StudioPresetBank or writeUserPreset")
            for line_no, line in enumerate(code.split("\n"), 1):
                if re.search(r"\breplaceWithText\s*\(|\bFileChooser\b", line):
                    gaps.append(f"{path}:{line_no}: writes or picks a preset file itself")
        for path in models:
            if not (root / path).is_file():
                continue
            code = strip_c(read(root / path, errors="replace"))
            if not re.search(r"\bStudioPluginModel\s*<", code) and "PresetSaveDialog" not in code:
                gaps.append(f"{path}: does not ask through hba::host::StudioPluginModel or PresetSaveDialog")
    return gaps


def program_list_gaps(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    """Where a product's presets/programs.txt, the host's program list (hba/host/host_programs.h), is not each factory
    preset in presets/ once under a name no other carries, or where its processor answers the host otherwise."""
    gaps: list[str] = []
    for slug in slugs:
        folder = f"products/{slug}/presets/"
        factory = {
            path[len(folder) :]
            for path in files
            if path.startswith(folder) and path.endswith(".json") and "/" not in path[len(folder) :]
        }
        if not factory:
            continue
        listing = folder + "programs.txt"
        if listing not in files or not (root / listing).is_file():
            gaps.append(f"{listing}: missing")
            continue
        lines = [line.strip() for line in read(root / listing).splitlines() if line.strip()]
        seen: set[str] = set()
        names: dict[str, str] = {}
        for number, line in enumerate(lines):
            if line in seen:
                gaps.append(f"{listing}: {line} is listed twice")
            elif line not in factory:
                gaps.append(f"{listing}: {line} is not a preset in {folder}")
            else:
                name = json.loads(read(root / folder / line)).get("name", "")
                if name in names:
                    gaps.append(f"{listing}: program {number} ({line}) is named {name!r}, as {names[name]} is")
                names[name] = line
            seen.add(line)
        gaps.extend(f"{listing}: {missing} is not listed" for missing in sorted(factory - seen))
        processors = [
            path
            for path in sorted(files)
            if path.startswith(f"products/{slug}/")
            and _PROCESSOR.match(path)
            and path.endswith(".h")
            and "/tests/" not in path
        ]
        gaps.extend(
            f"{path}: does not answer the host's program calls through hba::host::HostPrograms"
            for path in processors
            if (root / path).is_file() and "HostPrograms" not in strip_c(read(root / path, errors="replace"))
        )
    return gaps


def program_order_changes(slugs: Iterable[str], root: Path = ROOT, base: str = "origin/main") -> list[str]:
    """Where a product's programs.txt drops a program `base` lists, moves one, or puts a new one before it: a host
    keeps a program by its number. A file renamed in place (its line changed, every other line where it was) keeps
    its number. The branch answers for what `base` held where it left it, not for programs `base` has gained since:
    the merge queue checks the two together. Nothing is checked where `base` is not at hand (a shallow clone)."""
    changes: list[str] = []
    fork = subprocess.run(
        ["git", "merge-base", base, "HEAD"], cwd=root, check=False, capture_output=True, text=True
    ).stdout.strip()
    if not fork:
        return changes
    for slug in slugs:
        listing = f"products/{slug}/presets/programs.txt"
        shown = subprocess.run(
            ["git", "show", f"{fork}:{listing}"], cwd=root, check=False, capture_output=True, text=True
        )
        if shown.returncode != 0 or not (root / listing).is_file():
            continue
        before = [line.strip() for line in shown.stdout.splitlines() if line.strip()]
        now = [line.strip() for line in read(root / listing).splitlines() if line.strip()]
        for number, old in enumerate(before):
            new = now[number] if number < len(now) else None
            if new == old or (new is not None and old not in now and new not in before):
                continue
            if old not in now:
                changes.append(f"{listing}: {old}, program {number} on {base}, is gone")
            else:
                changes.append(f"{listing}: program {number} is {new}, where {base} has {old}")
            break
    return changes


_PRODUCT_TOOL = re.compile(r"^products/[^/]+/tools/[^/]+\.py$")
# macros_lib's main reads the command line for every assign_macros.py, imported by name or through the module.
_SHARED_MAIN = re.compile(
    r"^from macros_lib import (?:\([^)]*?|[^(\n]*?)\bmain\b|^import macros_lib(?: as (?P<name>\w+))?$(?s:.*)\b(?:macros_lib|(?P=name))\.main\(",
    re.M,
)


def tools_deaf_to_help(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Product scripts that never read their command line, so `--help` runs them and rewrites the presets."""
    hits: list[str] = []
    for path in files:
        if not _PRODUCT_TOOL.match(path) or not (root / path).is_file():
            continue
        text = read(root / path)
        if '__name__ == "__main__"' in text and "argparse" not in text and not _SHARED_MAIN.search(text):
            hits.append(path)
    return hits


def alert_hue_hits(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    hits: list[str] = []
    for slug in slugs:
        path = f"products/{slug}/ui/src/theme.h"
        if path not in files or not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        match = re.search(r"\bkHue\s*=\s*([0-9]+(?:\.[0-9]+)?)f?\s*;", code)
        if not match:
            continue
        hue = float(match.group(1)) % 360.0
        gap = min(abs(hue - KIT_ALERT_HUE), 360.0 - abs(hue - KIT_ALERT_HUE))
        if gap < MIN_ALERT_HUE_GAP:
            hits.append(f"{path}: kHue={hue:g} is only {gap:.1f} deg from kit alert red ({KIT_ALERT_HUE:g})")
    return hits


def _enclosing_block(code: str, pos: int) -> tuple[int, str] | None:
    depth = 0
    open_brace = -1
    for i in range(pos - 1, -1, -1):
        if code[i] == "}":
            depth += 1
        elif code[i] == "{":
            if depth == 0:
                open_brace = i
                break
            depth -= 1
    if open_brace == -1:
        return None
    depth = 1
    end = open_brace + 1
    while end < len(code) and depth > 0:
        if code[end] == "{":
            depth += 1
        elif code[end] == "}":
            depth -= 1
        end += 1
    return open_brace, code[open_brace + 1 : end - 1]


def kit_ordering_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    hits: list[str] = []
    for path in sorted(files):
        if not (path.startswith("products/") and "/ui/src/" in path and path.endswith(".cpp")):
            continue
        if not (root / path).is_file():
            continue
        raw = read(root / path, errors="replace")
        if "addMotion" not in raw and "envelopeZone" not in raw:
            continue
        code = strip_c(raw)
        for match in re.finditer(r"\baddMotion\s*\(", code):
            block = _enclosing_block(code, match.start())
            if block is None:
                continue
            open_brace, body = block
            rel_pos = match.start() - (open_brace + 1)
            line_no = code.count("\n", 0, match.start()) + 1
            add_values = re.search(r"\baddMotionValues\s*\(", body)
            if not add_values or add_values.start() > rel_pos:
                hits.append(f"{path}:{line_no}: call addMotionValues before addMotion")
            semi = body.find(";", rel_pos)
            tail = body[semi + 1 :].strip() if semi != -1 else ""
            if tail and not re.fullmatch(r"return\s+[^;]+;", tail):
                hits.append(f"{path}:{line_no}: addMotion must be last so its browser draws over the page")
        for match in re.finditer(r"\benvelopeZone\s*\(", code):
            block = _enclosing_block(code, match.start())
            if block is None:
                continue
            open_brace, body = block
            rel_pos = match.start() - (open_brace + 1)
            line_no = code.count("\n", 0, match.start()) + 1
            if re.search(r"\.onLayout\s*=", body[:rel_pos]):
                hits.append(f"{path}:{line_no}: call envelopeZone before chaining onto onLayout")
    return hits


_KIT_PAGE = re.compile(r"\bmake_unique\s*<\s*(?:hba::kit::)?Page\s*>\s*\(")
_SIGNATURE = re.compile(r"(\w+)\s*\((?:[^()]|\([^()]*\))*\)\s*(?:const\s*)?(?:noexcept\s*)?(?:->[^{};]*)?$")
_NOT_FUNCTIONS = {"if", "for", "while", "switch", "catch"}
_MOTION_EYEBROW = re.compile(r'"MOTION\s+(?:\\xc2\\xb7|·)')

# Station pages (outside the Motion tab) that go without a role line, as (path, function): Subprint's Strata
# page has no room left in its column, Backplane's lane and master pages have none written. Every entry must stay
# live (role_line_gaps reports one that has a role line or is gone).
ROLE_LINE_EXEMPT: tuple[tuple[str, str], ...] = (
    ("products/apside/ui/src/deck.cpp", "envelopesPage"),
    ("products/backplane/ui/src/deck.cpp", "lanePage"),
    ("products/backplane/ui/src/deck.cpp", "masterPage"),
    ("products/nitride/ui/src/deck.cpp", "envelopesPage"),
    ("products/subprint/ui/src/deck.cpp", "strataPage"),
    ("products/varactor/ui/src/deck.cpp", "voicingPage"),
)


def _enclosing_function(code: str, pos: int) -> tuple[str, int, str] | None:
    while True:
        block = _enclosing_block(code, pos)
        if block is None:
            return None
        open_brace, body = block
        head = code[:open_brace].rstrip()
        signature = _SIGNATURE.search(head)
        if signature and signature.group(1) not in _NOT_FUNCTIONS:
            return str(signature.group(1)), open_brace, body
        if re.search(r"\b(?:namespace|class|struct)\b[^;{}()]*$", head):
            return None
        pos = open_brace


def role_line_gaps(
    files: Iterable[str], exempt: Collection[tuple[str, str]] = ROLE_LINE_EXEMPT, root: Path = ROOT
) -> tuple[list[str], list[str]]:
    """Each kit Page a product's deck builds outside its Motion tab (no "MOTION · ..." eyebrow) calls setRole:
    the plain sentence under the title that says what the page is for."""
    hits: list[str] = []
    seen: set[tuple[str, str]] = set()
    for path in sorted(files):
        if not (path.startswith("products/") and "/ui/src/" in path and path.endswith(".cpp")):
            continue
        if not (root / path).is_file():
            continue
        raw = read(root / path, errors="replace")
        if "make_unique" not in raw:
            continue
        code = strip_c(raw, keep_strings=True)
        for match in _KIT_PAGE.finditer(code):
            found = _enclosing_function(code, match.start())
            if found is None:
                continue
            name, _, body = found
            if _MOTION_EYEBROW.search(body):
                continue
            if "setRole(" in body:
                continue
            if (path, name) in exempt:
                seen.add((path, name))
                continue
            line_no = code.count("\n", 0, match.start()) + 1
            hits.append(f"{path}:{line_no}: {name} builds a page with no role line")
    stale = [f"{path}: {name}" for path, name in exempt if (path, name) not in seen]
    return hits, stale


def x11_drag_release_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    hits: list[str] = []
    helper = "modules/plugin-host/include/hba/host/external_file_drag.h"
    drag_methods: set[str] = {"onDragOut"}
    c_files = _c_files(sorted(files), ("products/", "modules/"))
    for path in c_files:
        if not (root / path).is_file():
            continue
        raw = read(root / path, errors="replace")
        if "performExternalDragDropOfFiles" not in raw and "dragExternalFile" not in raw:
            continue
        code = strip_c(raw)
        if path != helper and re.search(r"\bperformExternalDragDropOfFiles\s*\(", code):
            for line_no, line in enumerate(code.split("\n"), 1):
                if re.search(r"\bperformExternalDragDropOfFiles\s*\(", line):
                    hits.append(
                        f"{path}:{line_no}: call hba::host::dragExternalFile instead of performExternalDragDropOfFiles"
                    )
        if "dragExternalFile" in code:
            for m in re.finditer(r"\b([A-Za-z_]\w*)\s*\([^;{}]*\)[^{;]*\{", code):
                name = m.group(1)
                if not name.startswith("drag"):
                    continue
                depth, pos = 1, m.end()
                while pos < len(code) and depth > 0:
                    depth += (code[pos] == "{") - (code[pos] == "}")
                    pos += 1
                if "dragExternalFile" in code[m.end() : pos - 1]:
                    drag_methods.add(name)
    method_re = re.compile(r"\b(?:" + "|".join(re.escape(m) for m in sorted(drag_methods)) + r")\s*\(")
    for path in c_files:
        if not ("/ui/src/" in path or path.startswith("modules/visage-ui/src/")) or not (root / path).is_file():
            continue
        raw = read(root / path, errors="replace")
        if "mouseDrag" not in raw:
            continue
        code = strip_c(raw)
        for start_line, body in _function_bodies(code, r"mouseDrag"):
            if method_re.search(body) and "releasePointerForFileDrag" not in body:
                hits.append(
                    f"{path}:{start_line}: mouseDrag starts an external file drag without releasePointerForFileDrag"
                )
    return hits


def mangled_fnv_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    hits: list[str] = []
    for path in _c_files(sorted(files), ("products/", "modules/")):
        if not (root / path).is_file():
            continue
        raw = read(root / path, errors="replace")
        if "1469598103934665603" not in raw:
            continue
        code = strip_c(raw)
        for line_no, line in enumerate(code.split("\n"), 1):
            if re.search(r"\b1469598103934665603(?![0-9])", line):
                hits.append(f"{path}:{line_no}: {line.strip()}")
    return hits


PLUGINVAL_STRICTNESS = "10"
_PLUGINVAL_LEVEL = re.compile(r"--strictness-level[ =]+(\S+)|\bSTRICTNESS_LEVEL\s*[:=]\s*(\S+)")
_PLUGINVAL_RUN = re.compile(r"pluginval.*--validate\b(?!-)", re.I)
_TRAILING_COMMENT = re.compile(r"(?:^|\s)#.*$")
_SHELL_SEPARATOR = re.compile(r"\s(?:&&|\|\||;|\|)\s")


def pluginval_strictness_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Commands in workflows and scripts that run pluginval below the studio's strictness, or at its default (5)."""
    hits: list[str] = []
    for path in sorted(files):
        if not path.endswith((".yml", ".yaml", ".sh", ".ps1")) or not (root / path).is_file():
            continue
        lines = read(root / path).splitlines()
        number = 0
        while number < len(lines):
            first, command = number + 1, lines[number]
            while command.rstrip().endswith(("\\", "`")) and number + 1 < len(lines):
                number += 1
                command = command.rstrip()[:-1] + " " + lines[number].strip()
            number += 1
            for part in _SHELL_SEPARATOR.split(_TRAILING_COMMENT.sub("", command)):
                levels = [a or b for a, b in _PLUGINVAL_LEVEL.findall(part)]
                if any(level.strip("'\"") != PLUGINVAL_STRICTNESS for level in levels) or (
                    _PLUGINVAL_RUN.search(part) and not levels
                ):
                    hits.append(f"{path}:{first}: {' '.join(command.split())}")
                    break
    return hits


_UNZIP_CALL = re.compile(r"(?<![\w.-])unzip\s")


def bare_unzip_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Lines in the scripts and workflows a runner executes that call unzip without asking whether it is there."""
    hits: list[str] = []
    for path in sorted(files):
        if (
            not (
                path.startswith((".github/workflows/", "cmake/", "factory/"))
                and path.endswith((".yml", ".yaml", ".sh"))
            )
            or not (root / path).is_file()
        ):
            continue
        for number, line in enumerate(read(root / path).splitlines(), 1):
            code = _TRAILING_COMMENT.sub("", line)
            if _UNZIP_CALL.search(code + " ") and "command -v unzip" not in code:
                hits.append(f"{path}:{number}: {line.strip()}")
    return hits


QUEUE_GUARD_WORKFLOW = ".github/workflows/native.yml"
QUEUE_GUARD_JOBS = ("plan", "ubuntu", "realtime", "windows-modules", "windows")
QUEUE_GUARD_REUSABLE = (
    ("macos", ".github/workflows/macos-product.yml", "plugin"),
    ("livecut", ".github/workflows/livecut.yml", "build"),
)


def _workflow_jobs(text: str) -> dict[str, str]:
    jobs = text.split("\njobs:\n", 1)[-1]
    return {block.split(":", 1)[0].strip(): block for block in re.split(r"(?m)^(?=  [A-Za-z][\w-]*:\n)", jobs)}


QUEUE_GUARD = ".github/actions/queue-guard"
QUEUE_GUARD_BATCHES = ("macos-plugin", "ubuntu-product", "realtime-product", "windows-product")


def _has_actions_write(workflow: str, job: str) -> bool:
    scope, indent = (job, "    ") if re.search(r"(?m)^    permissions:", job) else (workflow.split("\njobs:\n")[0], "")
    return re.search(rf"(?m)^{indent}permissions:\n(?:{indent}  .*\n)*?{indent}  actions: write$", scope) is not None


def _guard_steps(block: str, indent: str) -> list[str]:
    body = block.partition(f"\n{indent}steps:\n")[2]
    return [step.strip() for step in re.split(rf"(?m)^{indent}  - ", body)[1:]]


def queue_guard_gaps(root: Path = ROOT) -> list[str]:
    """Require the guard before runner setup and again before each product in a batch."""
    gaps: list[str] = []

    def uncommented(path: str) -> str:
        file = root / path
        if not file.is_file():
            gaps.append(f"{path}: restore the queue guard file")
            return ""
        return (
            "\n".join(
                line.rstrip() for line in read(file).splitlines() if line.strip() and not line.lstrip().startswith("#")
            )
            + "\n"
        )

    action = f"{QUEUE_GUARD}/action.yml"
    steps = _guard_steps(uncommented(action), "  ")
    required = (
        "if: github.event_name == 'merge_group'",
        "shell: bash",
        "working-directory: ${{ github.workspace }}",
        "env:\n        GH_TOKEN: ${{ github.token }}",
        "run: bash cmake/queue-guard.sh",
    )
    first = f"\n      {steps[0]}\n" if steps else ""
    gaps.extend(
        f"{action}: restore `{field}` in the first step" for field in required if f"\n      {field}\n" not in first
    )
    if "continue-on-error:" in first:
        gaps.append(f"{action}: let guard failures stop the build")
    guard = f"uses: ./{QUEUE_GUARD}"
    for batch in QUEUE_GUARD_BATCHES:
        path = f".github/actions/{batch}/action.yml"
        if _guard_steps(uncommented(path), "  ")[:1] != [guard]:
            gaps.append(f"{path}: run `{guard}` unconditionally as the first step")

    def check_job(path: str, workflow: str, job: str, block: str) -> None:
        steps = _guard_steps(block, "    ")
        if len(steps) < 2 or not steps[0].startswith("uses: actions/checkout@") or steps[1] != guard:
            gaps.append(f"{path}: job `{job}` must run `{guard}` unconditionally immediately after checkout")
        if not _has_actions_write(workflow, block):
            gaps.append(f"{path}: job `{job}` needs `actions: write` to cancel its own run")

    text = uncommented(QUEUE_GUARD_WORKFLOW)
    blocks = _workflow_jobs(text)
    for job in QUEUE_GUARD_JOBS:
        check_job(QUEUE_GUARD_WORKFLOW, text, job, blocks.get(job, ""))
    for caller, workflow, job in QUEUE_GUARD_REUSABLE:
        block = blocks.get(caller, "")
        if f"    uses: ./{workflow}" not in block.splitlines():
            gaps.append(f"{QUEUE_GUARD_WORKFLOW}: job `{caller}` must call ./{workflow}")
        if not _has_actions_write(text, block):
            gaps.append(f"{QUEUE_GUARD_WORKFLOW}: job `{caller}` must pass `actions: write` to {workflow}")
        called = uncommented(workflow)
        check_job(workflow, called, job, _workflow_jobs(called).get(job, ""))
    return gaps


TEST_DEPTH = "HBA_TEST_DEPTH"
TEST_DEPTH_LINE = "HBA_TEST_DEPTH: ${{ github.event_name == 'pull_request' && 'quick' || 'full' }}"
TEST_DEPTH_JOBS = (
    (".github/workflows/native.yml", "windows"),
    (".github/workflows/macos-product.yml", None),
    (".github/workflows/livecut.yml", None),
)


# A stride applied to a local partition restarts sampling at a different phase in every worker.
_LOCAL_SAMPLE = re.compile(
    r"\b\w*(?:[Ss]lices|[Bb]atches|[Ss]hards)\s*\*\s*"
    r"(?:static_cast<[^>]+>\s*\(\s*)?(?:\w+::)*sweepStep\s*\("
    r"|\bfor\s*\([^;{}]*=\s*begin\s*;[^;{}]*<\s*end\s*;[^;{}]*\bsweepStep\s*\("
)


def local_sweep_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    hits = []
    for path in _c_files(files, ("products/", "modules/")):
        if "/tests/" not in path or not (root / path).is_file():
            continue
        source = read(root / path, errors="replace")
        if "sweepStep" in source:
            code = strip_c(source)
            hits.extend(f"{path}:{code.count(chr(10), 0, m.start()) + 1}" for m in _LOCAL_SAMPLE.finditer(code))
    return hits


def sweep_depth_gaps(files: Iterable[str], root: Path = ROOT) -> list[str]:
    def code(text: str) -> str:
        return "\n".join(line for line in text.splitlines() if not line.lstrip().startswith("#"))

    gaps: list[str] = []
    agreed: dict[str, int] = {}
    for workflow, job in TEST_DEPTH_JOBS:
        if not (root / workflow).is_file():
            continue
        text = code(read(root / workflow))
        scope = _workflow_jobs(text).get(job, "") if job else text.split("\njobs:\n", 1)[0]
        agreed[workflow] = scope.count(TEST_DEPTH_LINE)
        if agreed[workflow] != 1:
            where = f"job `{job}`'s" if job else "the workflow's"
            gaps.append(f"{workflow}: {where} `env:` does not set `{TEST_DEPTH_LINE}`")
    for path in sorted(files):
        if path.startswith("products/") and path.endswith(("CMakeLists.txt", ".cmake", "Presets.json", ".cmake.in")):
            source = root / path
            if source.is_file() and TEST_DEPTH in code(read(source)):
                gaps.append(f"{path}: remove the product override of {TEST_DEPTH}, let CI select sweep depth")
            continue
        if not path.startswith((".github/", "cmake/")) or not (root / path).is_file():
            continue
        text = code(read(root / path, errors="replace"))
        if text.count(TEST_DEPTH) > agreed.get(path, 0):
            gaps.append(f"{path}: sets or reads {TEST_DEPTH} outside the agreed `env:` line")
    return gaps


# The workflows that run before a change merges. A cache saved from a pull request can be read only by that pull
# request, and one saved from a merge-queue branch by no later run at all, yet each counts towards the repository's
# 10 GB, past which GitHub evicts main's.
BEFORE_MERGE_WORKFLOWS = (
    ".github/workflows/native.yml",
    ".github/workflows/website.yml",
    ".github/workflows/factory.yml",
    ".github/workflows/macos-product.yml",
    ".github/workflows/livecut.yml",
)
_STEP_START = re.compile(r"^ +- ")
_LOCAL_ACTION = re.compile(r"^\s*(?:-\s+)?uses:\s*\./(\.github/actions/[^\s#'\"]+?)/?\s*(?:#.*)?$", re.M)


def local_actions(root: Path, workflows: Iterable[str]) -> list[str]:
    """The metadata files of the repository's own actions that `workflows` run."""
    found: set[str] = set()
    for path in workflows:
        for action in _LOCAL_ACTION.findall(read(root / path)):
            found.update(
                f"{action}/{name}" for name in ("action.yml", "action.yaml") if (root / action / name).is_file()
            )
    return sorted(found)


def cache_save_gaps(root: Path = ROOT, workflows: Iterable[str] = BEFORE_MERGE_WORKFLOWS) -> list[str]:
    """Steps of the workflows that run before merge, and of the local actions they run, that would save a cache from a
    branch other than main."""
    workflows = list(workflows)
    gaps: list[str] = []
    for path in [*workflows, *local_actions(root, workflows)]:
        lines = read(root / path).splitlines()
        for at, line in enumerate(lines):
            if "uses: actions/cache@" in line:
                gaps.append(f"{path}:{at + 1}: `actions/cache` saves from every branch")
            elif "uses: actions/cache/save@" in line:
                first = next(i for i in range(at, -1, -1) if _STEP_START.match(lines[i]))
                last = next((i for i in range(at + 1, len(lines)) if _STEP_START.match(lines[i])), len(lines))
                if not any(re.search(r"\bif: .*github\.ref == 'refs/heads/main'", step) for step in lines[first:last]):
                    gaps.append(f"{path}:{at + 1}: this save is not limited to main")
    return gaps


_CCACHE_PATH = re.compile(r"^\s*path: \.ccache\s*$")
_CCACHE_REPORT = re.compile(r"ci_summary\.py\"? ccache\b")


def ccache_trim_gaps(root: Path = ROOT, workflows: Iterable[str] = BEFORE_MERGE_WORKFLOWS) -> list[str]:
    """Saves of a `.ccache` directory, in the workflows that run before merge and the local actions they run, that
    would keep entries the build did not use: each job (or action) must write HBA_CCACHE_SINCE before restoring the
    cache and run `ci_summary.py ccache`, which evicts the rest, between the restore and the save."""
    workflows = list(workflows)
    gaps: list[str] = []
    for path in [*workflows, *local_actions(root, workflows)]:
        text = read(root / path)
        blocks = _workflow_jobs(text) if path in workflows else {"": text}
        for job, block in blocks.items():
            lines = block.splitlines()
            starts = [i for i, line in enumerate(lines) if _STEP_START.match(line)] + [len(lines)]
            steps = [lines[a:b] for a, b in zip(starts, starts[1:])]
            restore = save = None
            for index, step in enumerate(steps):
                if any(_CCACHE_PATH.match(line) for line in step):
                    if any("uses: actions/cache/restore@" in line for line in step) and restore is None:
                        restore = index
                    elif any("uses: actions/cache/save@" in line for line in step):
                        save = index
            if save is None:
                continue
            where = f"{path}" + (f" job `{job}`" if job else "")
            if restore is None or not any("HBA_CCACHE_SINCE=" in line for step in steps[:restore] for line in step):
                gaps.append(f"{where}: HBA_CCACHE_SINCE is not written to $GITHUB_ENV before the ccache is restored")
            if restore is None or not any(_CCACHE_REPORT.search(line) for step in steps[restore:save] for line in step):
                gaps.append(f"{where}: no `ci_summary.py ccache` step between the ccache's restore and its save")
    return gaps


_PRECOMPILED_HEADERS = re.compile(r"\btarget_precompile_headers\s*\(")


def precompiled_header_gaps(root: Path = ROOT) -> list[str]:
    """Studio CMake that makes a precompiled header, which ccache cannot cache, or a ccache setup that lets a
    dependency make one."""
    gaps: list[str] = []
    helpers = read(root / "cmake/StudioHelpers.cmake")
    setup = re.search(r"(?ms)^macro\(hba_enable_ccache\)\n(.*?)^endmacro\(\)", helpers)
    if not setup or not re.search(r"(?m)^\s*set\(CMAKE_DISABLE_PRECOMPILE_HEADERS ON\)", setup.group(1)):
        gaps.append("cmake/StudioHelpers.cmake: hba_enable_ccache does not set(CMAKE_DISABLE_PRECOMPILE_HEADERS ON)")
    for top in ("cmake", "modules", "products", "research", "factory/showcase"):
        for parent, dirs, files in os.walk(root / top):
            dirs[:] = sorted(d for d in dirs if d not in {"third_party", "libs", "build", "_deps", ".cpm-cache"})
            for name in sorted(files):
                if name == "CMakeLists.txt" or name.endswith(".cmake"):
                    file = Path(parent) / name
                    for number, line in enumerate(read(file, errors="replace").splitlines(), 1):
                        if _PRECOMPILED_HEADERS.search(line) and not line.lstrip().startswith("#"):
                            gaps.append(f"{file.relative_to(root).as_posix()}:{number}: {line.strip()}")
    return gaps


# The workflow that may still set CTEST_PARALLEL_LEVEL: select-source.sh refuses a release pinned to a commit whose
# release.yml differs, so its own line goes when the file next changes.
CTEST_PARALLEL_ALLOWED = {".github/workflows/release.yml"}
_CTEST_PARALLEL = re.compile(r"\bCTEST_PARALLEL_LEVEL\b")


def ctest_parallel_hits(
    files: Iterable[str], root: Path = ROOT, allowed: Collection[str] = CTEST_PARALLEL_ALLOWED
) -> list[str]:
    """Workflow lines that set how many tests CTest runs at once, which each product's test presets own."""
    hits: list[str] = []
    for path in sorted(files):
        if not path.startswith(".github/") or not path.endswith((".yml", ".yaml")) or path in allowed:
            continue
        if not (root / path).is_file():
            continue
        for number, line in enumerate(read(root / path).splitlines(), 1):
            if _CTEST_PARALLEL.search(line) and not line.lstrip().startswith("#"):
                hits.append(f"{path}:{number}: {line.strip()}")
    return hits


_LOOP_FROM_PROCESS = re.compile(r"\bdone\b[^#]*<\s*<\(")


def hidden_list_failure_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Shell loops fed by `< <(command)`, whose failure neither `set -e` nor `pipefail` sees."""
    hits: list[str] = []
    for path in sorted(files):
        if not path.startswith((".github/", "factory/", "cmake/")) or not path.endswith((".yml", ".yaml", ".sh")):
            continue
        if not (root / path).is_file():
            continue
        for number, line in enumerate(read(root / path).splitlines(), 1):
            if _LOOP_FROM_PROCESS.search(line) and not line.lstrip().startswith("#"):
                hits.append(f"{path}:{number}: {line.strip()}")
    return hits


# release.yml is edited by the owner only, and test_bundle.py holds bundle.yml's build steps to it.
_WORKFLOW_STEP = re.compile(r"^(\s*)- ")
_APT_INSTALL = re.compile(r"\bapt-get\b|\bapt-install\.sh\b|\bplaywright-deps\.sh\b|\.github/actions/apt-packages\b")
_APT_GET = re.compile(r"\bapt-get\b")
_STEP_TIMEOUT = re.compile(r"^\s*(?:- )?timeout-minutes:\s*\d")
_PLAYWRIGHT_APT = re.compile(r"\bplaywright\s+(?:install-deps\b|install\b[^;&|]*?\s--with-deps\b)")


def _workflow_steps(files: Iterable[str], root: Path) -> Iterator[tuple[str, int, list[str]]]:
    """Each step of each workflow: its path, its first line's number, and its lines that are not comments."""
    for path in sorted(files):
        if not path.startswith(".github/workflows/") or not path.endswith((".yml", ".yaml")):
            continue
        if not (root / path).is_file():
            continue
        steps: list[tuple[int, int, list[str]]] = []
        open_step = False
        for number, line in enumerate(read(root / path).splitlines(), 1):
            indent = len(line) - len(line.lstrip())
            start = _WORKFLOW_STEP.match(line)
            if start and not (open_step and indent > steps[-1][1]):
                steps.append((number, indent, [line]))
                open_step = True
            elif open_step and (not line.strip() or indent > steps[-1][1]):
                steps[-1][2].append(line)
            else:
                open_step = False
        for number, _, lines in steps:
            yield path, number, [line for line in lines if not line.lstrip().startswith("#")]


def apt_step_timeout_gaps(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Workflow steps that install with apt and set no `timeout-minutes` of their own, or call apt-get themselves."""
    gaps: list[str] = []
    for path, number, body in _workflow_steps(files, root):
        if any(_APT_INSTALL.search(line) for line in body) and not any(_STEP_TIMEOUT.match(line) for line in body):
            gaps.append(f"{path}:{number}: {body[0].strip()}")
        if any(_APT_GET.search(line) for line in body):
            gaps.append(f"{path}:{number}: {body[0].strip()} calls apt-get itself")
    return gaps


def job_timeout_gaps(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Workflow jobs with steps and no `timeout-minutes` of their own."""
    gaps: list[str] = []
    for path in sorted(files):
        if not path.startswith(".github/workflows/") or not path.endswith((".yml", ".yaml")):
            continue
        if not (root / path).is_file():
            continue
        for job, block in _workflow_jobs(read(root / path)).items():
            if re.search(r"(?m)^    steps:", block) and not re.search(r"(?m)^    timeout-minutes:\s*\d", block):
                gaps.append(f"{path}: {job}")
    return gaps


def unchecked_clone_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Workflow steps that clone a repository and never read which commit they got."""
    return [
        f"{path}:{number}: {body[0].strip()}"
        for path, number, body in _workflow_steps(files, root)
        if any("git clone " in line for line in body) and not any("rev-parse HEAD" in line for line in body)
    ]


def playwright_apt_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Workflow steps that have Playwright install its browsers' Ubuntu packages itself."""
    hits: list[str] = []
    for path, number, body in _workflow_steps(files, root):
        command = " ".join(line.strip().removesuffix("\\") for line in body)
        if _PLAYWRIGHT_APT.search(command):
            hits.append(f"{path}:{number}: {body[0].strip()}")
    return hits


SHARED_TEST_PRESETS = "cmake/native-test-presets.json"


def _test_and_workflow_presets(path: Path) -> tuple[dict[str, dict], set[str]]:
    """Every test preset by name, and every workflow preset's name, in a presets file and the files it includes."""
    tests: dict[str, dict] = {}
    workflows: set[str] = set()
    pending, seen = [path.resolve()], set()
    while pending:
        current = pending.pop()
        if current in seen or not current.is_file():
            continue
        seen.add(current)
        data = json.loads(read(current))
        tests.update({preset["name"]: preset for preset in data.get("testPresets", [])})
        workflows.update(preset["name"] for preset in data.get("workflowPresets", []))
        pending += [(current.parent / include).resolve() for include in data.get("include", [])]
    return tests, workflows


def _preset_field(tests: dict[str, dict], name: str, *keys: str) -> object:
    """A test preset's field, or the first value its parents give it, in CMake's order."""
    value = tests.get(name, {})
    for key in keys:
        value = value.get(key) if isinstance(value, dict) else None
    if value is not None:
        return value
    parents = tests.get(name, {}).get("inherits", [])
    for parent in [parents] if isinstance(parents, str) else parents:
        value = _preset_field(tests, parent, *keys)
        if value is not None:
            return value
    return None


def product_test_preset_gaps(slugs: Iterable[str], root: Path = ROOT) -> list[str]:
    """Products missing a test or workflow preset that the shared file offers, or with a test preset that leaves how
    many tests run at once to the environment."""
    shared_tests, shared_workflows = _test_and_workflow_presets(root / SHARED_TEST_PRESETS)
    shared = {name for name, preset in shared_tests.items() if not preset.get("hidden")}
    gaps: list[str] = []
    for slug in slugs:
        path = f"products/{slug}/CMakePresets.json"
        tests, workflows = _test_and_workflow_presets(root / path)
        visible = sorted(name for name, preset in tests.items() if not preset.get("hidden"))
        gaps += [f"{path}: no `{name}` test preset" for name in sorted(shared - set(visible))]
        gaps += [f"{path}: no `{name}` workflow preset" for name in sorted(shared_workflows - workflows)]
        gaps += [
            f"{path}: test preset `{name}` does not set execution.jobs"
            for name in visible
            if _preset_field(tests, name, "execution", "jobs") is None
        ]
    return gaps


_CLOCK_READ = re.compile(r"\b(?:steady_clock|high_resolution_clock)\s*::\s*now\b")
_ELAPSED = re.compile(r"\bduration\s*<\s*double\b")
_CATCH_STRINGS = r'((?:"(?:[^"\\]|\\.)*"\s*)+)'
_TEST_CASE = re.compile(r"\bTEST_CASE\s*\(\s*" + _CATCH_STRINGS + r"(?:,\s*" + _CATCH_STRINGS + r")?\)")
_DISCOVERY = re.compile(r"\bcatch_discover_tests\s*\(\s*(\S+)([^)]*)\)")
_SERIAL = re.compile(r"\bRUN_SERIAL\s+(?:TRUE|ON|1)\b")


def _spec_tags(arguments: str) -> tuple[set[str], set[str]]:
    """The tags a catch_discover_tests call's TEST_SPEC asks for, and those it leaves out."""
    spec = re.search(r'\bTEST_SPEC\s+"([^"]*)"', arguments)
    text = spec.group(1) if spec else ""
    return set(re.findall(r"(?<!~)\[([^\]]+)\]", text)), set(re.findall(r"~\[([^\]]+)\]", text))


def clock_test_gaps(slugs: Iterable[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    """Product tests that hold the engine to a wall-clock budget while other tests share the machine: a TEST_CASE that
    measures elapsed time and carries no tag its product discovers RUN_SERIAL, and a serial tag that the same
    target's other discovery, or its RealtimeSanitizer suite, does not leave out."""
    gaps: list[str] = []
    for slug in slugs:
        prefix = f"products/{slug}/tests/"
        serial: set[str] = set()
        for path in sorted(files):
            if not path.startswith(prefix) or Path(path).name != "CMakeLists.txt" or not (root / path).is_file():
                continue
            text = _strip_cmake_comments(read(root / path, errors="replace"))
            calls = [(match.group(1), match.group(2)) for match in _DISCOVERY.finditer(text)]
            suites = {match.group(1): match.group(2) for match in _REALTIME_SUITE.finditer(text)}
            for target, arguments in calls:
                if not _SERIAL.search(arguments):
                    continue
                wanted, _ = _spec_tags(arguments)
                serial |= wanted
                gaps += [
                    f"{path}: `{target}` runs [{tag}] alone and also with the rest: its other "
                    f'catch_discover_tests needs TEST_SPEC "~[{tag}]"'
                    for other, others in calls
                    if other == target and not _SERIAL.search(others)
                    for tag in sorted(wanted - _spec_tags(others)[1])
                ]
                if target in suites:
                    gaps += [
                        f"{path}: `{target}` runs [{tag}] alone and also under RealtimeSanitizer: its "
                        f'hba_realtime_suite needs "~[{tag}]"'
                        for tag in sorted(wanted - set(re.findall(r"~\[([^\]]+)\]", suites[target])))
                    ]
        for path in sorted(files):
            if not path.startswith(prefix) or Path(path).suffix != ".cpp" or not (root / path).is_file():
                continue
            text = read(root / path, errors="replace")
            if not _CLOCK_READ.search(text):
                continue
            code = strip_c(text, keep_strings=True)
            cases = list(_TEST_CASE.finditer(code))
            for case, following in zip(cases, [*cases[1:], None]):
                body = code[case.end() : following.start() if following else len(code)]
                if not (_CLOCK_READ.search(body) and _ELAPSED.search(body)):
                    continue
                if not serial & set(re.findall(r"\[([^\]]+)\]", case.group(2) or "")):
                    name = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', case.group(1)))
                    gaps.append(
                        f"{path}:{code.count(chr(10), 0, case.start()) + 1}: `{name}` measures elapsed time "
                        "and no RUN_SERIAL discovery takes it"
                    )
    return gaps


TEST_BUDGET_PRESETS = "cmake/native-presets.json"
TEST_ALLOWANCE = "cmake/test-budget/allowance.json"
MAX_TEST_SECONDS = 600
_ADD_TEST = re.compile(r"\badd_test\s*\(\s*NAME\s+(?:\"([^\"$]+)\"|([^\s\")$]+))")


def _test_names(slug: str, files: Collection[str], root: Path) -> set[str]:
    """The names a product's tests are known by that its sources spell out: each TEST_CASE's, and each add_test's."""
    names: set[str] = set()
    for path in sorted(files):
        if not path.startswith(f"products/{slug}/") or not (root / path).is_file():
            continue
        if Path(path).suffix in {".cpp", ".mm"}:
            code = strip_c(read(root / path, errors="replace"), keep_strings=True)
            names |= {"".join(re.findall(r'"((?:[^"\\]|\\.)*)"', case.group(1))) for case in _TEST_CASE.finditer(code)}
        elif Path(path).name == "CMakeLists.txt":
            code = _strip_cmake_comments(read(root / path, errors="replace"))
            names |= {quoted or bare for quoted, bare in _ADD_TEST.findall(code)}
    return names


def test_budget_gaps(slugs: Collection[str], files: Collection[str], root: Path = ROOT) -> list[str]:
    """The test budget as one number and its allowance as tests that still exist: the shared `tests` preset's
    execution.timeout, which no other preset sets, and each allowance naming a product, a test that product's sources
    still spell out, the seconds it may run (over the budget, at most MAX_TEST_SECONDS) and the reason."""
    tests, _ = _test_and_workflow_presets(root / TEST_BUDGET_PRESETS)
    budget = _preset_field(tests, "tests", "execution", "timeout")
    gaps: list[str] = []
    if not isinstance(budget, int) or budget <= 0:
        gaps.append(f"{TEST_BUDGET_PRESETS}: the `tests` preset sets no execution.timeout in whole seconds")
        budget = 0
    for path in sorted(
        f
        for f in files
        if (f.startswith(("cmake/", "products/")) and f.endswith("Presets.json"))
        or f in (TEST_BUDGET_PRESETS, SHARED_TEST_PRESETS)
    ):
        if not (root / path).is_file():
            continue
        gaps.extend(
            f"{path}: test preset `{preset['name']}` sets its own execution.timeout"
            for preset in json.loads(read(root / path)).get("testPresets", [])
            if "timeout" in preset.get("execution", {}) and (path, preset["name"]) != (TEST_BUDGET_PRESETS, "tests")
        )
    try:
        allowance = json.loads(read(root / TEST_ALLOWANCE))["allowance"]
    except (OSError, ValueError, KeyError) as error:
        return [*gaps, f"{TEST_ALLOWANCE}: unreadable ({error})"]
    names: dict[str, set[str]] = {}
    seen: set[tuple[str, str]] = set()
    for number, entry in enumerate(allowance, 1):
        where = f"{TEST_ALLOWANCE} entry {number}"
        if not isinstance(entry, dict) or set(entry) != {"product", "test", "seconds", "reason"}:
            gaps.append(f"{where}: needs exactly product, test, seconds and reason")
            continue
        product, test, seconds = entry["product"], entry["test"], entry["seconds"]
        if (product, test) in seen:
            gaps.append(f"{where}: `{test}` is listed twice")
        seen.add((product, test))
        if product not in slugs:
            gaps.append(f"{where}: `{product}` is not a product")
            continue
        if test not in names.setdefault(product, _test_names(product, files, root)):
            gaps.append(f"{where}: {product} has no test named `{test}`")
        if not isinstance(seconds, int) or not budget < seconds <= MAX_TEST_SECONDS:
            gaps.append(
                f"{where}: `{test}` is allowed {seconds} s, not over the {budget} s budget and at most "
                f"{MAX_TEST_SECONDS} s"
            )
        if not str(entry["reason"]).strip():
            gaps.append(f"{where}: `{test}` gives no reason")
    return gaps


_TEST_SOURCE = re.compile(r"^(?:products|modules)/.+/(?:tests|testing)/.+\.(?:cpp|h|mm)$")
_FREE_NAME = re.compile(r"\bgetNonexistent(?:ChildFile|Sibling)\b")


def shared_scratch_names(files: Collection[str], root: Path = ROOT) -> list[str]:
    """Test sources that name a scratch file by asking which name is free: two tests started together are both told
    the same one."""
    gaps: list[str] = []
    for path in sorted(files):
        if not _TEST_SOURCE.match(path) or not (root / path).is_file():
            continue
        code = strip_c(read(root / path, errors="replace"))
        gaps += [
            f"{path}:{code.count(chr(10), 0, match.start()) + 1}: {match.group(0)}"
            for match in _FREE_NAME.finditer(code)
        ]
    return gaps


_WORKFLOWS = ".github/workflows/"
_RELEASE_ENVIRONMENT = re.compile(
    r"^\s+environment:\s*['\"]?release['\"]?\s*$"
    r"|^\s+environment:\s*\n\s+name:\s*['\"]?release['\"]?\s*$",
    re.M,
)
_CALLED_WORKFLOW = re.compile(r"^\s*(?:-\s+)?uses:\s*\./(\.github/workflows/[^\s#@'\"]+)", re.M)
_USES = re.compile(r"^\s*(?:-\s+)?uses:\s*['\"]?(?P<action>[^\s'\"#]+)['\"]?(?P<comment>.*)$")
_PINNED_ACTION = re.compile(r"^[\w.-]+/[\w./-]+@[0-9a-f]{40}$")
_VERSION_COMMENT = re.compile(r"^\s+#\s*v\d+(?:\.\d+)*\s*$")


def _workflow_files(files: Iterable[str], root: Path) -> list[str]:
    return sorted(
        path
        for path in files
        if path.startswith(_WORKFLOWS) and path.endswith((".yml", ".yaml")) and (root / path).is_file()
    )


def release_workflows(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Workflows with a job in the `release` environment, which holds the signing, store and archive secrets, and
    every workflow they call."""
    texts = {path: read(root / path) for path in _workflow_files(files, root)}
    pending = [path for path, text in texts.items() if _RELEASE_ENVIRONMENT.search(text)]
    found: set[str] = set()
    while pending:
        path = pending.pop()
        if path in found or path not in texts:
            continue
        found.add(path)
        pending += _CALLED_WORKFLOW.findall(texts[path])
    return sorted(found)


def _action_files(files: Iterable[str], root: Path) -> list[str]:
    return sorted(
        path
        for path in files
        if (
            (path.startswith(_WORKFLOWS) and path.endswith((".yml", ".yaml")))
            or (path.startswith(".github/actions/") and path.endswith(("/action.yml", "/action.yaml")))
        )
        and (root / path).is_file()
    )


def _unpinned_actions_in(paths: Iterable[str], root: Path) -> list[str]:
    hits: list[str] = []
    for path in paths:
        for number, line in enumerate(read(root / path).splitlines(), 1):
            use = _USES.match(line)
            if not use or use.group("action").startswith(("./", "docker://")):
                continue
            if not (_PINNED_ACTION.match(use.group("action")) and _VERSION_COMMENT.match(use.group("comment"))):
                hits.append(f"{path}:{number}: {line.strip()}")
    return hits


def unpinned_release_actions(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Actions a release workflow takes by a tag or branch, which can be moved, instead of by a commit SHA with its
    version beside it."""
    return _unpinned_actions_in(release_workflows(files, root), root)


def unpinned_workflow_actions(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Actions any workflow or composite action takes by a tag or branch instead of by a commit SHA with its version."""
    return _unpinned_actions_in(_action_files(files, root), root)


WINDOWS_PINS = "cmake/windows-release.ps1"
_WINDOWS_PIN = re.compile(r"^\$(llvm|ccache)Version\s*=\s*'([^']+)'", re.M)
_SPELLED_TOOLCHAIN = re.compile(
    r"\b(?:llvm|ccache)-win64-\d|\bLLVM-\d+\.\d+\.\d+-win64|\bllvmorg-\d"
    r"|\bccache-\d+\.\d+(?:\.\d+)?-windows",
    re.I,
)


def windows_pin_hits(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Workflow lines that spell a version of the Windows LLVM or ccache, which cmake/windows-release.ps1 pins."""
    pins = dict(_WINDOWS_PIN.findall(read(root / WINDOWS_PINS)))
    if set(pins) != {"llvm", "ccache"}:
        return [f"{WINDOWS_PINS}: no $llvmVersion = '<version>' or $ccacheVersion = '<version>' line"]
    pinned = re.compile("|".join(rf"(?<![\w.]){re.escape(version)}(?![\w.])" for version in pins.values()))
    hits: list[str] = []
    for path in _workflow_files(files, root):
        for number, line in enumerate(read(root / path).splitlines(), 1):
            if pinned.search(line) or _SPELLED_TOOLCHAIN.search(line):
                hits.append(f"{path}:{number}: {line.strip()}")
    return hits


PYTHON_PINS = ".github/workflows/native.yml"
_PYTHON_TOOL = re.compile(r"\b(ruff|ty)(?:==|@)(\d+(?:\.\d+)+)")


def python_tool_pins(root: Path = ROOT) -> dict[str, str]:
    """The Ruff and ty versions CI's Python job runs."""
    return dict(re.findall(r"\buvx (ruff|ty)==(\d+(?:\.\d+)+)", read(root / PYTHON_PINS)))


def python_tool_drift(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Lines outside docs/ that name another version of Ruff or ty than CI's Python job runs."""
    pins = python_tool_pins(root)
    if set(pins) != {"ruff", "ty"}:
        return [f"{PYTHON_PINS}: no `uvx ruff==<version>` or `uvx ty==<version>` line"]
    drift: list[str] = []
    for path in files:
        if path.startswith("docs/") or not path.endswith((".md", ".py", ".sh", ".toml", ".yaml", ".yml")):
            continue
        for number, line in enumerate((tracked_text(path, root) or "").splitlines(), 1):
            if any(pins[tool] != version for tool, version in _PYTHON_TOOL.findall(line)):
                drift.append(f"{path}:{number}: {line.strip()}")
    return drift


# The release and the bundle each build one product's universal binary, and name it their own way.
CACHE_KEYS_THAT_DIFFER = ("ccache-universal-release-v1",)
_CACHE_KEY = re.compile(r"^\s*key:\s*(\S.*?)\s*$")


def cache_key_drift(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Places where a workflow spells a cache's key differently from the other workflows that name that cache."""
    spellings: dict[str, dict[str, list[str]]] = {}
    for path in _workflow_files(files, root):
        for number, line in enumerate(read(root / path).splitlines(), 1):
            match = _CACHE_KEY.match(line)
            if not match:
                continue
            key_text = match.group(1)
            name = key_text.split("${{", 1)[0].rstrip("-")
            if name and name not in CACHE_KEYS_THAT_DIFFER:
                spellings.setdefault(name, {}).setdefault(key_text, []).append(f"{path}:{number}")
    hits: list[str] = []
    for name, places in sorted(spellings.items()):
        if len(places) > 1:
            usual = max(places.values(), key=len)
            hits += [
                f"{place}: `{name}` is not spelled as at {usual[0]}"
                for spelled in places.values()
                if spelled is not usual
                for place in spelled
            ]
    return hits


def module_spdx_gaps(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Shared C/C++/ObjC sources under modules/ (excluding third_party/) whose first line is not GPL-3.0-or-later."""
    gaps: list[str] = []
    for path in _c_files(sorted(files), ("modules/",)):
        if "third_party" in Path(path).parts or not (root / path).is_file():
            continue
        first = read(root / path, errors="replace").splitlines()[:1]
        header = first[0] if first else ""
        if "SPDX-License-Identifier: GPL-3.0-or-later" not in header:
            gaps.append(f"{path}: first line is {header!r}, expected `// SPDX-License-Identifier: GPL-3.0-or-later`")
    return gaps


_SPDX_LINE = re.compile(r"SPDX-License-Identifier:\s*(\S+)")


_LICENCE_TEXTS = {
    "LICENSE": "# PolyForm Noncommercial License 1.0.0",
    "modules/LICENSE": "GNU GENERAL PUBLIC LICENSE",
}
_COPYRIGHT_LINES = {
    "README.md": re.compile(r"Copyright © (\d{4} [^,\n]+),"),
    "THIRD-PARTY-NOTICES.txt": re.compile(r"(?m)^Copyright \(C\) (\d{4} .+)\.$"),
    "web/lib/legal.ts": re.compile(r'COPYRIGHT = "© (\d{4} [^"]+)"'),
}


def licence_map_gaps(root: Path = ROOT) -> list[str]:
    """What the repository's licence map has lost: the two licence texts at its root and in modules/, the README
    section that says which path is under which, or one copyright holder named the same wherever one is named."""
    gaps: list[str] = []
    for path, title in _LICENCE_TEXTS.items():
        if (tracked_text(path, root) or "").strip().splitlines()[:1] != [title]:
            gaps.append(f"{path}: must be the licence's own text, which begins {title}")
    readme = tracked_text("README.md", root) or ""
    gaps.extend(
        f"README.md: its Copyright and licenses section no longer links {needed[2:-1]}"
        for needed in ("](LICENSE)", "](modules/LICENSE)", "](TRADEMARKS.md)", "](THIRD-PARTY-NOTICES.txt)")
        if needed not in readme
    )
    holders = {}
    for path, pattern in _COPYRIGHT_LINES.items():
        found = pattern.search(tracked_text(path, root) or "")
        if found is None:
            gaps.append(f"{path}: has no copyright line naming the holder")
        else:
            holders[path] = found[1]
    if len(set(holders.values())) > 1:
        named = ", ".join(f"{path} says {name}" for path, name in holders.items())
        gaps.append(f"the copyright holder differs: {named}")
    return gaps


def product_spdx_gaps(files: Iterable[str], root: Path = ROOT) -> list[str]:
    """Product sources whose SPDX line names another licence than the product's `license` in studio.json."""
    licences = {slug: item["license"] for slug, item in catalog.products(root).items()}
    gaps: list[str] = []
    for path in sorted(files):
        parts = Path(path).parts
        if (
            len(parts) < 3
            or parts[0] != "products"
            or parts[1] not in licences
            or Path(path).suffix not in _C_SUFFIXES | {".py"}
            or not (root / path).is_file()
        ):
            continue
        stated = _SPDX_LINE.search("\n".join(read(root / path, errors="replace").splitlines()[:5]))
        if stated and stated[1] != licences[parts[1]]:
            gaps.append(f"{path}: says {stated[1]}, studio.json says {licences[parts[1]]}")
    return gaps
