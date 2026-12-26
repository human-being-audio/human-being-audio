"""Regression fixtures run without a DAW, licensed tools, or a system plug-in directory."""

from __future__ import annotations

import csv
import json
import re
import struct
import tempfile
import unittest
import wave
from pathlib import Path
from unittest.mock import patch

import aax
import aax_kit
import aax_local
import aax_qualify
import aax_validator


class WindowsVersion(unittest.TestCase):
    def test_checks_product_and_both_versions_in_the_version_resource(self):
        slug = "kindred"
        item = aax.product(slug)
        version = item["version"]

        def resource(name, product_version, file_version):
            data = bytearray()
            for key, value in (
                ("ProductName", name),
                ("ProductVersion", product_version),
                ("FileVersion", file_version),
            ):
                data.extend((key + "\0").encode("utf-16le"))
                data.extend(bytes(-len(data) % 4))
                data.extend((value + "\0").encode("utf-16le"))
            lines = [f"{i:04X}: {data[i : i + 16].hex(' ', 4)} |...|" for i in range(0, len(data), 16)]
            return "Type: VERSIONINFO (ID 16) [\n Data (\n" + "\n".join(lines) + "\n )\n]"

        good = resource(item["name"], version, version)
        aax.check_windows_version(good, slug)
        for invalid in (
            "",
            good + good,
            resource("Other", version, version),
            resource(item["name"], version + "0", version),
            resource(item["name"], version, "0.0.0"),
        ):
            with self.subTest(data=invalid), self.assertRaises(ValueError):
                aax.check_windows_version(invalid, slug)


class LocalCopies(unittest.TestCase):
    def test_install_upgrade_failed_swap_and_exact_removal(self):
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory)
            old, new, target = (base / folder / "Tract Form.aaxplugin" for folder in ("old", "new", "host"))
            for folder in (old, new):
                folder.mkdir(parents=True)
            (old / "retired").write_bytes(b"previous")
            (new / "fresh").write_bytes(b"updated")
            aax_local.deploy(target, old, None)
            with self.assertRaises(FileExistsError):
                aax_local.deploy(target, new, None)
            with self.assertRaises(ValueError):
                aax_local.deploy(target, None, target)
            rename = Path.rename

            def fail_swap(path, destination):
                if destination == target and path.parent != target.parent:
                    raise OSError("busy")
                return rename(path, destination)

            with patch.object(Path, "rename", fail_swap), self.assertRaisesRegex(OSError, "busy"):
                aax_local.deploy(target, new, old)
            self.assertEqual(aax_local.files(target), aax_local.files(old))
            aax_local.deploy(target, new, old)
            self.assertEqual(aax_local.files(target), aax_local.files(new))
            (target / "fresh").write_bytes(b"modified")
            with self.assertRaises(ValueError):
                aax_local.deploy(target, None, new)
            (target / "fresh").write_bytes(b"updated")
            aax_local.deploy(target, None, new)
            self.assertEqual(list(target.parent.iterdir()), [])


class Inventory(unittest.TestCase):
    def test_missing_extra_failed_or_changing_bundles_never_publish(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            apple, win, report = root / "mac", root / "win", root / "checks.tsv"
            for folder in (apple, win):
                for slug in aax.PRODUCTS:
                    (folder / aax.build_bundle(slug).name).mkdir(parents=True)
            extra = win / "Unknown.aaxplugin"
            extra.mkdir()
            with self.assertRaises(ValueError):
                aax_qualify.require_catalogue(win)
            extra.rmdir()
            sample = apple / aax.build_bundle("kindred").name
            sample.rmdir()
            with self.assertRaises(ValueError):
                aax_qualify.qualify(apple, win, root, report)
            sample.mkdir()
            hashes = ("b", "c")
            with (
                patch.object(aax, "check") as check,
                patch.object(aax_qualify, "fingerprints", return_value=hashes) as read,
                patch.object(aax_validator, "run") as run,
            ):
                run.side_effect = ValueError("validator failed")
                with self.assertRaisesRegex(ValueError, "validator failed"):
                    aax_qualify.qualify(apple, win, root, report)
                self.assertFalse(report.exists())
                run.side_effect = None
                read.side_effect = [hashes] * (len(aax.PRODUCTS) + 1) + [("changed", "c")]
                with self.assertRaisesRegex(ValueError, "changed"):
                    aax_qualify.qualify(apple, win, root, report)
                self.assertFalse(report.exists())
                read.side_effect = None
                check.reset_mock()
                aax_qualify.qualify(apple, win, root, report)
                self.assertEqual(check.call_count, 3 * len(aax.PRODUCTS))
                with report.open(encoding="utf-8") as file:
                    rows = list(csv.DictReader(file, delimiter="\t"))
                self.assertEqual({row["Slug"] for row in rows}, set(aax.PRODUCTS))
                self.assertEqual(rows[0]["Windows binary SHA256"], "b")
                with self.assertRaises(FileExistsError):
                    aax_qualify.qualify(apple, win, root, report)


class Session(unittest.TestCase):
    def test_the_automation_step_names_controls_as_the_plug_ins_do(self):
        step = (Path(aax_kit.__file__).parent / "aax_kit/README.md").read_text(encoding="utf-8")
        without_lane = re.search(r"Its (.+?) have no automation lane\.", step)
        assert without_lane is not None
        written = {
            "peak-mantle": (r"Write opposing ramps on (.+?) in Peak Mantle\.",),
            "livecut-redux": (r"In Livecut Redux write (.+?) separately\.", r"Move (.+?) in the editor"),
        }
        for slug, sentences in written.items():
            reference = aax.ROOT / "products" / slug / "docs/parameters.json"
            lanes = {
                p["name"]: p["automatable"] for p in json.loads(reference.read_text(encoding="utf-8"))["parameters"]
            }
            for sentence in sentences:
                found = re.search(sentence, step)
                assert found is not None, sentence
                for name in re.split(r", | and ", found[1]):
                    self.assertIs(lanes.get(name), True, f"{slug}: {name} has no automation lane")
            if slug == "livecut-redux":
                self.assertEqual(
                    re.split(r", | and ", without_lane[1]),
                    [name for name, automatable in lanes.items() if not automatable],
                )

    def test_synchronised_inputs_and_result_sheet(self):
        with tempfile.TemporaryDirectory() as directory:
            kit = Path(directory) / "kit"
            aax_kit.generate(kit)
            with self.assertRaises(FileExistsError):
                aax_kit.generate(kit)
            for name, channels in (("Main", 2), ("Key", 1)):
                with wave.open(str(kit / (name + ".wav"))) as audio:
                    self.assertEqual(
                        (audio.getnchannels(), audio.getframerate(), audio.getnframes()), (channels, 48000, 768000)
                    )
                    first = audio.readframes(12000)
                    second = audio.readframes(12000)
                    self.assertEqual((any(first), any(second)), (name == "Main", name == "Key"))
            midi = (kit / "Notes.mid").read_bytes()
            self.assertEqual(struct.unpack(">4sIHHH4sI", midi[:22]), (b"MThd", 6, 0, 1, 480, b"MTrk", len(midi) - 22))
            self.assertEqual(midi.count(b"\x83\x60\x80"), 32)
            with (kit / "Results.csv").open(encoding="utf-8") as file:
                rows = list(csv.DictReader(file))
            self.assertEqual(len(rows), 2 * len(aax.PRODUCTS))
            self.assertTrue(all(row["Recall"] == "" and row["ID to automate"] and row["Notes"] == "" for row in rows))
