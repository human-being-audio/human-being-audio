# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
import gzip
import unittest
import xml.etree.ElementTree as ET
from zipfile import ZipFile

import blind_corner as live
import renew

PROJECT = "Blind Corner Project/"


def _value(element: ET.Element | None) -> str:
    assert element is not None
    value = element.get("Value")
    assert value is not None
    return value


class PublishedSet(unittest.TestCase):
    def setUp(self):
        with ZipFile(renew.PUBLISHED) as session:
            self.root = ET.fromstring(gzip.decompress(session.read(PROJECT + "Blind Corner - From Scratch.als")))
            self.guide = session.read(PROJECT + "From Scratch.txt").decode()

    def test_it_names_the_plug_ins_as_they_are_today(self):
        names = {live.CATALOG[slug]["name"] for slug in live.SNAPSHOTS}
        devices = list(self.root.iter("PluginDevice"))
        actual = {_value(device.find("PluginDesc/Vst3PluginInfo/Name")) for device in devices}
        self.assertEqual(actual, names)
        for device in devices:
            name = _value(device.find("PluginDesc/Vst3PluginInfo/Name"))
            self.assertTrue(_value(device.find("Annotation")).startswith(name + "  /  "))
            self.assertIn(name, self.guide)
        for track in self.root.iter("ReturnTrack"):
            effect = _value(track.find(".//Vst3PluginInfo/Name"))
            for key in ("EffectiveName", "UserName"):
                self.assertEqual(_value(track.find("Name/" + key)), effect)

    def test_live_finds_each_plug_in_and_each_plug_in_its_settings(self):
        try:
            live.validate(self.root)
        except ValueError as error:
            self.fail(f"{error}. After a plug-in is renamed, run learn/track/live/renew.py from film/")
        roots = {profile["root"] for slug, profile in live.als.PROFILES["products"].items() if slug in live.SNAPSHOTS}
        self.assertEqual({live.processor(device).tag for device in self.root.iter("PluginDevice")}, roots)

    def test_renewing_changes_the_names_a_plug_in_gives_its_state_and_no_value(self):
        state = b'<?xml version="1.0"?> <Valence ValenceMatrix="a Valence b"><ValenceCurves x="</Valence"/></Valence>'
        blob = b"VC2!" + len(state).to_bytes(4, "little") + state + b"private Valence"
        renewed = renew.renew_state(blob, {"Valence": "hba-2x9"})
        assert renewed is not None
        after = b'<?xml version="1.0"?> <HBA2X9 HBA2X9Matrix="a Valence b"><HBA2X9Curves x="</Valence"/></HBA2X9>'
        self.assertEqual(renewed[0], b"VC2!" + len(after).to_bytes(4, "little") + after + b"private Valence")
        self.assertIsNone(renew.renew_state(renewed[0], renew.former_roots()))


if __name__ == "__main__":
    unittest.main()
