"""Read back the actual files a musician copies into the Live User Library."""

import gzip
import json
import re
import tempfile
import unittest
import uuid
import xml.etree.ElementTree as ET
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
from urllib.parse import quote

import aax_pages
import live_layouts as live

from release import PRODUCTS, ROOT, instrument
from verify_product import class_ids


class LiveLayouts(unittest.TestCase):
    def test_default_and_rack_use_the_same_automatable_parameters(self):
        devices = set()
        with tempfile.TemporaryDirectory() as folder:
            for slug, product in PRODUCTS.items():
                with self.subTest(slug=slug):
                    files = live.build(Path(folder), slug)
                    if slug == "afterbar":
                        self.assertEqual(files, [])
                        continue
                    default, rack = files
                    self.assertEqual(default.name, "Default.appc")
                    self.assertEqual(rack.name, product["name"] + ".adg")
                    layout = json.loads(default.read_text(encoding="utf-8"))
                    cid = uuid.UUID(hex=class_ids(slug)[0])
                    kind = "instr" if instrument(slug) else "audiofx"
                    name = quote(product["name"], safe="")
                    self.assertEqual(layout["device-id"], f"device:vst3:{kind}:{cid}?n={name}")
                    self.assertNotIn(cid, devices)
                    devices.add(cid)
                    controls = layout["groups"][0]["parameters"]
                    table = ROOT / "products" / slug / "docs" / "parameters.json"
                    rows = json.loads(table.read_text(encoding="utf-8"))["parameters"]
                    available = {live.parameter_id(r["id"]): r["name"] for r in rows if r["automatable"]}
                    ids = [row["id"] for row in controls]
                    self.assertEqual(len(set(ids)), 64)
                    self.assertEqual(len(ids), 64)
                    self.assertEqual(ids[:8], list(map(live.parameter_id, live.MACROS)))
                    self.assertIn("length", controls[8]["name"].lower())
                    self.assertIn("phase", controls[9]["name"].lower())
                    for i, row in enumerate(controls):
                        self.assertEqual(available[row["id"]], row["name"])
                        self.assertEqual((row["x-slot"], row["y-slot"]), divmod(i, 4))
                    xml = ET.fromstring(gzip.decompress(rack.read_bytes()))
                    self.assertFalse(any(node.get("Value") for node in xml.iter("Path")))
                    branch = "Instrument" if instrument(slug) else "AudioEffect"
                    plugin = live.required(xml, f".//{branch}BranchPreset//Vst3Preset")
                    self.assertFalse(live.required(plugin, "ProcessorState").text)
                    fields = live.required(plugin, "Uid")
                    self.assertEqual(
                        b"".join(int(f.attrib["Value"]).to_bytes(4, "big", signed=True) for f in fields), cid.bytes
                    )
                    settings = live.required(plugin, "ParameterSettings")
                    self.assertEqual([int(live.required(p, "ParameterId").attrib["Value"]) for p in settings], ids)
                    for i, row in enumerate(settings):
                        mapped = int(live.required(row, "MacroControlIndex").attrib["Value"])
                        self.assertEqual(mapped, i if i < 8 else -1)
                        if i < 8:
                            span = live.required(row, "MidiControllerRange/MidiControllerRange")
                            self.assertEqual([f.get("Value") for f in span], ["0", "1"])

    def test_musical_controls_and_route_slots_have_distinct_host_ids_and_names(self):
        for slug in PRODUCTS:
            if slug == "afterbar":
                continue
            with self.subTest(slug=slug):
                table = ROOT / "products" / slug / "docs" / "parameters.json"
                rows = json.loads(table.read_text(encoding="utf-8"))["parameters"]
                keys = [row["id"] for row in rows]
                names = [row["name"] for row in rows]
                for i in range(1, 9):
                    keys.append(f"routeDepth{i}")
                    names.append(f"Route Depth {i}")
                self.assertEqual(len(set(map(live.parameter_id, keys))), len(keys))
                self.assertEqual(len(set(names)), len(names))
                pages = aax_pages.controls(slug)
                self.assertEqual([key for key in pages if key.startswith("routeDepth")], keys[-8:])
                for row in rows:
                    key = row["id"]
                    lane = re.fullmatch(r"(?:mod[0-9]+|motion[0-9]+|lfo[0-9]*)([A-Z].*)", key)
                    if not lane:
                        continue
                    self.assertTrue(row["automatable"], key)
                    if lane[1] in ("Rate", "Hz", "Length"):
                        suffix = "Rate (Hz)" if row.get("unit") == "Hz" else "Length"
                        self.assertTrue(row["name"].endswith(suffix), row["name"])

    def test_every_automation_exclusion_has_a_reason(self):
        guide = (ROOT / "docs" / "Host-Automation.md").read_text(encoding="utf-8")
        reasons = guide.split("| Excluded keys | Reason |", 1)[1]
        documented = set(re.findall(r"`([a-zA-Z0-9]+)`", reasons))
        excluded = set()
        for slug in PRODUCTS:
            table = ROOT / "products" / slug / "docs" / "parameters.json"
            rows = json.loads(table.read_text(encoding="utf-8"))["parameters"]
            excluded.update(r["id"] for r in rows if not r["automatable"])
        self.assertEqual(excluded, documented, "Explain every setup-only control in docs/Host-Automation.md")

    def test_timeslip_exposes_all_three_splice_gestures_in_the_live_banks(self):
        ids = [row["id"] for row in live.controls("timeslip")]
        for bank, keys in (
            (3, "slot spliceSlot padScan spliceCenter spliceAmount spliceGate mix outputGain"),
            (5, "spliceWidth spliceEdge spliceOffset spliceSpread timeDepth gateDepth stereoSlip transientKeep"),
            (6, "traceHead traceDelay traceGlide hitLead hitTail bodyShift airEdge airReturn"),
        ):
            with self.subTest(bank=bank):
                self.assertEqual(
                    ids[8 * (bank - 1) : 8 * bank],
                    list(map(live.parameter_id, keys.split())),
                    "Keep the Splice controls in banks 3 and 5 and the tape readers together in bank 6",
                )

    def test_pilot_layout_and_non_destructive_install(self):
        for slug in ("nitride", "diptych", "kindred"):
            with self.subTest(slug=slug), tempfile.TemporaryDirectory() as folder:
                root = Path(folder)
                self.assertEqual(
                    [r["id"] for r in live.controls(slug)[8:16]], list(map(live.parameter_id, live.MOTION))
                )
                default, rack = live.build(root, slug)
                self.assertEqual(live.build(root, slug), [])
                default.write_bytes(b"custom")
                rack.write_bytes(b"my rack")
                with redirect_stdout(StringIO()):
                    self.assertEqual(live.build(root, slug), [])
                self.assertEqual(default.read_bytes(), b"custom")
                self.assertEqual(rack.read_bytes(), b"my rack")
