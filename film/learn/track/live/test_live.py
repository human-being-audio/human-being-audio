# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
import gzip
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

import blind_corner as live


def trial():
    parts = {
        "kick": ("kick-stencil", "01-neuro-core-52", 36),
        "snare": ("strike-body", "03 Liquid Rim Snare", 38),
        "sub": ("tract-form", "warm-analog-sub", 29),
        "reese": ("subprint", "13-velvet-analog-reese", 41),
        "keys": ("hba-2x9", "53-sine-fold-keys", 65),
    }
    tracks: dict[str, dict[str, object]] = {
        stem: {
            "product": product,
            "preset": preset,
            "notes": [[i * 4 + (1 if stem == "snare" else 0), 0.5, pitch, 90] for i in range(128)],
            "gain": 0.1,
        }
        for stem, (product, preset, pitch) in parts.items()
    }
    effects = {
        name: {"preset": preset}
        for name, preset in [
            ("sendust", "berlin-chord-echo"),
            ("lumenverb", "breathing-vault"),
            ("peak-mantle", "master-transparent-ceiling"),
        ]
    }
    tracks["reese"]["lanes"] = {"macro1": [[0, 0.2], [8, 0.6]], "macro2": [[0, 0.9], [16, 0.1]]}
    tracks["kick"]["changes"] = {"tuneHz": 49.0}
    return {"throws": [8, 28], "tracks": tracks, "effects": effects, "bpm": 1200 / 7, "bars": 128}


def _req(el: ET.Element | None) -> ET.Element:
    assert el is not None
    return el


def _attr(el: ET.Element | None, name: str) -> str:
    val = _req(el).get(name)
    assert val is not None
    return val


class Ableton(unittest.TestCase):
    def test_published_set_uses_current_product_names(self):
        from zipfile import ZipFile

        with ZipFile(live.ROOT / "web/public/learn/blind-corner/session.zip") as session:
            project = "Blind Corner Project/"
            raw = session.read(project + "Blind Corner - From Scratch.als")
            guide = session.read(project + "From Scratch.txt").decode()
        root = ET.fromstring(gzip.decompress(raw))
        expected = {live.CATALOG[s]["name"] for s in live.SNAPSHOTS}
        actual = set()
        for device in root.iter("PluginDevice"):
            name = _attr(device.find("PluginDesc/Vst3PluginInfo/Name"), "Value")
            actual.add(name)
            self.assertTrue(_attr(device.find("Annotation"), "Value").startswith(name + "  /  "))
            self.assertIn(name, guide)
        self.assertEqual(actual, expected, "Regenerate session.zip after renaming the plug-ins")
        for track in root.iter("ReturnTrack"):
            effect = _attr(track.find(".//Vst3PluginInfo/Name"), "Value")
            for key in ("EffectiveName", "UserName"):
                self.assertEqual(_attr(track.find("Name/" + key), "Value"), effect)
        live.validate(root)

    def test_midi_project(self):
        live.OUT.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=live.OUT) as folder:
            path = live.write_set(trial(), Path(folder))
            raw = gzip.decompress(path.read_bytes())
            self.assertNotIn(b"/Users/", raw)
            root = ET.fromstring(raw)
            self.assertEqual(len(root.findall(".//MidiTrack")), 5)
            self.assertEqual(len(root.findall(".//PluginDevice")), 8)
            self.assertEqual(len(root.findall("LiveSet/Tracks//MidiNoteEvent")), 640)
            self.assertEqual(len(root.findall(".//Locator")), 10)
            self.assertEqual(len(root.findall(".//AudioClip")), 0)
            self.assertEqual(len(root.findall("LiveSet/Tracks//MidiClip")), 50)
            self.assertEqual(_attr(root.find("LiveSet/Transport/LoopLength"), "Value"), "512")
            live.validate(root)
            self.assertEqual(len(root.findall("LiveSet/Tracks//AutomationEnvelope")), 6)
            self.assertEqual(len(root.findall(".//PluginFloatParameter")), 2)
            state = live.processor(root.find(".//PluginDevice"))
            self.assertEqual(state.tag, "Kick Stencil")
            self.assertEqual(float(state.find("PARAM[@id='tuneHz']").get("value")), 49.0)
            sub = live.processor(root.findall("LiveSet/Tracks/MidiTrack")[2].find(".//PluginDevice"))
            self.assertEqual(sub.tag, "TractForm4")
            self.assertEqual(sub.get("TractForm4PresetName"), "Black Satin")
            self.assertEqual(float(sub.find("PARAM[@id='ampRelease']").get("value")), 48)
            self.assertAlmostEqual(float(sub.find("PARAM[@id='subLevel']").get("value")), 0.8)
            reese = root.findall("LiveSet/Tracks/MidiTrack")[3]
            for i in range(2):
                band = _req(reese.find(f".//Eq8/Bands.{i}/ParameterA"))
                self.assertEqual(_attr(band.find("Freq/Manual"), "Value"), "125")
                self.assertEqual(_attr(band.find("IsOn/Manual"), "Value"), "true")
            live.check_notes(root, trial())
            _req(root.find("LiveSet/Tracks//MidiNoteEvent")).set("Duration", "0.1")
            with self.assertRaisesRegex(ValueError, "MIDI notes"):
                live.check_notes(root, trial())
            target = _req(root.find("LiveSet/Tracks//PointeeId"))
            target.set("Value", "-42")
            with self.assertRaisesRegex(ValueError, "Missing automation target"):
                live.validate(root)
            target.set("Value", _attr(root.find(".//AutomationTarget"), "Id"))
            _req(root.find(".//Pointee")).set("Id", _attr(target, "Value"))
            with self.assertRaisesRegex(ValueError, "pointee"):
                live.validate(root)

    def test_malformed_control_and_transient(self):
        with self.assertRaisesRegex(ValueError, "order"):
            live.automate(None, "9", [[2, 0.5], [1, 0.1]])
        with self.assertRaisesRegex(ValueError, "range"):
            live.automate(None, "9", [[0, 2]])
        with self.assertRaisesRegex(ValueError, "boundary"):
            bad = trial()
            bad["tracks"]["kick"]["notes"][0][1] = 70
            live.OUT.mkdir(parents=True, exist_ok=True)
            with tempfile.TemporaryDirectory(dir=live.OUT) as temp:
                live.write_set(bad, Path(temp))

    def test_stems(self):
        import wave

        live.OUT.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=live.OUT) as temp:
            folder = Path(temp)
            stems = folder / "stems"
            stems.mkdir()
            for key in live.STEMS:
                with wave.open(str(stems / f"{key}.wav"), "wb") as output:
                    output.setparams((2, 3, 48000, 0, "NONE", ""))
                    output.writeframes(bytes(256 * 6))
            with self.assertRaisesRegex(ValueError, "frames"):
                live.write_stems(trial(), folder, stems)
            from unittest.mock import patch

            with patch.object(live, "FRAMES", 256):
                dry, wet = live.write_stems(trial(), folder, stems)
            root = live.als.load_als(dry)
            self.assertEqual(len(root.findall(".//AudioTrack")), 8)
            self.assertEqual(len(root.findall(".//AudioClip")), 8)
            self.assertEqual(len(root.findall(".//MidiTrack")), 0)
            self.assertEqual(len(root.findall(".//PluginDevice")), 0)
            self.assertEqual(len(root.findall(".//ReturnTrack")), 0)
            self.assertEqual(len(live.als.load_als(wet).findall(".//PluginDevice")), 1)
            for clip in root.iter("AudioClip"):
                self.assertEqual(clip.find("IsWarped").get("Value"), "false")
                self.assertEqual(clip.find("CurrentEnd").get("Value"), "512")
                self.assertEqual(clip.find("SampleVolume").get("Value"), "1")
                for ref in clip.iter("FileRef"):
                    self.assertEqual(ref.find("Path").get("Value"), "")
                    self.assertTrue((folder / ref.find("RelativePath").get("Value")).is_file())
            reference = folder / "premaster.wav"
            reference.write_bytes((stems / "kick.wav").read_bytes())
            live.check_sum(dry, reference)
            with patch.object(live, "DROP_START", 64), patch.object(live, "DROP_FRAMES", 128):
                drop = live.write_drop(dry, folder / "Drop Project")
                subset = live.als.load_als(drop)
                live.check_sum(drop, reference, 64, 128)
                self.assertEqual(len(subset.findall(".//AudioClip")), 8)
                self.assertFalse(subset.findall(".//PluginDevice"))
                self.assertEqual(subset.find("LiveSet/Transport/LoopLength").get("Value"), "32")
                for clip in subset.iter("AudioClip"):
                    self.assertEqual(clip.find("CurrentEnd").get("Value"), "32")
                    self.assertEqual(clip.find("SampleRef/DefaultDuration").get("Value"), "128")
                    for relative in clip.iter("RelativePath"):
                        self.assertTrue(relative.get("Value").endswith(".flac"))
            damaged = bytearray(reference.read_bytes())
            damaged[-1] = 127
            reference.write_bytes(damaged)
            with self.assertRaisesRegex(ValueError, "premaster"):
                live.check_sum(dry, reference)
            root.find(".//FileRef/Path").set("Value", "/private/studio/kick.wav")
            with self.assertRaisesRegex(ValueError, "Absolute"):
                live.validate(root)
            files = [dry, wet, *(folder / "Samples/Imported").glob("*.wav")]
            live.archive(folder, files, folder / "listen.zip")
            from zipfile import ZipFile

            with ZipFile(folder / "listen.zip") as zipped:
                self.assertEqual(len(zipped.namelist()), 11)
                self.assertIsNone(zipped.testzip())
                self.assertTrue(all(name.startswith(folder.name + "/") for name in zipped.namelist()))


if __name__ == "__main__":
    unittest.main()
