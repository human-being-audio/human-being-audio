"""Build the control surface resource for JUCE's registered AAX layouts."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from xml.etree import ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import catalog


# JUCE 9's AAXClientExtensions encodes native/AudioSuite then input/output
# channel sets. Compare these with the actual registered IDs during validation.
def layouts(slug: str, synth: bool) -> tuple[str, ...]:
    if not synth:
        return ("jcbb", "jcbc", "jccc", "jybb", "jybc", "jycc")
    if slug in ("tract-form", "kick-stencil"):
        return ("jcbb", "jcbc", "jccb", "jccc")
    # Neither takes a mono main with its separate outputs on, so JUCE registers only the stereo layout.
    if slug in ("cutline", "kindred"):
        return ("jcac",)
    return ("jcab", "jcac")


def controls(slug: str) -> list[str]:
    path = catalog.ROOT / "products" / slug / "docs" / "parameters.json"
    rows = json.loads(path.read_text(encoding="utf-8"))["parameters"]
    # JUCE substitutes the AAX master bypass ID for a processor's own bypass.
    ids = ["MasterBypassID" if row["id"] == "bypass" else str(row["id"]) for row in rows if row["automatable"]]
    # Matrix assignments live with the instance. The processor appends their eight host controls.
    if slug != "afterbar":
        ids.extend(f"routeDepth{i}" for i in range(1, 9))
    # Without an explicit bypass JUCE adds its own automatable one.
    if not any(row["id"] == "bypass" for row in rows):
        ids.append("MasterBypassID")
    if not ids or len(set(ids)) != len(ids):
        raise ValueError(f"{slug} needs distinct automatable control IDs")
    return ids


def resource(slug: str, synth: bool) -> bytes:
    studio = catalog.studio()
    product = studio["products"][slug]
    root = ET.Element("PageTables", vers="1.0.0.48")
    tables = ET.SubElement(root, "PageTableLayouts")
    for layout in layouts(slug, synth):
        plugin = ET.SubElement(
            tables, "Plugin", manID=studio["aaxManufacturerCode"], prodID=product["pluginCode"], plugID=layout
        )
        ET.SubElement(plugin, "Desc").text = product["name"]
        ET.SubElement(plugin, "Layout").text = "Controls"
    group = ET.SubElement(tables, "PTLayout", name="Controls")
    ids = controls(slug)
    for kind, sizes in (("PgTL", (1, 5, 6, 8, 16)), ("HgTL", (8,)), ("MkTL", (8,)), ("PcTL", (16,))):
        for size in sizes:
            table = ET.SubElement(group, "PageTable", type=kind, pgsz=str(size))
            for start in range(0, len(ids), size):
                page = ET.SubElement(table, "Page", num=str(start // size + 1))
                for control in ids[start : start + size]:
                    ET.SubElement(page, "ID").text = control
    ET.indent(root)
    return bytes(ET.tostring(root, encoding="utf-8", xml_declaration=True))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("slug", choices=catalog.products())
    parser.add_argument("output", type=Path)
    parser.add_argument("--synth", action="store_true")
    args = parser.parse_args()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(resource(args.slug, args.synth))
