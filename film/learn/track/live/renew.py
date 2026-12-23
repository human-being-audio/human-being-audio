# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Give the published Live set the plug-ins' present names and identities, keeping every note and setting.

renew.py [session.zip] rewrites the archive in place. A renamed plug-in saves the same state under its own new name, so
this needs none of the studio media that blind_corner.py builds the set from.
"""

import gzip
import re
import sys
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

import blind_corner as live

PUBLISHED = live.ROOT / "web/public/learn/blind-corner/session.zip"


def former_roots():
    """The root of a renamed plug-in's saved state under each name it had, with the product's slug."""
    return {
        re.sub(r"\W", "", old["name"]): slug
        for slug in live.SNAPSHOTS
        for old in live.restore.renamed().get(slug, [])
    }


def renew_state(blob, former):
    """The saved state under the plug-in's present name, and its product's slug, or None where nothing changes."""
    end = 8 + int.from_bytes(blob[4:8], "little")
    state = blob[8:end]
    old = live.state_root(state)
    if old not in former:
        return None
    new = live.als.PROFILES["products"][former[old]]["root"]
    # A plug-in puts its name before its own tags and attributes. A quoted value is the player's, so it stays.
    names = re.compile(rf'"[^"]*"|(?<=[</\s]){old}'.encode())
    state = names.sub(lambda found: found[0] if found[0].startswith(b'"') else new.encode(), state)
    return blob[:4] + len(state).to_bytes(4, "little") + state + blob[end:], former[old]


def renew(root):
    former = former_roots()
    for info in root.iter("Vst3PluginInfo"):
        # A device holds its identity twice: itself, and the preset it was saved with.
        states = list(info.iter("ProcessorState"))
        renewed = [renew_state(bytes.fromhex(state.text), former) for state in states]
        if None in renewed:
            continue
        for state, (blob, slug) in zip(states, renewed, strict=True):
            state.text = live.als.state_text(blob)
        live.setv(info, "Name", live.CATALOG[slug]["name"])
        for uid in info.iter("Uid"):
            for field, word in zip(uid, live.als.PROFILES["products"][slug]["cid"].split("-"), strict=True):
                field.set("Value", str(live.als.signed32(word)))


def main(path=PUBLISHED):
    with zipfile.ZipFile(path) as published:
        entries = [(entry, published.read(entry)) for entry in published.infolist()]
    with zipfile.ZipFile(path, "w") as out:
        for entry, data in entries:
            if entry.filename.endswith(".als"):
                root = ET.fromstring(gzip.decompress(data))
                renew(root)
                live.validate(root)
                data = live.packed(root)
            out.writestr(entry, data)


if __name__ == "__main__":
    main(*map(Path, sys.argv[1:]))
