"""Build optional Ableton Live 12 VST3 default configurations and one-chain performance Racks."""

from __future__ import annotations

import argparse
import gzip
import json
import uuid
import xml.etree.ElementTree as ET
from pathlib import Path
from urllib.parse import quote

from release import PRODUCTS, ROOT, instrument
from verify_product import class_ids

MACROS = [f"macro{i}" for i in range(1, 9)]
MOTION = [f"mod{i}{field}" for i in (1, 2) for field in ("Rate", "Phase", "Depth", "Speed")]
OTHER_CLOCKS = {
    "cutline": [f"motion{i}{field}" for i in (1, 2) for field in ("Length", "Phase", "Depth", "Speed")],
    "hba-2x9": [f"lfo{i}{field}" for i in (1, 2) for field in ("Length", "Phase", "Amt", "Speed")],
    "kick-stencil": "lfoRate lfoPhase lfoDepth lfoHz lfoMode lfoShape env1Depth env2Depth".split(),
    "strike-body": "lfoRate lfoPhase lfoHz lfoMode lfoShape env1Time env2Time dynamics".split(),
}
# Bank three ends in the mix and output where available. Start with the most useful performance controls.
SIGNATURE = {
    "nitride": "filt1Cutoff filt1Res oscAPos oscAWarp oscALevel oscBLevel unisonDetune",
    "diptych": "f1Cutoff f1Res f1Drive f2Cutoff f2Res f2Drive",
    "kindred": "pad1Level pad1Tune pad1Speed pad1Start pad1End pad1Loop swing",
    "backplane": "perfX perfY splitLowHz splitHighHz splitFocus splitMode",
    "cutline": "density swing dynamics velocity gateLen busCutoff busResonance busDrive",
    "livecut-redux": "procedure grid gate stutter filterCutoff filterQ",
    "timeslip": "slot spliceSlot padScan spliceCenter spliceAmount spliceGate",
    "torus-glide": "padX padY timbre filterHz filterRes drive space",
}
OUTPUTS = ("mix", "outputGain", "outputDb", "output", "level")


def parameter_id(key: str) -> int:
    """JUCE VST3 positive parameter IDs (String::hashCode for the studio's ASCII keys)."""
    value = 0
    for char in key.encode("ascii"):
        value = (31 * value + char) & 0x7FFFFFFF
    return value


def controls(slug: str) -> list[dict]:
    path = ROOT / "products" / slug / "docs" / "parameters.json"
    rows = json.loads(path.read_text(encoding="utf-8"))["parameters"]
    table = {row["id"]: row for row in rows if row["automatable"]}
    if slug == "afterbar":
        return []  # Audition is a utility switch. There is no performance bank or matrix.
    featured = [key for key, row in table.items() if row.get("featured")]
    first = MACROS + OTHER_CLOCKS.get(slug, MOTION)
    outputs = [key for key in OUTPUTS if key in table]
    signature = SIGNATURE.get(slug, "").split() or [k for k in featured if k not in first + outputs][: 8 - len(outputs)]
    front = first + signature + outputs
    if len(set(front)) != 24 or len(front) != 24:
        raise ValueError(f"{slug} needs three complete, distinct opening banks: {front}")
    # Leave room to Configure more parameters. Preserve complete banks including the free clocks.
    clocks = [f"mod{i}{field}" for i in (1, 2) for field in ("Mode", "Hz", "Swing", "Shape")]
    if slug == "hba-2x9":
        clocks = [f"lfo{i}{field}" for i in (1, 2) for field in ("Mode", "Rate", "Swing", "Shape")]
    if slug == "cutline":
        clocks = [f"motion{i}{field}" for i in (1, 2) for field in ("Feel", "Swing", "Shape", "Send")]
    if slug == "timeslip":
        window = "spliceWidth spliceEdge spliceOffset spliceSpread timeDepth gateDepth stereoSlip transientKeep"
        readers = "traceHead traceDelay traceGlide hitLead hitTail bodyShift airEdge airReturn"
        featured = window.split() + readers.split() + featured
    keys = list(dict.fromkeys(front + [k for k in clocks if k in table] + featured + list(table)))[:64]
    return [
        {"name": table[key]["name"], "id": parameter_id(key), "x-slot": i // 4, "y-slot": i % 4}
        for i, key in enumerate(keys)
    ]


def configuration(slug: str, parameters: list[dict]) -> dict:
    name = quote(PRODUCTS[slug]["name"], safe="")
    kind = "instr" if instrument(slug) else "audiofx"
    uid = uuid.UUID(hex=class_ids(slug)[0])
    return {
        "id": "application/vnd.ableton.plugin-configuration",
        "version": "1.0",
        "device-id": f"device:vst3:{kind}:{uid}?n={name}",
        "mpe-enabled": False,
        "mpe-settings": {"zone-type": 0, "first-note-channel": 1, "last-note-channel": 15},
        "groups": [{"name": "Default", "parameters": parameters}],
    }


def required(root: ET.Element, path: str) -> ET.Element:
    node = root.find(path)
    if node is None:
        raise ValueError(f"Live Rack template needs {path}")
    return node


def rack(slug: str, parameters: list[dict]) -> bytes:
    # An empty Rack saved in Live 12.4.17. No preset, files or machine paths. The plug-in supplies its
    # own initial state, so selecting a new sound keeps the Rack's eight generic knob assignments.
    root = ET.parse(Path(__file__).with_name("live-rack.xml")).getroot()
    branch = required(root, ".//InstrumentBranchPreset")
    if not instrument(slug):
        device = required(root, ".//InstrumentGroupDevice")
        device.tag = "AudioEffectGroupDevice"
        required(root, ".//DeviceId").set("Name", device.tag)
        for field in ("ChainSelectorFilterMidiCtrl", "RangeTypeIndex", "ShowsZonesInsteadOfNoteNames"):
            device.remove(required(device, field))
        branch.tag = "AudioEffectBranchPreset"
        branch.remove(required(branch, "ZoneSettings"))
        required(branch, ".//DeviceType").set("Value", "2")
    required(branch, "Name").set("Value", PRODUCTS[slug]["name"])
    plugin = required(branch, ".//Vst3Preset")
    cid = bytes.fromhex(class_ids(slug)[0])
    uid = required(plugin, "Uid")
    if len(uid) != 4:
        raise ValueError("VST3 needs four 32-bit identity fields")
    for i, field in enumerate(uid):
        field.set("Value", str(int.from_bytes(cid[i * 4 : i * 4 + 4], "big", signed=True)))
    settings = required(plugin, "ParameterSettings")
    for i, control in enumerate(parameters):
        row = ET.SubElement(settings, "PluginParameterSettings", Id=str(i))
        for key, value in (
            ("Index", i),
            ("VisualIndex", i),
            ("ParameterId", control["id"]),
            ("Type", "PluginFloatParameter"),
            ("MacroControlIndex", i if i < 8 else -1),
        ):
            ET.SubElement(row, key, Value=str(value))
        ranges = ET.SubElement(row, "MidiControllerRange")
        if i < 8:
            mapping = ET.SubElement(ranges, "MidiControllerRange", Id="0")
            ET.SubElement(mapping, "Min", Value="0")
            ET.SubElement(mapping, "Max", Value="1")
        ET.SubElement(row, "LomId", Value="0")
    ET.indent(root, space="\t")
    return gzip.compress(bytes(ET.tostring(root, encoding="utf-8", xml_declaration=True)), mtime=0)


def build(output: Path, slug: str) -> list[Path]:
    parameters = controls(slug)
    if not parameters:
        return []
    name = PRODUCTS[slug]["name"]
    default = output / "Defaults" / "Plug-In Configurations" / "VST3s" / "Human Being Audio" / name / "Default.appc"
    category = "Instruments/Instrument Rack" if instrument(slug) else "Audio Effects/Audio Effect Rack"
    preset = output / "Presets" / category / "Human Being Audio" / f"{name}.adg"
    written = []
    for file, data in (
        (default, json.dumps(configuration(slug, parameters), indent=4, ensure_ascii=False).encode("utf-8")),
        (preset, rack(slug, parameters)),
    ):
        file.parent.mkdir(parents=True, exist_ok=True)
        try:
            with file.open("xb") as stream:
                stream.write(data)
            written.append(file)
        except FileExistsError:
            if file.read_bytes() != data:
                print(f"Kept existing {file}")
    return written


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="staging directory or Live User Library (existing files are kept)")
    parser.add_argument("products", nargs="*", help="catalogue slugs, default all")
    args = parser.parse_args()
    files = [p for slug in args.products or PRODUCTS for p in build(args.output, slug)]
    print(f"Wrote {len(files)} files")
