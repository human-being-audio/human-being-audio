import csv
import gzip
import io
import json
import plistlib
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

from factory import catalog
from research.performance.metrics import summarize
from research.performance.report import aggregate, hop_cost, overruns, pairs, report, traces, trial
from research.performance.run import CANDIDATE, CONTROL, ROLES, SCHEMA, identify, measured, plan, run, validate


def probe():
    def snapshot(footprint, peak, rss):
        return dict(footprint_bytes=footprint << 20, peak_footprint_bytes=peak << 20, rss_bytes=rss << 20)

    return dict(
        rate=48000,
        block=48,
        warmup_blocks=17,
        process_cpu_ns=4_500_000,
        blocks=[
            [1_000_000, 1_000_000, 0, 0],
            [1_500_000, 500_000, 125_500, 4],
            [750_000, 750_000, 250_000, 0],
            [1_250_000, 1_100_000, 0, 2],
            [900_000, 450_000, 150_000, 1],
        ],
        memory=dict(
            before=snapshot(10, 13, 16),
            prepared=snapshot(15, 20, 28),
            warm=snapshot(17, 20, 25),
            end=snapshot(16, 20, 24),
        ),
    )


class PerformanceTests(unittest.TestCase):
    def test_exact_deadlines_count_as_on_time_and_the_longest_wall_time_keeps_its_own_cpu_and_midi(self):
        self.assertEqual(
            summarize(probe()),
            dict(
                n=5,
                cpu_pct=76,
                process_pct=90,
                wall_pct=108,
                p50_pct=100,
                p95_pct=150,
                p99_pct=150,
                p999_pct=150,
                p99_cpu_pct=110,
                max_pct=150,
                max_cpu_pct=110,
                overruns=2,
                cpu_overruns=1,
                late_finishes=3,
                worst_block=1,
                worst_cpu_pct=50,
                worst_late_us=125.5,
                worst_midi=4,
                footprint_mib=6,
                peak_mib=10,
                growth_mib=-1,
                rss_mib=8,
            ),
        )

    def test_nearest_rank_preserves_the_tail_in_an_unsorted_run(self):
        raw = probe()
        raw["blocks"] = [[i * 1000, 0, 0, 0] for i in range(1000, 0, -1)]
        result = summarize(raw)
        self.assertEqual(
            [result[key] for key in ("p50_pct", "p95_pct", "p99_pct", "p999_pct", "max_pct")], [50, 95, 99, 99.9, 100]
        )

    def test_a_fractional_nanosecond_budget_is_not_rounded(self):
        raw = dict(probe(), rate=48000, block=128, blocks=[[2_666_666, 0, 0, 0], [2_666_667, 0, 0, 0]])
        result = summarize(raw)
        self.assertEqual(result["overruns"], 1)
        self.assertAlmostEqual(result["max_pct"], 100.0000125, places=10)

    def test_reject_incomplete_or_invalid_probe_data_at_the_source(self):
        for field, value in (
            ("rate", float("nan")),
            ("block", 0),
            ("warmup_blocks", -1),
            ("process_cpu_ns", True),
            ("blocks", []),
            ("blocks", [[0, 1, 2]]),
            ("blocks", [[1, 2, -1, 0]]),
            ("blocks", [[1, 2, 0, 0.5]]),
            ("memory", {}),
        ):
            with self.subTest(field=field, value=value), self.assertRaisesRegex(ValueError, field):
                summarize(dict(probe(), **{field: value}))
        raw = probe()
        del raw["memory"]["end"]["peak_footprint_bytes"]
        with self.assertRaisesRegex(ValueError, r"memory\.end\.peak_footprint_bytes"):
            summarize(raw)


class ProtocolTests(unittest.TestCase):
    def test_every_product_has_one_workload_and_a_control_in_each_round(self):
        slugs = list(measured())
        self.assertCountEqual(
            [s for group in ROLES.values() for s in group],
            slugs,
            "Give each active VST3 one playback role in research/performance/run.py",
        )
        order = list(plan(slugs, (64, 256), 3, 2027))
        self.assertEqual(order, list(plan(slugs, (64, 256), 3, 2027)))
        cases = [(s, b) for s in [CONTROL, *slugs] for b in (64, 256)]
        for i in range(3):
            self.assertCountEqual(order[i * len(cases) : (i + 1) * len(cases)], [(i + 1, s, b) for s, b in cases])

    @staticmethod
    def bundle(directory, item):
        """A VST3 `identify` accepts for a product, and its Contents folder."""
        contents = directory / (item["name"] + ".vst3") / "Contents"
        (contents / "MacOS").mkdir(parents=True)
        (contents / "MacOS/plugin").write_bytes(b"executable")
        (contents / "Info.plist").write_bytes(
            plistlib.dumps(
                dict(
                    CFBundleIdentifier=item["bundle"],
                    CFBundleExecutable="plugin",
                    CFBundleShortVersionString="0.1.0",
                )
            )
        )
        return contents

    def test_a_run_with_no_products_named_reaches_its_first_trial(self):
        args = SimpleNamespace(
            products=[],
            blocks=[48],
            repeats=1,
            seed=2027,
            role=None,
            program=1,
            candidate_dir=None,
            wait_for_state_child=None,
        )
        with tempfile.TemporaryDirectory() as root:
            args.vst3_dir = Path(root)
            for item in catalog.products().values():
                self.bundle(args.vst3_dir, item)
            starter = args.vst3_dir / "Kindred.vst3/Contents/Resources/Kindred Studio/Cutline/Snare 18 · Dry.wav"
            starter.parent.mkdir(parents=True)
            starter.write_bytes(b"fixture")
            with patch("research.performance.run.plan", side_effect=StopIteration) as trials:
                with self.assertRaises(StopIteration):
                    run(args)
        self.assertEqual(trials.call_args.args[0], list(measured()))

    def test_kindred_draws_its_factory_kit_from_its_starter_sounds(self):
        item = catalog.products()["kindred"]
        with tempfile.TemporaryDirectory() as root:
            path = Path(root)
            bundle = self.bundle(path, item)
            with self.assertRaisesRegex(ValueError, "Kindred Studio"):
                identify("kindred", item, path, 1)
            starter = bundle / "Resources/Kindred Studio/Cutline/Snare 18 · Dry.wav"
            starter.parent.mkdir(parents=True)
            starter.write_bytes(b"fixture")
            _, case = identify("kindred", item, path, 1)
            presets = Path(__file__).resolve().parents[2] / "products/kindred/presets"
            lines = (presets / "programs.txt").read_text(encoding="utf-8").splitlines()
            order = [line.strip() for line in lines if line.strip()]
            self.assertEqual(case["program"], 1)
            self.assertEqual(case["preset"], json.loads((presets / order[1]).read_text(encoding="utf-8"))["name"])

    @staticmethod
    def sample():
        return dict(
            probe(),
            schema=SCHEMA,
            warmup_blocks=10,
            rate=240,
            repeat=1,
            slug="test",
            instrument=False,
            rms=0.1,
            peak=0.5,
            residual_rms=0.02,
            output_fnv64="a123",
            preset="Factory",
            role="mix",
        )

    def plugin(self, **changes):
        raw = dict(
            self.sample(),
            name=catalog.products()["subprint"]["name"],
            program=1,
            role="bass",
            vendor=catalog.studio()["publisher"],
            settle_ms=240,
        )
        return dict(raw, **changes)

    @staticmethod
    def simulate_run(directory, simulate, repeats=1, tag=None):
        """Run Subprint's reference and candidate builds, whose paths are their names, against a simulated probe."""

        def identify(slug, item, directory, program):
            return directory, dict(name=item["name"], program=program, sha256=directory)

        args = SimpleNamespace(
            products=["subprint"],
            blocks=[48],
            repeats=repeats,
            seed=2027,
            role=None,
            rate=240,
            program=1,
            seconds=1,
            probe=Path(__file__),
            output=directory,
            vst3_dir="reference",
            candidate_dir="candidate",
            wait_for_state_child=tag,
        )
        with (
            patch("research.performance.run.identify", identify),
            patch("research.performance.run.command", return_value="host"),
            patch("os.getloadavg", return_value=(1,), create=True),
            patch("subprocess.run", simulate),
        ):
            run(args)

    def test_reject_incorrect_routing_program_or_duration(self):
        for changes in (
            dict(preset="Init"),
            dict(blocks=[[1, 2, 3, 4]]),
            dict(residual_rms=0),
            dict(peak=float("inf")),
            dict(rms=0.0),
            dict(output_fnv64=""),
            dict(role="kick"),
        ):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                validate(dict(self.sample(), **changes), {"preset": "Factory", "role": "mix"}, 240, 48, 1)

    def test_state_child_requires_a_matching_tag_fingerprint_and_extra_prime(self):
        expected = dict(state_child="Asset")
        raw = dict(self.sample(), **expected, state_child_fnv64="0123456789abcdef", prime_blocks=2)
        for field in ("state_child", "state_child_fnv64", "prime_blocks"):
            with self.subTest(missing=field), self.assertRaisesRegex(ValueError, field):
                validate({k: v for k, v in raw.items() if k != field}, expected, 240, 48, 1)
        for changes in (
            dict(state_child="asset"),
            dict(prime_blocks=1),
            dict(prime_blocks=3),
            dict(state_child_fnv64=123),
            dict(state_child_fnv64="0123"),
            dict(state_child_fnv64="0123456789abcdeg"),
        ):
            with self.subTest(changes=changes), self.assertRaises(ValueError):
                validate(dict(raw, **changes), expected, 240, 48, 1)
        for name in ("", "1Asset", "Asset/Child", "Asset Child", None):
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, "state_child"):
                validate(dict(raw, state_child=name), dict(state_child=name), 240, 48, 1)
        for key in ("state_child", "state_child_fnv64"):
            with self.subTest(unexpected=key), self.assertRaisesRegex(ValueError, "Unexpected"):
                validate(dict(self.sample(), **{key: raw[key]}), {}, 240, 48, 1)
        with self.assertRaisesRegex(ValueError, "state_child"):
            validate(dict(raw, slug=CONTROL), dict(expected, slug=CONTROL), 240, 48, 1)
        validate(dict(raw, prime_blocks=3, program=0), expected, 240, 48, 1)

    def test_a_plugin_records_how_long_it_took_to_go_idle_and_the_empty_host_records_nothing(self):
        expected = dict(name=catalog.products()["subprint"]["name"])
        validate(self.plugin(settle_ms=0), expected, 240, 48, 1)
        for settle in (None, -1, 0.5, True, "240"):
            raw = self.plugin(settle_ms=settle)
            if settle is None:
                del raw["settle_ms"]
            with self.subTest(settle=settle), self.assertRaisesRegex(ValueError, "settle_ms"):
                validate(raw, expected, 240, 48, 1)
        with self.assertRaisesRegex(ValueError, "settle_ms"):
            validate(dict(self.sample(), settle_ms=0), {}, 240, 48, 1)
        with self.assertRaisesRegex(ValueError, "schema"):
            validate(self.plugin(schema=1), expected, 240, 48, 1)

    def test_runner_stops_when_one_build_renders_differently_across_repetitions(self):
        for varying in (None, "reference", "candidate"):
            seen = []

            def simulate(cmd, varying=varying, seen=seen, **kwargs):
                if cmd[1] == "-":
                    return SimpleNamespace(returncode=0, stdout=json.dumps(self.sample()))
                fingerprint = "a" if cmd[1] == "reference" else "b"
                if cmd[1] == varying:
                    seen.append(cmd)
                    fingerprint += str(len(seen))
                return SimpleNamespace(returncode=0, stdout=json.dumps(self.plugin(output_fnv64=fingerprint)))

            with self.subTest(varying=varying), tempfile.TemporaryDirectory() as td, redirect_stdout(io.StringIO()):
                if varying is None:
                    self.simulate_run(Path(td) / "run", simulate, repeats=2)
                    continue
                name = "subprint" + (CANDIDATE if varying == "candidate" else "")
                with self.assertRaisesRegex(SystemExit, f"repetitions: {name} at 48 frames\\. "):
                    self.simulate_run(Path(td) / "run", simulate, repeats=2)

    def test_runner_waits_for_both_builds_and_leaves_the_control_and_original_protocol_alone(self):
        for tag in (None, "Asset"):

            def simulate(cmd, tag=tag, **kwargs):
                raw = self.plugin() if cmd[1] != "-" else self.sample()
                if tag and cmd[1] != "-":
                    self.assertEqual(cmd[7:], ["--wait-for-state-child", tag])
                    raw.update(state_child=tag, state_child_fnv64="0123456789abcdef", prime_blocks=2)
                else:
                    self.assertEqual(len(cmd), 7)
                return SimpleNamespace(returncode=0, stdout=json.dumps(raw))

            with self.subTest(tag=tag), tempfile.TemporaryDirectory() as td, redirect_stdout(io.StringIO()):
                directory = Path(td) / "run"
                self.simulate_run(directory, simulate, tag=tag)
                cases = json.loads((directory / "manifest.json").read_text())["cases"]
                self.assertNotIn("state_child", cases[CONTROL])
                for key in ("subprint", "subprint" + CANDIDATE):
                    self.assertEqual(cases[key].get("state_child"), tag)
                for mode in ("trials", "summary", "pairs"):
                    with redirect_stdout(io.StringIO()) as stream:
                        report(directory, mode)
                    rows = list(csv.DictReader(io.StringIO(stream.getvalue())))
                    self.assertEqual(len(rows), 1 if mode == "pairs" else 3)
                    for row in rows:
                        if tag:
                            control = row["slug"] == CONTROL
                            self.assertEqual(row["state_child"], "" if control else tag)
                            self.assertEqual(row["state_child_fnv64"], "" if control else "0123456789abcdef")
                            self.assertEqual(row["prime_blocks"], "" if control else "2")
                        else:
                            self.assertNotIn("state_child", row)

    def test_state_must_match_across_builds_and_repetitions_even_when_pcm_matches(self):
        raw = dict(self.sample(), state_child="Asset", state_child_fnv64="0123456789abcdef", prime_blocks=2)
        a = trial(raw, summarize(raw), "a")
        b = dict(a, slug="test" + CANDIDATE)
        for field, change in (("state_child", "Other"), ("state_child_fnv64", "fedcba9876543210"), ("prime_blocks", 3)):
            with self.subTest(field=field):
                later = dict(a, repeat=2, **{field: change})
                with self.assertRaisesRegex(ValueError, field):
                    list(aggregate([a, later]))
                with self.assertRaisesRegex(ValueError, field):
                    list(pairs([a, dict(b, **{field: change})]))
                with self.assertRaisesRegex(ValueError, field):
                    list(pairs([a, b, later, dict(later, slug=b["slug"])]))

    def test_trace_manifest_requires_all_repetitions_and_rejects_a_copy_of_another(self):
        with tempfile.TemporaryDirectory() as td:
            directory = Path(td)
            manifest = dict(
                schema=SCHEMA,
                cases={"test": {"preset": "Factory"}},
                rate=240,
                seconds=1,
                repeats=2,
                blocks=[48],
                order=[[1, "test", 48], [2, "test", 48]],
            )
            (directory / "manifest.json").write_text(json.dumps(manifest))

            def record(n, raw):
                (directory / f"{n}-test-48.json.gz").write_bytes(gzip.compress(json.dumps(raw).encode()))

            record(1, self.sample())
            with self.assertRaises(FileNotFoundError):
                list(traces(directory))
            record(2, self.sample())
            with self.assertRaisesRegex(ValueError, "repeat"):
                list(traces(directory))
            record(2, dict(self.sample(), repeat=2))
            self.assertEqual(len(list(traces(directory))), 2)

    def test_typical_cost_uses_run_median_and_never_hides_a_single_overrun(self):
        raw = dict(self.sample(), rate=48000)
        rows = [trial(raw, summarize(raw), "id")]
        for i in (2, 3):
            quiet = dict(raw, repeat=i, blocks=[[1, 2, 3, 0]] * 5)
            rows.append(trial(quiet, summarize(quiet), "id"))
        (summary,) = aggregate(rows)
        self.assertEqual(summary["cpu_pct"], rows[1]["cpu_pct"])
        self.assertEqual(summary["max_pct"], rows[0]["max_pct"])
        self.assertEqual((summary["overruns"], summary["cpu_overruns"]), (2, 1))
        self.assertEqual([t["index"] for t in overruns(raw)], [1, 3])
        rows[2]["preset"] = "Other"
        with self.assertRaisesRegex(ValueError, "preset"):
            list(aggregate(rows))

    def test_process_counters_are_optional_and_require_both_readings(self):
        raw = self.sample()
        measured = dict(raw, process_instructions=800, process_cycles=400)
        a = trial(measured, summarize(measured), "a")
        b = dict(a, slug="test" + CANDIDATE, process_instructions=600, process_cycles=350)
        (comparison,) = pairs([a, b])
        self.assertEqual(comparison["process_instructions_saved_pct"], 25)
        self.assertEqual(comparison["process_cycles_saved_pct"], 12.5)
        (summary,) = aggregate([a, dict(a, repeat=2, process_cycles=300)])
        self.assertEqual(summary["process_cycles"], 350)
        legacy = trial(raw, summarize(raw), "legacy")
        self.assertNotIn("process_cycles", next(aggregate([a, legacy])))
        self.assertNotIn("process_cycles_saved_pct", next(pairs([legacy, b])))
        for bad in (
            dict(raw, process_instructions=800),
            dict(measured, process_cycles=0),
            dict(measured, process_instructions=-1),
        ):
            with self.assertRaisesRegex(ValueError, "process_"):
                summarize(bad)

    def test_hop_boundary_counts_both_priming_and_warmup(self):
        raw = self.sample()
        # Eleven preceding blocks put the first and fifth active callbacks at multiples of four.
        stats = hop_cost(raw, 4 * raw["block"])
        self.assertEqual((stats["on_count"], stats["on_median_us"], stats["other_median_us"]), (2, 725, 750))
        self.assertEqual(hop_cost(dict(raw, prime_blocks=2), 192)["on_median_us"], 1100)
        for size in (24, 48, 100, 4096):
            with self.assertRaisesRegex(ValueError, "hop"):
                hop_cost(raw, size)

    def test_pairs_reverse_order_for_each_case_and_keep_one_control(self):
        order = list(plan(["one", "two"], [64, 256], 6, 2027, paired=True))
        self.assertEqual(len(order), 60)
        for block in (64, 256):
            for repeat in range(1, 7):
                self.assertEqual(order.count((repeat, CONTROL, block)), 1)
            for slug in ("one", "two"):
                for repeat in (1, 3, 5):
                    offsets = [
                        order.index((r, slug, block)) - order.index((r, slug + CANDIDATE, block))
                        for r in (repeat, repeat + 1)
                    ]
                    self.assertCountEqual(offsets, [1, -1])

    def test_comparisons_require_matching_audio_and_latency_in_every_run(self):
        raw = self.sample()
        a = dict(trial(raw, summarize(raw), "a"), cpu_pct=40, footprint_mib=32, on_median_us=500)
        b = dict(a, slug="test" + CANDIDATE, cpu_pct=30, footprint_mib=19, on_median_us=375)
        rows = list(pairs([b, a, {"slug": CONTROL}, dict(a, repeat=2), dict(b, repeat=2)]))
        self.assertEqual([r["order"] for r in rows], ["BA", "AB"])
        for row in rows:
            self.assertEqual(row["cpu_saved_pct"], 25)
            self.assertEqual(row["on_median_saved_pct"], 25)
            self.assertEqual(row["footprint_saved_mib"], 13)
        for bad in (
            [a],
            [a, a],
            [a, {"slug": CONTROL}, b],
            [a, dict(b, repeat=2)],
            [a, dict(b, latency_frames=5)],
            [a, dict(b, quality="Eco")],
            [a, dict(b, output_fnv64="abc")],
            [a, b, dict(a, repeat=2, peak=0.8), dict(b, repeat=2, peak=0.8)],
        ):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                list(pairs(bad))


if __name__ == "__main__":
    unittest.main()
