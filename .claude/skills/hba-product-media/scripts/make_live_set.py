#!/usr/bin/env python3
"""Write an Ableton Live 12 set (.als) for a product demo take, without touching Live's UI.

The set has one or more tracks. A track with a "preset" carries the product's VST3 device loaded with that
factory preset, plus arrangement automation of chosen parameters; a MIDI track can play a MIDI clip; an
audio track plays a stem (dry source for an effect, or a backing part). Live opens it in Arrangement view
with the 16 bars selected, tempo set and the automation lanes unfolded.

Usage: make_live_set.py <spec.json> <project dir>      (see SKILL.md and examples/ for the spec format)

How it works: Live's DefaultLiveSet template provides the tracks; the plug-in device is copied from a
Live-saved QA set (profiles.json) and its VST3 ProcessorState is rewritten: 'VC2!' + uint32 length + the
APVTS XML + JUCE's private data. Live's ParameterId for a JUCE parameter is String::hashCode(id) & 0x7fffffff.
"""

import copy
import gzip
import json
import os
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

HERE = Path(__file__).resolve().parent
PROFILES = json.loads((HERE / "profiles.json").read_text())
REPO = Path(
    subprocess.run(
        ["git", "-C", str(HERE), "rev-parse", "--show-toplevel"], capture_output=True, text=True, check=True
    ).stdout.strip()
)
BIN = Path(os.environ.get("HBA_MEDIA_HOME", Path.home() / ".cache/hba-media")).expanduser() / "bin"


def load_als(path):
    return ET.fromstring(gzip.decompress(Path(path).read_bytes()))


def qa_set(name):
    return load_als(Path(PROFILES["qaSets"]) / f"{name} Project" / f"{name}.als")


def vst3_id(key):
    h = 0
    for ch in key:
        h = (31 * h + ord(ch)) & 0xFFFFFFFF
    return h & 0x7FFFFFFF


def state_text(blob):
    hexs = blob.hex().upper()
    return "\n" + "\n".join(hexs[k : k + 80] for k in range(0, len(hexs), 80)) + "\n"


def signed32(word):
    v = int(word, 16)
    return v - (1 << 32) if v & 0x80000000 else v


def wav_info(path):
    """(frames, sample_rate) from a RIFF WAV, float or PCM."""
    raw = Path(path).read_bytes()
    pos, sr, block = 12, 48000, 8
    while pos + 8 <= len(raw):
        cid, size = raw[pos : pos + 4], int.from_bytes(raw[pos + 4 : pos + 8], "little")
        if cid == b"fmt ":
            sr = int.from_bytes(raw[pos + 12 : pos + 16], "little")
            block = int.from_bytes(raw[pos + 20 : pos + 22], "little")
        elif cid == b"data":
            size = size if size and pos + 8 + size <= len(raw) else len(raw) - pos - 8
            return size // block, sr
        pos += 8 + size + (size & 1)
    raise ValueError(f"{path}: no data chunk")


def strip_elements(xml, tag):
    """Remove every <tag .../> or <tag ...>...</tag> (no same-tag nesting) without parsing the XML."""
    out, pos = [], 0
    while True:
        m = re.search(rf"<{tag}[\s/>]", xml[pos:])
        if not m:
            return "".join(out) + xml[pos:]
        start = pos + m.start()
        k, quote = start + 1, None
        while True:  # end of the start tag, skipping quoted '>'
            c = xml[k]
            if quote:
                quote = None if c == quote else quote
            elif c in "\"'":
                quote = c
            elif c == ">":
                break
            k += 1
        end = k + 1 if xml[k - 1] == "/" else xml.index(f"</{tag}>", k) + len(tag) + 3
        out.append(xml[pos:start])
        pos = end


class Ids:
    def __init__(self, liveset):
        self.ls = liveset
        self.next = int(liveset.find("NextPointeeId").get("Value"))

    def new(self):
        self.next += 1
        return str(self.next)

    def reid(self, elem):
        # Every automation/modulation target and pointee needs a set-unique Id, or Live refuses the set
        # ("non-unique Pointee IDs"); ControllerTargets.N count too.
        for e in elem.iter():
            if e.get("Id") is not None and (
                e.tag.endswith("Target") or e.tag.startswith("ControllerTargets") or e.tag == "Pointee"
            ):
                e.set("Id", self.new())

    def finish(self):
        self.ls.find("NextPointeeId").set("Value", str(self.next + 1))


def preset_rows(product, preset):
    tool = BIN / f"preset2state-{product}"
    if not tool.exists():
        subprocess.run([str(HERE / "build_preset2state.sh"), product], check=True)
    path = Path(preset)
    if not path.is_file():
        path = REPO / "products" / product / "presets" / f"{preset}.json"
    rows = [
        line.split("\t")
        for line in subprocess.run(
            [str(tool), str(path)], capture_output=True, text=True, check=True
        ).stdout.splitlines()
        if line
    ]
    meta = {r[0][1:]: r[1] for r in rows if r[0].startswith("@")}
    values = {r[0]: r[1] for r in rows if not r[0].startswith("@")}
    names = {r[0]: (r[2] if len(r) > 2 else r[0]) for r in rows if not r[0].startswith("@")}
    return meta, values, names


def build_device(product, track, spec, ids, cache):
    prof = PROFILES["products"][product]
    src = prof.get("cloneFrom", {"qa": prof.get("qa"), "vst3": prof["vst3"], "root": prof["root"]})
    if src["qa"] not in cache:
        cache[src["qa"]] = qa_set(src["qa"])
    pd = copy.deepcopy(
        next(
            d
            for d in cache[src["qa"]].iter("PluginDevice")
            if d.find(".//Vst3PluginInfo/Name").get("Value") == src["vst3"]
        )
    )
    ids.reid(pd)
    info = pd.find("PluginDesc/Vst3PluginInfo")
    if "cloneFrom" in prof:
        info.find("Name").set("Value", prof["vst3"])
        words = prof["cid"].split("-")
        for uid in info.iter("Uid"):  # the device and its stored Vst3Preset both carry the class ID
            for n, w in enumerate(words):
                uid.find(f"Fields.{n}").set("Value", str(signed32(w)))
    wx, wy = track.get("window", spec.get("window", [1240, 580]))
    info.find("WinPosX").set("Value", str(wx))
    info.find("WinPosY").set("Value", str(wy))

    meta, values, names = ({}, {}, {})
    if track.get("preset"):
        meta, values, names = preset_rows(product, track["preset"])
    known = set(values)  # validate overrides only against the preset's own parameters, if a preset was loaded
    for k, v in track.get("state", {}).items():
        if known and k not in known:
            sys.exit(f"{product}: unknown parameter '{k}' in state")
        values[k] = str(v)

    ps = info.find(".//ProcessorState")
    blob = bytes.fromhex("".join(ps.text.split()))
    i = blob.find(b"<?xml")
    close = f"</{src['root']}>".encode()
    j = blob.find(close)
    if j >= 0:
        j += len(close)
    else:  # self-closing root
        j = blob.find(b"/>", blob.find(f"<{src['root']}".encode())) + 2
    text = blob[i:j].decode()
    for tag in prof.get("strip", []):
        text = strip_elements(text, tag)
    if "cloneFrom" in prof:
        state = ET.Element(prof["root"])
    else:
        state = ET.fromstring(text)
    if meta.get("name") and prof.get("nameAttr"):
        state.set(prof["nameAttr"], meta["name"])
    for attr, key in prof.get("metaAttrs", {}).items():
        if key in meta:
            state.set(attr, meta[key])
    for attr, key in prof.get("metaLinesAttrs", {}).items():  # a multi-line value, its breaks printed as "\n"
        if key in meta:
            state.set(attr, meta[key].replace("\\n", "\n"))
    for child, attr, key in prof.get("metaChildAttrs", []):
        if key not in meta:
            continue
        el = state.find(child)
        if el is None:
            el = ET.SubElement(state, child)
        el.set(attr, meta[key])
    if "jsonAttr" in prof and prof["jsonAttr"]["meta"] in meta:
        bundle = json.loads(meta[prof["jsonAttr"]["meta"]])
        bundle.update(track.get("bundle", {}))
        state.set(prof["jsonAttr"]["attr"], json.dumps(bundle, indent=4))
    for attr, val in prof.get("setAttrs", {}).items():
        state.set(attr, val)
    for attr, val in track.get("attrs", {}).items():  # root attributes the spec sets (Subprint's SubprintPrintGen ...)
        state.set(attr, str(val))
    for prefix in prof.get("clearAttrPrefixes", []):
        for attr in list(state.attrib):
            if attr.startswith(prefix):
                state.set(attr, "")
    if prof.get("dropUnknownParams") and values:  # PARAMs the plug-in no longer has (a QA set from an older version)
        for p in state.findall("PARAM"):
            if p.get("id") not in values:
                state.remove(p)
    existing = {p.get("id"): p for p in state.findall("PARAM")}
    for k, v in values.items():
        if k in existing:
            existing[k].set("value", v)
        else:
            ET.SubElement(state, "PARAM", id=k, value=v)
    xml = '<?xml version="1.0" encoding="UTF-8"?> ' + ET.tostring(state, encoding="unicode")
    xb = xml.encode()
    newblob = blob[:4] + len(xb).to_bytes(4, "little") + xb + blob[j:]
    ps.text = state_text(newblob)

    # Live's parameter list: only the parameters the set automates (normalised 0..1 values).
    plist = pd.find("ParameterList")
    proto = copy.deepcopy(plist[0])
    for c in list(plist):
        plist.remove(c)
    targets = {}
    for idx, (key, norm) in enumerate(track.get("params", {}).items()):
        p = copy.deepcopy(proto)
        p.set("Id", str(idx))
        p.find("ParameterName").set("Value", names.get(key, key))
        p.find("ParameterId").set("Value", str(vst3_id(key)))
        p.find("VisualIndex").set("Value", str(idx))
        p.find("ParameterValue/Manual").set("Value", str(norm))
        ids.reid(p)
        targets[key] = p.find("ParameterValue/AutomationTarget").get("Id")
        plist.append(p)
    return pd, targets, meta.get("name", "")


def set_clip_range(clip, beats, loop_beats=None):
    clip.set("Time", "0")
    clip.find("CurrentStart").set("Value", "0")
    clip.find("CurrentEnd").set("Value", str(beats))
    lp = clip.find("Loop")
    end = loop_beats or beats
    for k, v in (
        ("LoopStart", 0),
        ("LoopEnd", end),
        ("StartRelative", 0),
        ("OutMarker", end),
        ("HiddenLoopStart", 0),
        ("HiddenLoopEnd", end),
    ):
        lp.find(k).set("Value", str(v))
    lp.find("LoopOn").set("Value", "true" if loop_beats else "false")


def midi_clip(template, track, beats):
    clip = copy.deepcopy(template)
    set_clip_range(clip, beats)
    clip.find("Name").set("Value", track.get("clip", track["name"]))
    clip.find("Color").set("Value", str(track.get("color", 9)))
    kts = clip.find("Notes/KeyTracks")
    for c in list(kts):
        kts.remove(c)
    by_key, note_id = {}, 1
    for t, dur, key, vel in track["notes"]:
        by_key.setdefault(key, []).append((t, dur, vel, note_id))
        note_id += 1
    for n, (key, evs) in enumerate(sorted(by_key.items())):
        kt = ET.SubElement(kts, "KeyTrack", Id=str(n))
        ns = ET.SubElement(kt, "Notes")
        for t, dur, vel, nid in evs:
            ET.SubElement(
                ns,
                "MidiNoteEvent",
                Time=repr(float(t)),
                Duration=repr(float(dur)),
                Velocity=str(round(vel * 127)),
                OffVelocity="64",
                NoteId=str(nid),
            )
        ET.SubElement(kt, "MidiKey", Value=str(key))
    clip.find("Notes/NoteIdGenerator/NextId").set("Value", str(note_id))
    return clip


def audio_clip(template, track, beats, bpm, proj):
    name = track.get("clip", Path(track["stem"]).expanduser().stem)
    wav = proj / "Samples/Imported" / f"{name}.wav"
    wav.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(Path(track["stem"]).expanduser(), wav)
    frames, sr = wav_info(wav)
    secs = frames / sr
    file_beats = secs * bpm / 60.0
    clip = copy.deepcopy(template)
    set_clip_range(clip, beats, round(file_beats, 6) if track.get("loop") else None)
    clip.find("Name").set("Value", name)
    clip.find("Color").set("Value", str(track.get("color", 11)))
    for fr in clip.iter("FileRef"):
        fr.find("RelativePath").set("Value", f"Samples/Imported/{name}.wav")
        fr.find("Path").set("Value", str(wav))
        fr.find("OriginalFileSize").set("Value", str(wav.stat().st_size))
        fr.find("OriginalCrc").set("Value", "0")
    clip.find(".//BrowserContentPath").set(
        "Value", "query:CurrentProject#Samples:Imported:" + name.replace(" ", "%20") + ".wav"
    )
    clip.find("SampleRef/DefaultDuration").set("Value", str(frames))
    clip.find("SampleRef/DefaultSampleRate").set("Value", str(sr))
    clip.find("WarpMode").set("Value", "3")
    wm = clip.find("WarpMarkers")
    for c in list(wm):
        wm.remove(c)
    ET.SubElement(wm, "WarpMarker", Id="0", SecTime="0", BeatTime="0")
    ET.SubElement(wm, "WarpMarker", Id="1", SecTime=repr(secs), BeatTime=repr(file_beats))
    clip.find("MarkersGenerated").set("Value", "false")
    return clip


def main():
    spec_path = Path(sys.argv[1]).expanduser().resolve()
    spec = json.loads(spec_path.read_text())
    # A preset given as a file path resolves from the set file's own folder (so examples carry their own presets).
    for track in spec.get("tracks", []):
        preset = track.get("preset")
        if preset and preset.endswith(".json"):
            path = Path(preset).expanduser()
            track["preset"] = str(path if path.is_absolute() else spec_path.parent / path)
    proj = Path(sys.argv[2]).expanduser().resolve()
    (proj / "Ableton Project Info").mkdir(parents=True, exist_ok=True)
    product = spec["product"]
    prof = PROFILES["products"][product]
    bpm, beats = float(spec.get("bpm", 172)), 4 * spec.get("bars", 16)

    root = load_als(PROFILES["liveTemplate"])
    ls = root.find("LiveSet")
    ids = Ids(ls)
    cache = {}
    midi_tpl = qa_set(PROFILES["midiClipFrom"]).find(".//MidiClip")
    audio_tpl = qa_set(PROFILES["audioClipFrom"]).find(".//AudioClip")

    tracks = ls.find("Tracks")
    protos = {t.tag: copy.deepcopy(t) for t in tracks if t.tag in ("MidiTrack", "AudioTrack")}
    next_track_id = max(int(t.get("Id")) for t in tracks) + 100
    for t in list(tracks):
        if t.tag in ("MidiTrack", "AudioTrack"):
            tracks.remove(t)

    report = []
    for ti, ts in enumerate(spec["tracks"]):
        kind = ts.get("kind", "midi")
        tr = copy.deepcopy(protos["MidiTrack" if kind == "midi" else "AudioTrack"])
        ids.reid(tr)
        tr.set("Id", str(next_track_id + ti))
        tr.find("Name/EffectiveName").set("Value", ts["name"])
        tr.find("Name/UserName").set("Value", ts["name"])
        tr.find("Color").set("Value", str(ts.get("color", 9)))
        devs = tr.find("DeviceChain/DeviceChain/Devices")
        for c in list(devs):
            devs.remove(c)
        targets, preset_name = {}, ""
        if ts.get("preset") or ts.get("state"):
            pd, targets, preset_name = build_device(product, ts, spec, ids, cache)
            if ts.get("sidechain"):  # key the device from another track of the set, post FX, as Live saves it
                names = [t["name"] for t in spec["tracks"]]
                if ts["sidechain"] not in names:
                    sys.exit(f"sidechain '{ts['sidechain']}' is not a track of this set")
                src = names.index(ts["sidechain"])
                pd.find("SideChain/OnOff/Manual").set("Value", "true")
                route = pd.find("SideChain/RoutedInput/Routable")
                route.find("Target").set("Value", f"AudioIn/Track.{next_track_id + src}/PostFxOut")
                route.find("UpperDisplayString").set("Value", ts["sidechain"])  # Live lists a track by its name
                route.find("LowerDisplayString").set("Value", "Post FX")
            devs.append(pd)

        seq = "ClipTimeable" if kind == "midi" else "Sample"
        events = tr.find(f"DeviceChain/MainSequencer/{seq}/ArrangerAutomation/Events")
        for c in list(events):
            events.remove(c)
        if kind == "midi" and "notes" in ts:
            events.append(midi_clip(midi_tpl, ts, beats))
        if kind == "audio" and ts.get("stem"):
            events.append(audio_clip(audio_tpl, ts, beats, bpm, proj))
        tr.find("DeviceChain/Mixer/Volume/Manual").set("Value", str(ts.get("gain", 1.0)))

        envs = tr.find("AutomationEnvelopes/Envelopes")
        for c in list(envs):
            envs.remove(c)
        for eid, (key, keys) in enumerate(ts.get("automation", {}).items()):
            if key not in targets:
                sys.exit(f"automation for '{key}' needs an entry in params")
            env = ET.SubElement(envs, "AutomationEnvelope", Id=str(eid))
            ET.SubElement(ET.SubElement(env, "EnvelopeTarget"), "PointeeId", Value=targets[key])
            auto = ET.SubElement(env, "Automation")
            ev = ET.SubElement(auto, "Events")
            ET.SubElement(ev, "FloatEvent", Id="0", Time="-63072000", Value=str(keys[0][1]))
            for n, (t, v) in enumerate(keys, start=1):
                ET.SubElement(ev, "FloatEvent", Id=str(n), Time=repr(float(t)), Value=repr(float(v)))
            tv = ET.SubElement(auto, "AutomationTransformViewState")
            ET.SubElement(tv, "IsTransformPending", Value="false")
            ET.SubElement(tv, "TimeAndValueTransforms")

        # The first lane is the track's own row; one more lane per automated parameter, pointing at the
        # device's envelope list (index in params + the device's lane offset).
        lanes = tr.find("DeviceChain/AutomationLanes/AutomationLanes")
        for c in list(lanes)[1:]:
            lanes.remove(c)
        lanes[0].find("LaneHeight").set("Value", str(ts.get("height", spec.get("mainHeight", 150))))
        keys = list(ts.get("params", {}).keys())
        offset = ts.get("laneOffset", spec.get("laneOffset", prof["laneOffset"]))
        for n, key in enumerate(ts.get("lanes", []), start=1):
            lane = ET.SubElement(lanes, "AutomationLane", Id=str(n))
            ET.SubElement(lane, "SelectedDevice", Value="1")
            ET.SubElement(lane, "SelectedEnvelope", Value=str(keys.index(key) + offset))
            ET.SubElement(lane, "IsContentSelectedInDocument", Value="false")
            ET.SubElement(lane, "LaneHeight", Value=str(spec.get("laneHeight", 150)))
        tr.find("TrackUnfolded").set("Value", "true" if ts.get("lanes") else "false")
        tracks.insert(ti, tr)
        report.append(f"{ts['name']}: {preset_name or '(no plug-in)'} lanes={ts.get('lanes', [])}")

    main_track = ls.find("MainTrack")
    tempo = main_track.find("DeviceChain/Mixer/Tempo")
    tempo.find("Manual").set("Value", f"{bpm:g}")
    tt = tempo.find("AutomationTarget").get("Id")
    for env in main_track.iter("AutomationEnvelope"):
        if env.find("EnvelopeTarget/PointeeId").get("Value") == tt:
            for e in env.find("Automation/Events"):
                e.set("Value", f"{bpm:g}")
    for k, v in (("LoopStart", 0), ("LoopLength", beats), ("LoopOn", "false"), ("CurrentTime", 0)):
        e = ls.find("Transport/" + k)
        if e is not None:
            e.set("Value", str(v))
    ls.find("SelectedDocumentViewInMainWindow").set("Value", "0")  # open in Arrangement
    for k in ("ViewStateMainWindowDeviceDetailOpen", "ViewStateMainWindowClipDetailOpen"):
        ls.find(k).set("Value", "false")
    sel = ls.find("TimeSelection")
    sel.find("AnchorTime").set("Value", "0")
    sel.find("OtherTime").set("Value", str(beats))
    ls.find("AutomationMode").set("Value", "true")
    ids.finish()

    xml = ET.tostring(root, encoding="utf-8")
    pointees = re.findall(rb'<(?:\w*Target|ControllerTargets\.\d+|Pointee) Id="(\d+)"', xml)
    dupes = {p for p in pointees if pointees.count(p) > 1}
    if dupes:
        sys.exit(f"duplicate pointee ids {sorted(dupes)[:5]}: Live would refuse this set")
    out = proj / f"{spec['name']}.als"
    out.write_bytes(gzip.compress(b'<?xml version="1.0" encoding="UTF-8"?>\n' + xml))
    print(out)
    for line in report:
        print("  " + line)


if __name__ == "__main__":
    main()
