import contextlib
import io
import json
import tempfile
import unittest
from pathlib import Path
from typing import ClassVar

from factory import macros_lib
from factory.macros_lib import route

EARLY = [[0.0, 0.0, 0.0, "smooth"], [0.45, 0.64, 0.0, "smooth"], [1.0, 1.0, 0.0, "line"]]
NAMES = ["Open", "Bite", "Drive", "Sweep", "Tail", "Weight", "Width", "Space"]


def bank(**extra):
    """A preset that keeps every rule: its own Velocity route, then one route per macro."""
    preset = {
        "name": "Test",
        "params": {f"macro{k}": 0.0 for k in range(1, 9)},
        "macroNames": list(NAMES),
        "modMatrix": [route("Velocity", "drive", 0.5)] + [route(f"Macro {k}", f"p{k}", 0.5) for k in range(1, 9)],
    }
    preset.update(extra)
    return preset


def run(folder, rewritten, *argv, **kwargs):
    out, err = io.StringIO(), io.StringIO()
    kwargs.setdefault("slots", 16)
    kwargs.setdefault("free", 3)
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = macros_lib.main(folder, rewritten, argv=list(argv), **kwargs)
    return code, out.getvalue(), err.getvalue()


def as_designed(_, preset):
    names, matrix = list(NAMES), [route(f"Macro {k}", f"p{k}", 0.5) for k in range(1, 9)]
    return macros_lib.set_macros(preset, names, macros_lib.own_routes(preset) + matrix)


class RouteTests(unittest.TestCase):
    def test_factory_finger_routes_keep_the_macro_design_and_room_to_patch(self):
        expected = {
            "hba-2x9": 32,
            "subprint": 32,
            "nitride": 48,
            "kymogram": 32,
            "varactor": 48,
            "vitrelith": 48,
            "hba-3x12": 32,
            "isotidal": 32,
            "tract-form": 48,
            "hba-g96": 32,
            "apside": 48,
        }
        # A shared effects return may follow the newest key. Each finger must shape its own voice too.
        shared = ("tank", "phaser", "echo", "chorus", "arp", "delay", "reverb", "room")
        root = Path(__file__).resolve().parents[2] / "products"
        problems = []
        for slug, size in expected.items():
            files = list((root / slug / "presets").glob("*.json"))
            self.assertTrue(files, slug)
            for file in files:
                preset = json.loads(file.read_text(encoding="utf-8"))
                matrix = preset["modMatrix"]
                sources = {
                    r["source"]
                    for r in matrix
                    if abs(r["amount"]) > 0.0001 and not r["dest"].lower().startswith(shared)
                }
                keys = ("Aftertouch", "MPE Slide") if slug == "hba-2x9" else ("Pressure", "Slide")
                if len(matrix) > size - 4 or not sources.issuperset(keys):
                    problems.append(f"{slug}/{file.name}")
        self.assertFalse(
            problems,
            f"Give each sound per-voice pressure and slide with four slots free: {len(problems)} failures, starting with {problems[:4]}",
        )

    def test_a_route_writes_its_keys_in_the_order_the_products_do(self):
        self.assertEqual(
            list(route("Macro 1", "cutoff", 0.5, EARLY, "Mod 1")), ["source", "dest", "amount", "map", "via"]
        )
        self.assertEqual(route("Macro 1", "cutoff", 1), {"source": "Macro 1", "dest": "cutoff", "amount": 1})

    def test_a_computed_amount_keeps_three_places(self):
        self.assertEqual(macros_lib.rounded_route("Macro 2", "mix", 0.12345)["amount"], 0.123)
        self.assertEqual(macros_lib.rounded_route("Macro 2", "mix", 1)["amount"], 1.0)

    def test_own_routes_are_every_route_whose_source_is_not_a_macro(self):
        preset = {"modMatrix": [route("Macro 1", "a", 1.0), route("Mod 1", "b", 1.0), route("Macro 8", "c", 1.0)]}
        self.assertEqual(macros_lib.own_routes(preset), [route("Mod 1", "b", 1.0)])

    def test_moves_and_lines_give_the_same_routes(self):
        moves = [macros_lib.macro("Open", cutoff=(0.8, EARLY), res=0.2), macros_lib.macro("Drive", drive=1.0)]
        lines = ["Open: cutoff 0.8 early, res 0.2", "Drive: drive 1.0"]
        self.assertEqual(macros_lib.move_routes(moves), macros_lib.line_routes(lines, {"early": EARLY}))
        self.assertEqual(macros_lib.names_of(lines), ["Open", "Drive"])

    def test_a_destination_may_hold_spaces_and_the_amount_is_the_last_number(self):
        self.assertEqual(
            macros_lib.parse("Tone: Cutoff 1 0.59, FM Amt -0.2"),
            ("Tone", [("Cutoff 1", 0.59, None), ("FM Amt", -0.2, None)]),
        )
        self.assertEqual(macros_lib.parse_routes("clickAmt 1 early,"), [("clickAmt", 1.0, "early")])

    def test_a_response_the_product_does_not_name_is_an_error(self):
        with self.assertRaisesRegex(ValueError, "no response 'late'"):
            macros_lib.line_routes(["Open: cutoff 0.5 late"], {"early": EARLY})

    def test_a_drawn_map_or_via_survives_unless_the_design_gives_one(self):
        preset = {"modMatrix": [route("Macro 1", "cutoff", 0.3, EARLY, "Mod 2"), route("Macro 2", "res", 0.3, EARLY)]}
        designed = [
            route("Macro 1", "cutoff", 0.5),
            route("Macro 2", "res", 0.5, None, "Mod 1"),
            route("Macro 3", "drive", 0.5),
        ]
        kept = macros_lib.keep_drawn(designed, preset)
        self.assertEqual(
            kept,
            [
                route("Macro 1", "cutoff", 0.5, EARLY, "Mod 2"),
                route("Macro 2", "res", 0.5, EARLY, "Mod 1"),
                route("Macro 3", "drive", 0.5),
            ],
        )
        self.assertEqual(list(kept[1]), ["source", "dest", "amount", "map", "via"])


class NamingTests(unittest.TestCase):
    def test_pick_takes_the_first_free_name_that_fits(self):
        used = {"Bright"}
        self.assertEqual(macros_lib.pick("Bright", used, ["Brilliance", "Air"]), "Air")
        self.assertEqual(used, {"Bright", "Air"})
        with self.assertRaises(ValueError):
            macros_lib.pick("Air", used, ["Bright"])

    def test_an_amount_heads_for_the_end_with_more_room(self):
        self.assertEqual(macros_lib.non_clamping_dir(0.2, 0.0, 1.0, 1.0, 0.85), 0.8)
        self.assertEqual(macros_lib.non_clamping_dir(0.9, 0.0, 1.0, 1.0, 0.85), -0.85)
        self.assertEqual(macros_lib.non_clamping_dir(1.5, 0.0, 2.0, 1.0, 0.75), -0.75)


class LayoutTests(unittest.TestCase):
    def test_a_rewrite_moves_no_key(self):
        preset = {"name": "x", "macroNames": ["Old"], "modMatrix": [], "mod1Curve": []}
        macros_lib.set_macros(preset, list(NAMES), [route("Macro 1", "a", 1.0)])
        self.assertEqual(list(preset), ["name", "macroNames", "modMatrix", "mod1Curve"])

    def test_a_preset_without_names_gets_them_last_before_its_matrix(self):
        preset = {"name": "x", "modMatrix": [], "mod1Curve": []}
        macros_lib.set_macros(preset, list(NAMES), [])
        self.assertEqual(list(preset), ["name", "mod1Curve", "macroNames", "modMatrix"])

    def test_dumps_writes_the_factory_layout(self):
        self.assertEqual(macros_lib.dumps({"a": ["×1"]}), '{\n    "a": [\n        "×1"\n    ]\n}\n')
        self.assertEqual(macros_lib.dumps({"a": "×"}, ascii=True), '{\n    "a": "\\u00d7"\n}\n')

    def test_rest_writes_each_macro_at_zero(self):
        values = {"macro3": 0.4}
        macros_lib.rest(values, zero=0)
        self.assertEqual(values, {f"macro{k}": 0 for k in range(1, 9)})


class TravelTests(unittest.TestCase):
    SPEC: ClassVar[dict[str, tuple[float, float, float, str, float]]] = {
        "drive": (0.0, 1.0, 0.0, "linear", 0.5),
        "tuneHz": (20.0, 200.0, 50.0, "octaves", 1.0),
        "phase": (0.0, 360.0, 0.0, "wrap", 180.0),
    }

    def test_evaluate_reads_held_and_straight_segments(self):
        held = [[0, 0, 0, "hold"], [0.3, 1, 0, "hold"]]
        self.assertEqual(macros_lib.evaluate(held, 0.29), 0)
        self.assertEqual(macros_lib.evaluate(held, 0.3), 1)
        self.assertAlmostEqual(macros_lib.evaluate(EARLY, 0.225), 0.32)

    def test_a_macro_whose_every_route_pins_early_goes_flat(self):
        flat = macros_lib.goes_flat([("drive", 1.0, None)], {"drive": 0.75}, self.SPEC)
        self.assertIsNotNone(flat)
        assert flat is not None
        self.assertAlmostEqual(flat, 0.5)
        self.assertIsNone(
            macros_lib.goes_flat([("drive", 1.0, None), ("tuneHz", 1.0, None)], {"drive": 0.75}, self.SPEC)
        )
        self.assertIsNone(macros_lib.goes_flat([("phase", 1.0, None)], {}, self.SPEC))

    def test_num_reads_cpp_float_arithmetic_only(self):
        self.assertAlmostEqual(macros_lib.num("4.0f / 3.0f"), 4.0 / 3.0)
        self.assertAlmostEqual(macros_lib.num("-2.5f + (1.0f * 2.0f)"), -0.5)
        for bad in ("kMax", "()", "1.0f / 0.0f", "--", "2 ** 10"):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                macros_lib.num(bad)


class MotionTests(unittest.TestCase):
    def test_a_modulators_routes_follow_the_first_macro_that_opens_it(self):
        macros = [macros_lib.parse("Busy: density 1"), macros_lib.parse("Build: motion2Depth 1, motion1Depth 1")]
        motions = {1: [("velocity", 0.3, None)], 2: [("density", 0.5, None)], 3: [("swing", 0.2, None)]}
        sources = [r["source"] for r in macros_lib.motion_matrix(macros, motions)]
        self.assertEqual(sources, ["Macro 1", "Macro 2", "Macro 2", "Motion 2", "Motion 1", "Motion 3"])

    def test_a_modulator_no_macro_opens_or_that_sends_at_rest_is_reported(self):
        macros = [macros_lib.parse("Build: motion1Depth 1")]
        motions = {1: [("density", 0.5, "slow")], 2: [("velocity", 0.0, None)]}
        problems = macros_lib.motion_problems(macros, motions, {"slow": [[0, 0, 0, "line"], [1, 1, 0, "line"]]})
        self.assertEqual(
            problems,
            [
                "Motion 1: response 'slow' sends something at rest",
                "Motion 2 is set up but no macro opens its depth",
                "Motion 2: amount 0.0 for velocity",
            ],
        )


class RuleTests(unittest.TestCase):
    def problems(self, preset, **kwargs):
        return macros_lib.macro_problems(preset, kwargs.pop("slots", 16), kwargs.pop("free", 3), **kwargs)

    def test_a_preset_that_keeps_every_rule_has_no_problem(self):
        self.assertEqual(self.problems(bank(), dests={"drive", *(f"p{k}" for k in range(1, 9))}), [])

    def test_each_broken_rule_is_reported(self):
        cases = {
            "7 macro names, not 8": bank(macroNames=NAMES[:7]),
            "two macros share a name": bank(macroNames=["Open"] * 8),
            "macro 2 name 'bite' is not one capitalised word": bank(macroNames=["Open", "bite", *NAMES[2:]]),
            "macro 3 does not rest at 0": bank(params={"macro3": 0.5}),
            "10 routes: leaves fewer than 3": bank(modMatrix=bank()["modMatrix"] + [route("Mod 1", "a", 1.0)] * 1),
            "macro 4 (Sweep) moves nothing": bank(
                modMatrix=[r for r in bank()["modMatrix"] if r["source"] != "Macro 4"]
            ),
            "amount 0.0 for p5 moves nothing": bank(
                modMatrix=[route("Macro 5", "p5", 0.0) if r["source"] == "Macro 5" else r for r in bank()["modMatrix"]]
            ),
            "routes p6 twice": bank(modMatrix=bank()["modMatrix"] + [route("Macro 6", "p6", 0.1)]),
            "amount 1.5 for drive is outside -1..1": bank(
                modMatrix=[route("Velocity", "drive", 1.5), *bank()["modMatrix"][1:]]
            ),
            "the response on p7 sends something at rest": bank(
                modMatrix=[
                    *bank()["modMatrix"][:7],
                    route("Macro 7", "p7", 0.5, [[0, 0.2, 0, "line"], [1, 1, 0, "line"]]),
                    *bank()["modMatrix"][8:],
                ]
            ),
        }
        for expected, preset in cases.items():
            with self.subTest(expected):
                self.assertTrue(any(expected in p for p in self.problems(preset, slots=12)), self.problems(preset))

    def test_a_destination_outside_the_products_is_reported(self):
        self.assertEqual(
            self.problems(bank(), dests={f"p{k}" for k in range(1, 9)}), ["Velocity: no destination 'drive'"]
        )

    def test_a_flat_preset_rests_at_its_top_level_and_names_may_be_looser(self):
        preset = bank(macroNames=["SubLock", *NAMES[1:]], macro2=0.2)
        del preset["params"]
        self.assertEqual(self.problems(preset, name=macros_lib.WORD), ["macro 2 does not rest at 0"])


class MainTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.folder = Path(self.tmp.name)
        self.addCleanup(self.tmp.cleanup)

    def write(self, name, preset, text=None):
        path = self.folder / f"{name}.json"
        path.write_text(text if text is not None else macros_lib.dumps(preset), encoding="utf-8")
        return path

    def test_check_passes_a_bank_as_designed_and_fails_one_that_drifted(self):
        self.write("a", bank())
        self.assertEqual(
            run(self.folder, as_designed, "--check")[:2], (0, "1 presets checked: eight macros each, as designed\n")
        )
        self.write("b", bank(macroNames=["Stale", *NAMES[1:]]))
        code, _, err = run(self.folder, as_designed, "--check")
        self.assertEqual((code, err), (1, "b: its macros are not the ones designed for it (run --rewrite)\n"))

    def test_exact_checks_the_bytes_and_the_rest_only_the_values(self):
        self.write("a", bank(), json.dumps(bank(), indent=2) + "\n")
        self.assertEqual(run(self.folder, as_designed, "--check")[0], 0)
        self.assertIn("not written as --rewrite writes it", run(self.folder, as_designed, "--check", exact=True)[2])

    def test_rewrite_writes_only_the_presets_it_changes(self):
        same = self.write("a", bank())
        stale = self.write("b", bank(macroNames=["Stale"] * 8), json.dumps(bank(macroNames=["Stale"] * 8)))
        before = same.stat().st_mtime_ns
        self.assertEqual(run(self.folder, as_designed, "--rewrite")[:2], (0, "2 presets rewritten, 1 changed\n"))
        self.assertEqual(stale.read_text(encoding="utf-8"), macros_lib.dumps(bank()))
        self.assertEqual(same.stat().st_mtime_ns, before)

    def test_rewrite_writes_nothing_when_the_design_breaks_a_rule(self):
        stale = self.write("a", bank(macroNames=["Stale"] * 8))

        def too_many(key, preset):
            preset = as_designed(key, preset)
            preset["modMatrix"] += [route("Mod 1", "x", 0.1)] * 8
            return preset

        code, _, err = run(self.folder, too_many, "--rewrite")
        self.assertEqual(code, 1)
        self.assertIn("17 routes: leaves fewer than 3 of the matrix's 16 slots free", err)
        self.assertEqual(json.loads(stale.read_text(encoding="utf-8"))["macroNames"], ["Stale"] * 8)

    def test_the_table_and_the_folder_must_name_the_same_presets(self):
        self.write("a", bank())
        self.write("b", bank())
        code, _, err = run(self.folder, as_designed, "--check", table={"a": 1, "c": 1})
        self.assertEqual((code, err), (1, "c: no preset file\nb: not in the table\n"))
        self.assertEqual(run(self.folder, as_designed, "--check", table={"a.json": 1, "b.json": 1}, key="name")[0], 0)

    def test_a_products_own_problems_and_bank_errors_are_reported(self):
        self.write("a", bank())
        code, _, err = run(
            self.folder, as_designed, "--check", problems=lambda key, _: [f"{key} is odd"], errors=["a table error"]
        )
        self.assertEqual((code, err), (1, "a table error\na: a is odd\n"))
        self.assertEqual(
            run(self.folder / "missing", as_designed, "--check")[2],
            f"no factory presets in {self.folder / 'missing'}\n",
        )

    def test_without_a_flag_the_script_does_its_default(self):
        self.write("a", bank())
        self.write("b", {"name": "b", "params": {}, "modMatrix": []})
        self.assertEqual(run(self.folder, as_designed)[0], 1)
        self.assertEqual(run(self.folder, as_designed, default="new")[:2], (0, "1 presets given macros\n"))
        self.assertEqual(run(self.folder, as_designed)[0], 0)
        with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
            run(self.folder, as_designed, default=None)

    def test_presets_may_come_from_another_folder(self):
        other = self.folder / "other"
        other.mkdir()
        (other / "a.json").write_text(macros_lib.dumps(bank()), encoding="utf-8")
        self.assertEqual(run(self.folder / "none", as_designed, "--check", "--presets", str(other))[0], 0)


if __name__ == "__main__":
    unittest.main()
