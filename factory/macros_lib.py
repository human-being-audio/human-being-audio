"""What every product's tools/assign_macros.py shares: its command line, reading and writing the factory presets
byte for byte as the product keeps them, the rules every preset's macros meet, and the builders of their routes.

A product's script keeps only its own: the macros it designs for each preset (a table, or code that reads the
preset), the destinations a route may name, how many matrix slots it has, and any rule only that product needs.
"""

from __future__ import annotations

import argparse
import ast
import copy
import json
import math
import re
import sys
from collections.abc import Callable, Collection, Container, Iterable, Mapping, Sequence
from pathlib import Path
from typing import Literal, Optional, TypedDict

MACROS = 8
SOURCES = tuple(f"Macro {k}" for k in range(1, MACROS + 1))
# One title-case word of at most nine letters, what the macro bar shows in full.
NAME = re.compile(r"[A-Z][a-z]{0,8}$")
# The word factory/quality/repo_rules.py accepts, for the banks that name a macro SubLock or SubOct.
WORD = re.compile(r"[A-Z][A-Za-z0-9]{0,8}$")
# A macro is heard across its whole travel only if some route still moves when it is nearly all the way up.
PINNED = 0.98

MapPoint = Sequence[object]
MapCurve = Sequence[MapPoint]
DestSpec = tuple[float, float, float, str, float]
Parsed = tuple[str, float, Optional[str]]


class _RouteOptional(TypedDict, total=False):
    map: MapCurve
    via: str


class Route(_RouteOptional):
    source: str
    dest: str
    amount: float


def route(source: str, dest: str, amount: float, curve: MapCurve | None = None, via: str | None = None) -> Route:
    """One matrix route, its keys in the order the products write them."""
    out: Route = {"source": source, "dest": dest, "amount": amount}
    if curve is not None:
        out["map"] = curve
    if via is not None:
        out["via"] = via
    return out


def rounded_route(source: str, dest: str, amount: float, curve: MapCurve | None = None) -> Route:
    """A route whose amount is computed, kept to the three places the presets hold."""
    return route(source, dest, round(float(amount), 3), curve)


def own_routes(preset: dict) -> list[Route]:
    """The routes a preset carries for itself: every one whose source is not a macro."""
    return [r for r in preset.get("modMatrix", []) if r.get("source") not in SOURCES]


def values_of(preset: dict) -> dict:
    """Where a preset keeps its parameter values: nested in "params", or at its top level."""
    return preset["params"] if isinstance(preset.get("params"), dict) else preset


def rest(values: dict, zero: float = 0.0) -> None:
    for k in range(1, MACROS + 1):
        values[f"macro{k}"] = zero


def set_macros(preset: dict, names: list[str], matrix: list[Route]) -> dict:
    """Writes the names and the matrix where the preset already holds them, so a rewrite moves no key; a preset
    without names gets both at its end, the names first."""
    if "macroNames" not in preset:
        preset.pop("modMatrix", None)
    preset["macroNames"] = names
    preset["modMatrix"] = matrix
    return preset


def keep_drawn(routes: Iterable[Route], preset: dict) -> list[Route]:
    """`routes` with the response map and via the preset already has on the same source and destination where the
    design gives none, so a curve drawn by hand on a macro's route survives a rewrite."""
    matrix = preset.get("modMatrix", [])
    drawn = {key: {(e.get("source"), e.get("dest")): e[key] for e in matrix if key in e} for key in ("map", "via")}
    out = []
    for r in routes:
        at = (r["source"], r["dest"])
        out.append(
            route(
                r["source"],
                r["dest"],
                r["amount"],
                r.get("map", drawn["map"].get(at)),
                r.get("via", drawn["via"].get(at)),
            )
        )
    return out


def pick(name: str, used: set, alts: Sequence[str] = ()) -> str:
    """The first of `name` and `alts` that no other macro of the preset has taken and that fits nine letters."""
    for candidate in (name, *alts):
        if candidate not in used and len(candidate) <= 9:
            used.add(candidate)
            return candidate
    raise ValueError(f"every name for {name} is taken or too long: {[name, *alts]}")


def non_clamping_dir(value: float, lo: float, hi: float, reach: float, cap: float) -> float:
    """An amount toward the end of the range with more room, at most `cap` of it: a route that pins at an end in the
    first half of its travel does nothing in the second."""
    up = (hi - value) / reach
    down = (value - lo) / reach
    return min(cap, up) if up >= down else -min(cap, down)


def macro(
    name: str, **moves: float | tuple[float, MapCurve | None]
) -> tuple[str, dict[str, float | tuple[float, MapCurve | None]]]:
    return name, moves


def move_routes(macros: Sequence[tuple[str, Mapping[str, float | tuple[float, MapCurve | None]]]]) -> list[Route]:
    """The routes of macros written as (name, {destination: amount or (amount, response map)}), Macro 1's first."""
    out = []
    for k, (_, moves) in enumerate(macros, 1):
        for dest, value in moves.items():
            amount, curve = value if isinstance(value, tuple) else (value, None)
            out.append(route(f"Macro {k}", dest, amount, curve))
    return out


def _is_number(word: str) -> bool:
    try:
        float(word)
    except ValueError:
        return False
    return True


def parse_routes(text: str) -> list[Parsed]:
    """'destination amount [response], ...' -> [(destination, amount, response or None), ...]. A destination may
    hold spaces ("Cutoff 1 0.59"): the amount is the last number."""
    out = []
    for part in filter(None, (p.strip() for p in text.split(","))):
        words = part.split()
        response = None if _is_number(words[-1]) else words.pop()
        out.append((" ".join(words[:-1]), float(words[-1]), response))
    return out


def parse(line: str) -> tuple[str, list[Parsed]]:
    """'Name: destination amount [response], ...' -> (name, routes)."""
    name, _, text = line.partition(":")
    return name.strip(), parse_routes(text)


def names_of(lines: Iterable[str]) -> list[str]:
    return [parse(line)[0] for line in lines]


def curve(response: str | None, responses: Mapping[str, MapCurve] | None) -> MapCurve | None:
    """The map a route reads its source through, from the product's named responses."""
    if response is None:
        return None
    if not responses or response not in responses:
        raise ValueError(f"no response {response!r}: the product names {sorted(responses or {})}")
    return responses[response]


def line_routes(lines: Iterable[str], responses: Mapping[str, MapCurve] | None = None) -> list[Route]:
    """The routes of macros written as 'Name: destination amount [response], ...' lines, Macro 1's first."""
    return [
        route(f"Macro {k}", dest, amount, curve(response, responses))
        for k, (_, routes) in enumerate(map(parse, lines), 1)
        for dest, amount, response in routes
    ]


def _opens(routes: Iterable[Parsed]) -> list[int]:
    return [int(dest[6]) for dest, _, _ in routes if dest.startswith("motion") and dest.endswith("Depth")]


def motion_matrix(
    macros: Sequence[tuple[str, Sequence[Parsed]]],
    motions: Mapping[int, Sequence[Parsed]],
    responses: Mapping[str, MapCurve] | None = None,
) -> list[Route]:
    """Each macro's routes in turn, a Motion modulator's own routes right after the first macro that opens its depth
    (motionNDepth), then those of a modulator no macro opens. `macros` are parsed lines, `motions` each modulator's
    parsed routes."""
    matrix: list[Route] = []
    placed: set[int] = set()
    for k, (_, routes) in enumerate(macros, 1):
        matrix += [route(f"Macro {k}", d, a, curve(r, responses)) for d, a, r in routes]
        for m in _opens(routes):
            if m in motions and m not in placed:
                placed.add(m)
                matrix += [route(f"Motion {m}", d, a, curve(r, responses)) for d, a, r in motions[m]]
    for m in sorted(set(motions) - placed):
        matrix += [route(f"Motion {m}", d, a, curve(r, responses)) for d, a, r in motions[m]]
    return matrix


def motion_problems(
    macros: Sequence[tuple[str, Sequence[Parsed]]],
    motions: Mapping[int, Sequence[Parsed]],
    responses: Mapping[str, MapCurve] | None = None,
) -> list[str]:
    """A Motion modulator a preset sets up rests at depth 0 until a macro opens it, so its own routes play nothing
    at rest only if each one's response sends 0 where a bipolar source at 0 sits: the middle of the map."""
    opened = {m for _, routes in macros for m in _opens(routes)}
    out = []
    for m, routes in motions.items():
        if m not in opened:
            out.append(f"Motion {m} is set up but no macro opens its depth")
        if not routes:
            out.append(f"Motion {m} moves nothing")
        for dest, amount, response in routes:
            if abs(amount) <= 1e-4:
                out.append(f"Motion {m}: amount {amount} for {dest}")
            if response:
                points = curve(response, responses)
                if points is not None and evaluate(points, 0.5) != 0:
                    out.append(f"Motion {m}: response {response!r} sends something at rest")
    return out


def _as_float(value: object) -> float:
    if isinstance(value, (int, float)) and not isinstance(value, bool):
        return float(value)
    raise TypeError(f"Expected a numeric curve coordinate, got {value!r}")


def evaluate(points: MapCurve, x: float) -> float:
    """A response's value at x, as hba::dsp::evaluateMap reads it, enough of it to check where it rests."""
    if x <= _as_float(points[0][0]):
        return _as_float(points[0][1])
    if x >= _as_float(points[-1][0]):
        return _as_float(points[-1][1])
    for a, b in zip(points, points[1:]):
        ax, ay = _as_float(a[0]), _as_float(a[1])
        bx, by = _as_float(b[0]), _as_float(b[1])
        if ax <= x < bx:
            return ay if a[3] == "hold" else ay + (by - ay) * (x - ax) / (bx - ax)
    return _as_float(points[-1][1])


def _eval_arithmetic(node: ast.AST, literal: str) -> float:
    if isinstance(node, ast.Expression):
        return _eval_arithmetic(node.body, literal)
    if isinstance(node, ast.Constant) and isinstance(node.value, (int, float)) and not isinstance(node.value, bool):
        return float(node.value)
    if isinstance(node, ast.UnaryOp):
        operand = _eval_arithmetic(node.operand, literal)
        if isinstance(node.op, ast.UAdd):
            return +operand
        if isinstance(node.op, ast.USub):
            return -operand
    if isinstance(node, ast.BinOp):
        left = _eval_arithmetic(node.left, literal)
        right = _eval_arithmetic(node.right, literal)
        if isinstance(node.op, ast.Add):
            return left + right
        if isinstance(node.op, ast.Sub):
            return left - right
        if isinstance(node.op, ast.Mult):
            return left * right
        if isinstance(node.op, ast.Div):
            if right == 0:
                raise ValueError(f"division by zero in number: {literal!r}")
            return left / right
    raise ValueError(f"not a number: {literal!r}")


def num(literal: str) -> float:
    """A C++ float literal, or simple arithmetic on them ("4.0f / 3.0f"), as a number."""
    text = re.sub(r"(?<=\d)f\b", "", literal)
    if not re.fullmatch(r"[-+*/0-9.() ]+", text):
        raise ValueError(f"not a number: {literal!r}")
    try:
        tree = ast.parse(text, mode="eval")
    except SyntaxError as error:
        raise ValueError(f"not a number: {literal!r}") from error
    return _eval_arithmetic(tree, literal)


def pinned_at(spec: DestSpec, base: float, amount: float, curve: MapCurve | None) -> float:
    """How far into the macro's travel a route drives its destination to the end of its range (1 or more: never).
    `spec` is (min, max, default, scale, reach), scale "octaves", "wrap" or "linear" (hba::core::modReachOf); the
    response is read as straight lines between its points."""
    lo, hi, _, scale, reach = spec
    if scale == "wrap":
        return 2.0
    edge = hi if amount > 0 else lo
    domain = (lambda v: math.log2(max(v, 1e-9))) if scale == "octaves" else (lambda v: v)
    room = (domain(edge) - domain(min(max(base, lo), hi))) / (amount * reach)  # the send that reaches the edge
    if room <= 0:
        return 0.0
    for i in range(1001):
        t = i / 1000
        if (evaluate(curve, t) if curve else t) >= room:
            return t
    return 2.0


def goes_flat(
    routes: Iterable[Parsed],
    values: Mapping[str, float],
    dests: Mapping[str, DestSpec],
    responses: Mapping[str, MapCurve] | None = None,
) -> float | None:
    """The share of its travel by which one macro has driven every route it has to the end of its range, where that
    comes before PINNED and the rest of the travel does nothing; None where some route still moves."""
    known = [
        pinned_at(dests[d], values.get(d, dests[d][2]), a, curve(r, responses))
        for d, a, r in routes
        if d in dests and a
    ]
    return max(known) if known and max(known) < PINNED else None


def dumps(preset: dict, ascii: bool = False) -> str:
    """A preset as the factory files hold it: four-space indents, keys in the preset's own order, a final newline.
    `ascii` escapes every non-ASCII character, as the products whose presets hold "\\u00d7" write them."""
    return json.dumps(preset, indent=4, ensure_ascii=ascii) + "\n"


def macro_problems(
    preset: dict,
    slots: int,
    free: int,
    name: re.Pattern[str] = NAME,
    dests: Container[str] | None = None,
    axes: Sequence[float] = (),
) -> list[str]:
    """What breaks the rules every factory preset's macros keep: eight distinct names the macro bar shows whole,
    each macro driving a pad axis at its specified value or a route from zero, and the slots the player needs left free."""
    out = []
    names = preset.get("macroNames", [])
    if len(names) != MACROS:
        out.append(f"{len(names)} macro names, not {MACROS}")
    if len(set(map(str, names))) != len(names):
        out.append(f"two macros share a name: {names}")
    for k, word in enumerate(names, 1):
        if not isinstance(word, str) or not name.match(word):
            out.append(f"macro {k} name {word!r} is not one capitalised word of at most nine letters")
    values = values_of(preset)
    for k in range(1, MACROS + 1):
        expected = axes[k - 1] if k <= len(axes) else 0
        if float(values.get(f"macro{k}", 0.0)) != expected:
            out.append(f"macro {k} does not rest at {expected}")
    matrix = preset.get("modMatrix", [])
    if len(matrix) > slots - free:
        out.append(f"{len(matrix)} routes: leaves fewer than {free} of the matrix's {slots} slots free")
    for r in matrix:
        source, dest, amount = r.get("source"), r.get("dest"), r.get("amount", 0.0)
        if dests is not None and dest not in dests:
            out.append(f"{source}: no destination {dest!r}")
        if not -1.0 <= amount <= 1.0:
            out.append(f"{source}: amount {amount} for {dest} is outside -1..1")
    for k, source in enumerate(SOURCES, 1):
        label = f"macro {k} ({names[k - 1]})" if k <= len(names) else f"macro {k}"
        routes = [r for r in matrix if r.get("source") == source]
        if k <= len(axes) and routes:
            out.append(f"{label} drives a pad directly and must leave the matrix free")
        if k > len(axes) and not routes:
            out.append(f"{label} moves nothing")
        seen = set()
        for r in routes:
            dest = r.get("dest")
            if abs(r.get("amount", 0.0)) <= 1e-4:
                out.append(f"{label}: amount {r.get('amount')} for {dest} moves nothing")
            if dest in seen:
                out.append(f"{label} routes {dest} twice: one route, its amount, is enough")
            seen.add(dest)
            if "map" in r and evaluate(r["map"], 0.0) != 0:
                out.append(f"{label}: the response on {dest} sends something at rest")
    return out


def _arguments(argv: Sequence[str] | None, presets: Path, default: str | None) -> tuple[str | None, Path]:
    parser = argparse.ArgumentParser(
        description="Write every factory preset's eight macros as designed, or check them."
    )
    mode = parser.add_mutually_exclusive_group(required=default is None)
    mode.add_argument("--check", action="store_true", help="fail unless every preset carries its macros as designed")
    mode.add_argument("--rewrite", action="store_true", help="write every preset's macros as designed")
    parser.add_argument("--presets", type=Path, default=presets, help="the presets folder (default: the product's)")
    args = parser.parse_args(argv)
    return ("check" if args.check else "rewrite" if args.rewrite else default), Path(args.presets)


def main(
    presets: Path,
    rewritten: Callable[[str, dict], dict],
    *,
    slots: int,
    free: int,
    table: Collection[str] | None = None,
    key: Literal["stem", "name"] = "stem",
    problems: Callable[[str, dict], list[str]] | None = None,
    name: re.Pattern[str] = NAME,
    dests: Container[str] | None = None,
    ascii: bool = False,
    exact: bool = False,
    default: str | None = "check",
    errors: Iterable[str] = (),
    argv: Sequence[str] | None = None,
    pad_axes: Mapping[str, Sequence[float]] | None = None,
) -> int:
    """Runs a product's assign_macros.py. `rewritten(key, preset)` returns the preset as --rewrite writes it (it may
    change the copy it is given); `key` names a preset by its file's "stem" or "name", as `table` lists them.
    --check fails where a rewrite would change a value (`exact`: a byte), or where the preset breaks
    macro_problems or the product's own `problems(key, preset)`; --rewrite writes only a bank that passes, and only
    the files it changes. Without a flag the script does `default`: "check", "rewrite", "new" (give macros to the
    presets that have none) or, with None, asks for one."""
    mode, folder = _arguments(argv, presets, default)
    paths = sorted(folder.glob("*.json"))
    label = (lambda p: p.stem) if key == "stem" else (lambda p: p.name)
    found = list(errors)
    if not paths:
        found.append(f"no factory presets in {folder}")
    if table is not None:
        keys = {label(p) for p in paths}
        found += [f"{k}: no preset file" for k in table if k not in keys]
        found += [f"{label(p)}: not in the table" for p in paths if label(p) not in table]
        paths = [p for p in paths if label(p) in table]
    writes = []
    for path in paths:
        text = path.read_text(encoding="utf-8")
        preset = json.loads(text)
        if mode == "new" and preset.get("macroNames"):
            continue
        want = rewritten(label(path), copy.deepcopy(preset))
        axes = pad_axes.get(label(path), ()) if pad_axes else ()
        why = macro_problems(want, slots, free, name, dests, axes) + (problems(label(path), want) if problems else [])
        out = dumps(want, ascii)
        if mode == "check":
            if want != preset:
                why.append("its macros are not the ones designed for it (run --rewrite)")
            elif exact and out != text:
                why.append("not written as --rewrite writes it (run --rewrite)")
        elif out != text:
            writes.append((path, out))
        found += [f"{label(path)}: {problem}" for problem in why]
    if found:
        print("\n".join(found), file=sys.stderr)
        return 1
    for path, out in writes:
        path.write_text(out, encoding="utf-8")
    if mode == "check":
        print(f"{len(paths)} presets checked: eight macros each, as designed")
    elif mode == "new":
        print(f"{len(writes)} presets given macros")
    else:
        print(f"{len(paths)} presets rewritten, {len(writes)} changed")
    return 0
