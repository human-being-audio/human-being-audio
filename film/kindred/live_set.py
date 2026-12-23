#!/usr/bin/env python3
"""Write an Ableton Live 12 set holding Kindred, from a JSON spec. Live's own default set supplies the tracks.

The device is cloned from a Live-saved set that holds any studio VST3 instrument (DONOR), with Kindred's class ID and
a session of our own. Usage: live_set.py <spec.json> <out.als>
"""

import copy
import gzip
import json
import os
import re
import sys
import wave
import xml.etree.ElementTree as ET
from pathlib import Path

TEMPLATE = "/Applications/Ableton Live 12 Suite.app/Contents/App-Resources/Builtin/Templates/DefaultLiveSet.als"
DONOR = os.environ.get("KD_DONOR_SET", str(Path.home() / "Music/Parallax Bloom Project/Production/Pulse.als"))
# A lesson of Live's own: the one bundled set with an audio clip in its arrangement.
AUDIO = "/Applications/Ableton Live 12 Suite.app/Contents/App-Resources/Core Library/Lessons/Sets/Driver Error Compensation.als"
CID = "ABCDEF019182FAEB48626D754B6E6472"


LIVE_VERSION = dict(MinorVersion="12.0_12402", SchemaChangeCount="5", Creator="Ableton Live 12.4.17")


def load(path):
    return ET.fromstring(gzip.decompress(Path(path).read_bytes()))


def el(tag, *children, **attrs):
    node = ET.Element(tag, {k: str(v) for k, v in attrs.items()})
    node.extend(children)
    return node


def val(tag, value):
    return el(tag, Value=value)


def parameter_id(key):
    h = 0
    for c in key.encode():
        h = (31 * h + c) & 0x7FFFFFFF
    return h


class Ids:
    def __init__(self, live_set):
        self.node = live_set.find("NextPointeeId")
        self.next = int(self.node.get("Value"))

    def new(self):
        self.next += 1
        return str(self.next)

    def renew(self, root):
        for e in root.iter():
            if e.get("Id") is not None and (
                e.tag.endswith("Target") or e.tag.startswith("ControllerTargets") or e.tag == "Pointee"
            ):
                e.set("Id", self.new())


def session_blob(session):
    """JUCE's VST3 state: 'VC2!', the XML's length and the XML."""
    if "blob" in session:  # a state Live saved, played back as it was
        return bytes.fromhex(session["blob"])
    root = ET.Element("Kindred", session.get("attrs", {}))
    for key, value in session.get("params", {}).items():
        root.append(el("PARAM", id=key, value=value))
    for tag, attrs in session.get("children", {}).items():
        root.append(ET.Element(tag, {k: str(v) for k, v in attrs.items()}))
    xml = b'<?xml version="1.0" encoding="UTF-8"?> ' + ET.tostring(root, encoding="utf-8")
    return b"VC2!" + len(xml).to_bytes(4, "little") + xml + b"\0"


def device(donor, track, ids):
    d = copy.deepcopy(
        next(d for d in donor.iter("PluginDevice") if d.find(".//Vst3PluginInfo/DeviceType").get("Value") == "1")
    )
    ids.renew(d)
    info = d.find("PluginDesc/Vst3PluginInfo")
    raw = bytes.fromhex(CID)
    for uid in info.iter("Uid"):
        for i in range(4):
            uid.find(f"Fields.{i}").set("Value", str(int.from_bytes(raw[4 * i : 4 * i + 4], "big", signed=True)))
    info.find("Name").set("Value", "Kindred")
    x, y = track.get("window", [330, 90])
    info.find("WinPosX").set("Value", str(x))
    info.find("WinPosY").set("Value", str(y))
    d.find("UserName").set("Value", track.get("device", ""))
    d.find("Annotation").set("Value", "")
    source = d.find("SourceContext/Value")
    for c in list(source):
        source.remove(c)
    blob = session_blob(track.get("session", {})).hex().upper()
    d.find(".//ProcessorState").text = "\n".join(blob[i : i + 80] for i in range(0, len(blob), 80))
    mpe = "true" if track.get("mpe") else "false"
    d.find("MpeEnabled").set("Value", mpe)
    info.find(".//Vst3Preset/MpeEnabled").set("Value", "1" if track.get("mpe") else "0")
    targets, listed = {}, d.find("ParameterList")
    for n, (key, name, start) in enumerate(track.get("params", [])):
        targets[key] = ids.new()
        listed.append(
            el(
                "PluginFloatParameter",
                val("ParameterName", name),
                val("ParameterId", parameter_id(key)),
                val("VisualIndex", n),
                el(
                    "ParameterValue",
                    val("LomId", 0),
                    val("Manual", start),
                    el("MidiControllerRange", val("Min", 0), val("Max", 1)),
                    el("AutomationTarget", val("LockEnvelope", 0), Id=targets[key]),
                    el("ModulationTarget", val("LockEnvelope", 0), Id=ids.new()),
                ),
                Id=n,
            )
        )
    return d, targets


def midi_clip(proto, spec):
    clip = copy.deepcopy(proto)
    start, length, loop = spec.get("at", 0), spec["beats"], spec.get("loop", spec["beats"])
    clip.set("Time", str(start))
    clip.find("CurrentStart").set("Value", str(start))
    clip.find("CurrentEnd").set("Value", str(start + length))
    for k, v in dict(
        LoopStart=0, LoopEnd=loop, StartRelative=0, OutMarker=loop, HiddenLoopStart=0, HiddenLoopEnd=loop
    ).items():
        clip.find(f"Loop/{k}").set("Value", str(v))
    clip.find("Loop/LoopOn").set("Value", "true" if loop < length or spec.get("looped") else "false")
    clip.find("Name").set("Value", spec.get("name", ""))
    clip.find("Color").set("Value", str(spec.get("color", 13)))
    keys = clip.find("Notes/KeyTracks")
    for c in list(keys):
        keys.remove(c)
    lists = clip.find("Notes/PerNoteEventStore/EventLists")
    for c in list(lists):
        lists.remove(c)
    rows, nid = {}, 0
    for note in spec["notes"]:
        nid += 1
        t, dur, key, vel = note[:4]
        rows.setdefault(key, []).append(
            el("MidiNoteEvent", Time=t, Duration=dur, Velocity=vel, OffVelocity=64, NoteId=nid)
        )
        # Per-note expression: {"-2": pitch bend, "-1": pressure, "74": slide} as [[beat offset, value], ...]
        for cc, points in (note[4] if len(note) > 4 else {}).items():
            events = el("Events", *[el("PerNoteEvent", TimeOffset=o, Value=v) for o, v in points])
            lists.append(el("PerNoteEventList", events, Id=len(lists), NoteId=nid, CC=cc))
    for i, (key, notes) in enumerate(sorted(rows.items())):
        keys.append(el("KeyTrack", el("Notes", *notes), val("MidiKey", key), Id=i))
    clip.find("Notes/NoteIdGenerator/NextId").set("Value", str(nid + 1))
    return clip


def audio_clip(proto, spec, bpm):
    """A whole file at its own speed: unwarped, so its loop is in seconds and its place in beats."""
    clip, file = copy.deepcopy(proto), Path(spec["file"]).expanduser()
    with wave.open(str(file)) as w:
        frames, rate = w.getnframes(), w.getframerate()
    seconds, start = frames / rate, spec.get("at", 0)
    clip.set("Time", str(start))
    clip.find("CurrentStart").set("Value", str(start))
    clip.find("CurrentEnd").set("Value", str(start + seconds * bpm / 60))
    for k, v in dict(LoopStart=0, LoopEnd=seconds, OutMarker=seconds, HiddenLoopStart=0, HiddenLoopEnd=seconds).items():
        clip.find(f"Loop/{k}").set("Value", str(v))
    clip.find("Name").set("Value", spec.get("name", file.stem))
    clip.find("Color").set("Value", str(spec.get("color", 13)))
    ref = clip.find("SampleRef")
    for k, v in dict(
        RelativePathType=0,
        RelativePath="",
        Path=file,
        Type=1,
        LivePackName="",
        LivePackId="",
        OriginalFileSize=file.stat().st_size,
        OriginalCrc=0,
    ).items():
        ref.find(f"FileRef/{k}").set("Value", str(v))
    for k, v in dict(LastModDate=int(file.stat().st_mtime), DefaultDuration=frames, DefaultSampleRate=rate).items():
        ref.find(k).set("Value", str(v))
    return clip


def main():
    spec, out = json.loads(Path(sys.argv[1]).read_text()), Path(sys.argv[2]).expanduser()
    root, donor = load(TEMPLATE), load(DONOR)
    ls = root.find("LiveSet")
    ids, tracks = Ids(ls), ls.find("Tracks")
    protos = {tag: copy.deepcopy(next(t for t in tracks if t.tag == tag)) for tag in ("MidiTrack", "AudioTrack")}
    clip_proto = next(donor.iter("MidiClip"))
    base = max(int(t.get("Id")) for t in tracks) + 100
    for t in [t for t in tracks if t.tag in ("MidiTrack", "AudioTrack")]:
        tracks.remove(t)
    for n, ts in enumerate(spec["tracks"]):
        audio = "file" in (ts.get("clips") or [{}])[0]
        tr = copy.deepcopy(protos["AudioTrack" if audio else "MidiTrack"])
        ids.renew(tr)
        tr.set("Id", str(base + n))
        for f in ("EffectiveName", "UserName"):
            tr.find(f"Name/{f}").set("Value", ts["name"])
        tr.find("Color").set("Value", str(ts.get("color", 13)))
        chain = tr.find("DeviceChain/DeviceChain/Devices")
        for c in list(chain):
            chain.remove(c)
        targets = {}
        if ts.get("kindred", True):
            d, targets = device(donor, ts, ids)
            chain.append(d)
        place = "Sample" if audio else "ClipTimeable"
        events = tr.find(f"DeviceChain/MainSequencer/{place}/ArrangerAutomation/Events")
        for i, c in enumerate(ts.get("clips", [])):
            clip = (
                audio_clip(next(load(AUDIO).iter("AudioClip")), c, spec["bpm"]) if audio else midi_clip(clip_proto, c)
            )
            clip.set("Id", str(i))
            events.append(clip)
        tr.find("DeviceChain/Mixer/Volume/Manual").set("Value", str(ts.get("gain", 1.0)))
        envelopes = tr.find("AutomationEnvelopes/Envelopes")
        for i, (key, points) in enumerate(ts.get("automation", {}).items()):
            line = el("Events", el("FloatEvent", Id=0, Time=-63072000, Value=points[0][1]))
            for j, (t, v) in enumerate(points, 1):
                line.append(el("FloatEvent", Id=j, Time=t, Value=v))
            view = el("AutomationTransformViewState", val("IsTransformPending", "false"), el("TimeAndValueTransforms"))
            envelopes.append(
                el(
                    "AutomationEnvelope",
                    el("EnvelopeTarget", val("PointeeId", targets[key])),
                    el("Automation", line, view),
                    Id=i,
                )
            )
        lanes = tr.find("DeviceChain/AutomationLanes/AutomationLanes")
        for c in list(lanes)[1:]:
            lanes.remove(c)
        lanes[0].find("LaneHeight").set("Value", str(ts.get("height", 68)))
        order = [p[0] for p in ts.get("params", [])]
        for i, key in enumerate(ts.get("lanes", []), 1):
            lanes.append(
                el(
                    "AutomationLane",
                    val("SelectedDevice", 1),
                    val("SelectedEnvelope", order.index(key) + spec.get("laneOffset", 4)),
                    val("IsContentSelectedInDocument", "false"),
                    val("LaneHeight", ts.get("laneHeight", 68)),
                    Id=i,
                )
            )
        tr.find("TrackUnfolded").set("Value", "true" if ts.get("lanes") or ts.get("clips") else "false")
        tracks.insert(n, tr)
    tempo = ls.find("MainTrack/DeviceChain/Mixer/Tempo")
    tempo.find("Manual").set("Value", str(spec["bpm"]))
    target = tempo.find("AutomationTarget").get("Id")
    for env in ls.find("MainTrack").iter("AutomationEnvelope"):
        if env.find("EnvelopeTarget/PointeeId").get("Value") == target:
            for e in env.find("Automation/Events"):
                e.set("Value", str(spec["bpm"]))
    beats = spec["bars"] * 4
    for k, v in dict(
        LoopStart=spec.get("loopStart", 0),
        LoopLength=spec.get("loopBeats", beats),
        LoopOn=str(spec.get("loop", False)).lower(),
        CurrentTime=0,
    ).items():
        ls.find(f"Transport/{k}").set("Value", str(v))
    ls.find("SelectedDocumentViewInMainWindow").set("Value", "0")
    ls.find("ViewStateMainWindowDeviceDetailOpen").set("Value", "true")
    ls.find("ViewStateMainWindowClipDetailOpen").set("Value", "false")
    ls.find("TimeSelection/AnchorTime").set("Value", "0")
    ls.find("TimeSelection/OtherTime").set("Value", str(beats))
    ls.find("AutomationMode").set("Value", "true" if any(t.get("lanes") for t in spec["tracks"]) else "false")
    ids.node.set("Value", str(ids.next + 1))
    root.attrib.update(LIVE_VERSION)  # the version that writes it: Live refuses to save over a set from an older one
    xml = ET.tostring(root, encoding="utf-8")
    found = re.findall(rb'<(?:\w*Target|ControllerTargets\.\d+|Pointee) Id="(\d+)"', xml)
    if len(found) != len(set(found)):
        sys.exit("duplicate pointee ids: Live would refuse this set")
    out.parent.mkdir(parents=True, exist_ok=True)
    (out.parent / "Ableton Project Info").mkdir(exist_ok=True)
    out.write_bytes(gzip.compress(b'<?xml version="1.0" encoding="UTF-8"?>\n' + xml))
    print(out)


if __name__ == "__main__":
    main()
