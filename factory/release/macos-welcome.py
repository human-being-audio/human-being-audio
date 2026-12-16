"""Add the studio welcome panel to an installer's distribution.xml.

macos-welcome.py DIRECTORY PRODUCT            a product's distribution (macos.sh)
macos-welcome.py DIRECTORY --bundle MANIFEST  the All Plugins distribution (macos-bundle.sh)
"""

import json
import shutil
import sys
import xml.etree.ElementTree as ET
from html import escape
from pathlib import Path

from release import ROOT, STUDIO, installs, plugins, product


def welcome(directory, title, heading, details, paragraphs):
    publisher = escape(STUDIO["publisher"])
    resources = directory / "resources"
    resources.mkdir()
    shutil.copyfile(ROOT / "design/studio/welcome.png", resources / "welcome.png")
    body = "\n".join(f"<p>{escape(paragraph)}</p>" for paragraph in paragraphs)
    (resources / "welcome.html").write_text(
        f"""<!doctype html><html lang="en"><meta charset="utf-8">
<style>body {{font: 13px -apple-system, sans-serif}} header {{font-weight:600}} h2 {{font-size:24px;margin:6px 0}}</style>
<header>{publisher}</header><h2>{escape(heading)}</h2><p>{escape(details)}</p>
{body}
<p><a href="{STUDIO["website"]}">{publisher}</a></p></html>""",
        encoding="utf-8",
    )
    file = directory / "distribution.xml"
    xml = ET.parse(file)
    root = xml.getroot()
    ET.SubElement(root, "title").text = title
    ET.SubElement(root, "welcome", {"file": "welcome.html", "mime-type": "text/html"})
    for element in ("background", "background-darkAqua"):
        ET.SubElement(
            root,
            element,
            {"file": "welcome.png", "mime-type": "image/png", "alignment": "bottomleft", "scaling": "none"},
        )
    xml.write(file, encoding="utf-8", xml_declaration=True)


def main(argv):
    directory = Path(argv[1])
    if argv[2] == "--bundle":
        bundle = json.loads(Path(argv[3]).read_text())
        products = bundle["products"]
        licenses = " · ".join(sorted({item["license"] for item in products}))
        welcome(
            directory,
            f"{bundle['name']} · {STUDIO['publisher']}",
            bundle["name"],
            f"Version {bundle['version']} · {len(products)} plug-ins · {licenses}",
            [
                (
                    "Choose the plug-ins and formats to install on the Installation Type screen. Expand any plug-in "
                    "to pick its formats. Close your audio host before installing."
                ),
                " · ".join(f"{item['name']} {item['version']}" for item in products),
                "The plug-ins go into the system Audio Plug-Ins folder and the apps go into Applications.",
            ],
        )
        return
    item = product(argv[2])
    welcome(
        directory,
        f"{item['name']} · {STUDIO['publisher']}",
        item["name"],
        f"Version {item['version']} · {item['license']}",
        [
            "Install "
            + installs(plugins(item)[0], "macos")
            + ". Click Customize on the Installation Type screen to choose formats. Close your audio host before installing.",
            "The plug-ins go into the system Audio Plug-Ins folder and the app goes into Applications.",
        ],
    )


if __name__ == "__main__":
    main(sys.argv)
