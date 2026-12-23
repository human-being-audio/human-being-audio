# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Build Blind Corner's instrument and stem sets without driving Live."""

import contextlib
import copy
import gzip
import importlib.util
import itertools
import json
import re
import shutil
import sys
import tempfile
import wave
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

sys.path.append(str(Path(__file__).resolve().parents[3]))

import restore

FILM = Path(__file__).resolve().parents[3]
ROOT = FILM.parent
CATALOG = json.loads((ROOT / "studio.json").read_text())["products"]
BUILD = FILM / "build/learn/track"
OUT = BUILD / "live"
MUSIC = BUILD / "music"
SCRIPTS = ROOT / ".claude/skills/hba-product-media/scripts"
spec = importlib.util.spec_from_file_location("make_live_set", SCRIPTS / "make_live_set.py")
assert spec is not None and spec.loader is not None
als = importlib.util.module_from_spec(spec)
spec.loader.exec_module(als)
BPM = 1200 / 7
BEATS = 512
SAMPLES_PER_BEAT = 16800
FRAMES = BEATS * SAMPLES_PER_BEAT
DROP_START = 32 * 4 * SAMPLES_PER_BEAT
DROP_BEATS = 8 * 4
DROP_FRAMES = DROP_BEATS * SAMPLES_PER_BEAT
STEMS = ("kick", "snare", "tops", "sub", "reese", "keys", "return", "fx")
EQ = Path(als.PROFILES["liveTemplate"]).parents[2] / "Core Library/Defaults/Audio Effects/EQ Eight.adv"
# Post-instrument low cuts and balance from the stem mix.
HIGH_PASS = {
    "kick": 22,
    "snare": 118,
    "hat": 3600,
    "open": 2200,
    "ghost": 350,
    "reese": 125,
    "keys": 265,
    "pad": 260,
    "sendust": 280,
    "lumenverb": 330,
}
PAN = {"hat": 0.18, "open": -0.22, "ghost": -0.12}
SNAPSHOTS = {
    "kick-stencil": ("", "Neuro"),
    "strike-body": ("v2", "Snare"),
    "tract-form": ("v2", "Tract"),
    "subprint": ("v2", "Strata"),
    "hba-2x9": ("v2", "Horizon"),
    "sendust": ("v3", "Stage"),
    "lumenverb": ("", "Inhale"),
    "peak-mantle": ("", "OTT Break"),
}
VOLUME = "DeviceChain/Mixer/Volume"
DEVICES = "DeviceChain/DeviceChain/Devices"
SECTIONS = [
    (1, "DJ intro"),
    (17, "Hook"),
    (25, "Build"),
    (33, "Drop A"),
    (49, "Switch"),
    (65, "Breakdown"),
    (81, "Build"),
    (89, "Drop B"),
    (105, "Turnaround"),
    (113, "Outro"),
]
PARTS = {
    "kick": ("Kick", 0),
    "snare": ("Backbeat", 1),
    "hat": ("Closed hat", 2),
    "open": ("Open hat", 2),
    "ghost": ("Ghost notes", 2),
    "tops": ("Tops", 2),
    "sub": ("Sub", 20),
    "reese": ("Reese", 21),
    "keys": ("Hook", 23),
    "pad": ("Pad", 24),
    "return": ("Tape replies", 11),
    "fx": ("Room + lifts", 12),
}


def setv(parent, path, value):
    parent.find(path).set("Value", str(value))


def cached(slug):
    """The studio's generated device snapshot, never an artist's own set, and the product's name when it was saved."""
    version, take = SNAPSHOTS[slug]
    names = [(slug, als.PROFILES["products"][slug]["vst3"])]
    names += [(old["slug"], old["name"]) for old in restore.renamed().get(slug, [])]
    sets = [
        (als.BIN.parent / "work" / folder / version / f"{name} Demo Project" / f"{name} Demo - {take}.als", name)
        for folder, name in names
    ]
    path, name = next((saved for saved in sets if saved[0].exists()), sets[0])
    return als.load_als(path), name


def state_tag(snapshot, name):
    """The root of a saved device's state, which a later version of the plug-in can have renamed."""
    info = next(info for info in snapshot.iter("Vst3PluginInfo") if info.find("Name").get("Value") == name)
    return state_root(bytes.fromhex(info.find(".//ProcessorState").text))


def state_root(state):
    root = re.match(rb"\s*<([\w-]+)", state.partition(b"?>")[2])
    if root is None:
        raise ValueError("The device has no saved state")
    return root[1].decode()


def device(slug, data, ids, directory):
    if not (als.BIN / f"preset2state-{slug}").exists():
        raise FileNotFoundError(f"Build the media skill's preset2state-{slug} tool first")
    profile = als.PROFILES["products"][slug]
    snapshot, saved = cached(slug)
    if "cloneFrom" in profile:
        profile["cloneFrom"] = {"qa": slug, "vst3": saved, "root": state_tag(snapshot, saved)}
    patch = ROOT / f"products/{slug}/presets" / (data["preset"] + ".json")
    payload = json.loads(patch.read_text())
    params = payload.get("params", payload)
    for name, value in data.get("changes", {}).items():
        if name not in params:
            raise ValueError(f"{slug} unknown control {name}")
        params[name] = value
    lanes = data.get("lanes", {})
    for name, points in lanes.items():
        if name not in params or name not in {"macro1", "macro2"}:
            raise ValueError(f"{slug} unsupported automation {name}")
        params[name] = points[0][1]
    patch_file = directory / f"{slug}.json"
    patch_file.write_text(json.dumps(payload))
    track = {"preset": str(patch_file), "params": {k: points[0][1] for k, points in lanes.items()}}
    pd, targets, preset = als.build_device(slug, track, {"window": [100, 100]}, ids, {slug: snapshot})
    pd.find("SourceContext/Value").clear()
    pd.set("Id", "0")
    state = processor(pd)
    if state.tag != profile["root"] or state.get(profile["nameAttr"]) != preset or not preset:
        raise ValueError(f"Wrong {slug} preset")
    values = {p.get("id"): float(p.get("value")) for p in state.findall("PARAM")}
    for name, value in data.get("changes", {}).items():
        if abs(values[name] - float(value)) > 0.00001:
            raise ValueError(f"{slug} {name} did not restore from {patch.name}")
    name = CATALOG[slug]["name"]
    setv(pd, "PluginDesc/Vst3PluginInfo/Name", name)
    setv(pd, "Annotation", f"{name}  /  {preset}")
    setv(pd, "IsExpanded", "true")
    return pd, targets


def install(track, slug, data, ids, directory):
    devices = track.find(DEVICES)
    devices.clear()
    plugin, targets = device(slug, data, ids, directory)
    devices.append(plugin)
    return targets


def timeline(ls):
    tempo = ls.find("MainTrack/DeviceChain/Mixer/Tempo")
    setv(tempo, "Manual", BPM)
    for env in ls.find("MainTrack").iter("AutomationEnvelope"):
        if env.find("EnvelopeTarget/PointeeId").get("Value") == tempo.find("AutomationTarget").get("Id"):
            for event in env.find("Automation/Events"):
                event.set("Value", str(BPM))
    for path, value in {
        "Transport/LoopLength": BEATS,
        "Transport/LoopStart": 0,
        "Transport/CurrentTime": 0,
        "Transport/LoopOn": "false",
        "TimeSelection/AnchorTime": 0,
        "TimeSelection/OtherTime": 0,
        "SelectedDocumentViewInMainWindow": 0,
        "AutomationMode": "false",
        "ScaleInformation/Root": 5,
        "ScaleInformation/Name": 1,
        "ViewStateMainWindowDeviceDetailOpen": "false",
        "ViewStateMainWindowClipDetailOpen": "false",
        "SequencerNavigator/BeatTimeHelper/CurrentZoom": 0.4,
    }.items():
        setv(ls, path, value)
    markers(ls, SECTIONS)


def markers(ls, sections):
    locators = ls.find("Locators/Locators")
    locators.clear()
    for index, (bar, name) in enumerate(sections):
        marker = ET.SubElement(locators, "Locator", Id=str(index))
        for tag, value in (
            ("LomId", 0),
            ("Time", (bar - 1) * 4),
            ("Name", name),
            ("Annotation", f"Bar {bar}  /  F minor"),
            ("IsSongStart", "false"),
        ):
            ET.SubElement(marker, tag, Value=str(value))


def name_track(track, name, color):
    setv(track, "Name/EffectiveName", name)
    setv(track, "Name/UserName", name)
    setv(track, "Color", color)


def midi_regions(track, template, data, name, color):
    events = track.find("DeviceChain/MainSequencer/ClipTimeable/ArrangerAutomation/Events")
    notes = data["notes"]
    events.clear()
    for index, ((bar, label), (next_bar, _)) in enumerate(zip(SECTIONS, [*SECTIONS[1:], (129, "")], strict=True)):
        start, end = 4 * (bar - 1), 4 * (next_bar - 1)
        section = [
            [beat - start, length, pitch, velocity / 127]
            for beat, length, pitch, velocity in notes
            if start <= beat < end
        ]
        if any(length <= 0 or beat + length > end - start for beat, length, *_ in section):
            raise ValueError(f"Note crosses a section boundary on {name}")
        if not section:
            continue
        clip = als.midi_clip(template, {"notes": section, "name": f"{label} / {name}", "color": color}, end - start)
        clip.set("Id", str(index))
        clip.set("Time", str(start))
        setv(clip, "CurrentStart", start)
        setv(clip, "CurrentEnd", end)
        setv(clip, "ScaleInformation/Root", 5)
        setv(clip, "ScaleInformation/Name", 1)
        setv(clip, "TimeSelection/OtherTime", end - start)
        events.append(clip)


def processor(pd):
    blob = bytes.fromhex(pd.find(".//ProcessorState").text)
    if blob[:4] != b"VC2!" or b"/Users/" in blob:
        raise ValueError("Invalid or non-portable VST3 state")
    return ET.fromstring(blob[8 : 8 + int.from_bytes(blob[4:8], "little")])


def high_pass(track, key, ids):
    if key not in HIGH_PASS:
        return
    eq = als.load_als(EQ).find(".//Eq8")
    ids.reid(eq)
    eq.set("Id", "1")
    eq.find("LastPresetRef/Value").clear()
    setv(eq, "UserName", f"Low cut / {HIGH_PASS[key]} Hz")
    setv(eq, "SelectedBand", 0)
    # Cascade two 12 dB/octave cuts to approximate the Reese print's fourth-order Butterworth.
    qs = [0.541196, 1.306563] if key == "reese" else [0.707107]
    for n in range(8):
        band = eq.find(f"Bands.{n}/ParameterA")
        setv(band, "IsOn/Manual", "true" if n < len(qs) else "false")
        if n < len(qs):
            setv(band, "Mode/Manual", 1)
            setv(band, "Freq/Manual", HIGH_PASS[key])
            setv(band, "Q/Manual", qs[n])
    track.find(DEVICES).append(eq)


def automate(track, target, points):
    if not points or any(not 0 <= t <= BEATS or not 0 <= v <= 1 for t, v in points):
        raise ValueError("Out-of-range automation point")
    if any(a[0] >= b[0] for a, b in itertools.pairwise(points)):
        raise ValueError("Automation points out of order")
    envs = track.find("AutomationEnvelopes/Envelopes")
    env = ET.SubElement(envs, "AutomationEnvelope", Id=str(len(envs)))
    ET.SubElement(ET.SubElement(env, "EnvelopeTarget"), "PointeeId", Value=target)
    auto = ET.SubElement(env, "Automation")
    events = ET.SubElement(auto, "Events")
    for index, (t, value) in enumerate([(-63072000, points[0][1]), *points]):
        ET.SubElement(events, "FloatEvent", Id=str(index), Time=str(t), Value=str(value))
    view = ET.SubElement(auto, "AutomationTransformViewState")
    ET.SubElement(view, "IsTransformPending", Value="false")
    ET.SubElement(view, "TimeAndValueTransforms")


def mix(track, key, score):
    sends = track.findall("DeviceChain/Mixer/Sends/TrackSendHolder/Send")
    if key == "pad":
        setv(sends[1], "Manual", 1)
    if key in ("keys", "snare"):
        if key == "keys":
            beats, send, gain, length = score["throws"], sends[0], 1, 0.72
        else:
            beats = [t for t, *_ in score["tracks"][key]["notes"] if t % 8 == 7 or t % 32 == 25]
            send, gain, length = sends[1], 0.65, 0.58
        if beats:
            off = float(send.find("Manual").get("Value"))
            points = [
                (t + dt, value)
                for t in beats
                for dt, value in [(-0.003, off), (0, gain), (length - 480 / SAMPLES_PER_BEAT, gain), (length, off)]
            ]
            automate(track, send.find("AutomationTarget").get("Id"), points)
    if key in ("sub", "reese", "pad"):
        gain = score["tracks"][key]["gain"]
        depth = {"sub": 1, "reese": 0.57, "pad": 0.28}[key]
        points = []
        for beat, *_ in score["tracks"]["kick"]["notes"]:
            for samples, level in [(-144, 1), (0, 0.04), (1640, 0.05), (2650, 0.42), (5000, 0.96), (6399, 1)]:
                t = beat + samples / SAMPLES_PER_BEAT
                if 0 <= t <= BEATS:
                    points.append((t, gain * (1 - depth * (1 - level))))
        automate(track, track.find(VOLUME + "/AutomationTarget").get("Id"), points)
    setv(track, "DeviceChain/Mixer/Pan/Manual", PAN.get(key, 0))


def vst3_uid(product):
    """The four words of the VST3 class ID JUCE gives a plug-in."""
    return [
        0xABCDEF01,
        0x9182FAEB,
        *(int.from_bytes(product[k].encode(), "big") for k in ("manufacturerCode", "pluginCode")),
    ]


def validate(root):
    ls = root.find("LiveSet")
    pointers = [
        int(e.get("Id"))
        for e in root.iter()
        if e.get("Id") and (e.tag.endswith("Target") or e.tag.startswith("ControllerTargets") or e.tag == "Pointee")
    ]
    if len(set(pointers)) != len(pointers) or max(pointers) >= int(ls.find("NextPointeeId").get("Value")):
        raise ValueError("Invalid Live pointee IDs")
    if any(int(e.get("Value")) not in pointers for e in root.iter("PointeeId")):
        raise ValueError("Missing automation target")
    for element in root.iter():
        ids = [e.get("Id") for e in element if e.get("Id")]
        if len(ids) != len(set(ids)):
            raise ValueError(f"Duplicate IDs in {element.tag}")
    if any(e.get("Value") for e in root.iter("Path")) or b"/Users/" in ET.tostring(root):
        raise ValueError("Absolute reference in set")
    for ref in root.iter("FileRef"):
        path = Path(ref.find("RelativePath").get("Value"))
        if path.parent != Path("Samples/Imported") or ref.find("RelativePathType").get("Value") != "3":
            raise ValueError(f"Invalid project file reference {path}")
    for pd in root.iter("PluginDevice"):
        info = pd.find("PluginDesc/Vst3PluginInfo")
        product = next(v for v in CATALOG.values() if v["name"] == info.find("Name").get("Value"))
        uids = [[int(f.get("Value")) & 0xFFFFFFFF for f in uid] for uid in info.iter("Uid")]
        if uids != [vst3_uid(product)] * 2:
            raise ValueError(f"Invalid device or preset UID for {product['name']}")
        processor(pd)
    for clip in ls.findall("Tracks//MidiClip"):
        notes = [int(e.get("NoteId")) for e in clip.iter("MidiNoteEvent")]
        if sorted(notes) != list(range(1, int(clip.find("Notes/NoteIdGenerator/NextId").get("Value")))):
            raise ValueError("Duplicate or missing MIDI note ID")


def template(score, project, midi):
    if score["bpm"] != BPM or score["bars"] * 4 != BEATS:
        raise ValueError("Wrong arrangement length or tempo")
    project.mkdir(parents=True, exist_ok=True)
    (project / "Ableton Project Info").mkdir(exist_ok=True)
    root = als.load_als(als.PROFILES["liveTemplate"])
    ls = root.find("LiveSet")
    timeline(ls)
    ids = als.Ids(ls)
    tracks = ls.find("Tracks")
    proto = tracks.find("MidiTrack" if midi else "AudioTrack")
    for track in list(tracks):
        if track.tag != "ReturnTrack" or not midi:
            tracks.remove(track)
    if not midi:
        ls.find("SendsPre").clear()
        proto.find("DeviceChain/Mixer/Sends").clear()
    for index, key in enumerate(score["tracks"] if midi else STEMS):
        name, color = PARTS[key]
        track = copy.deepcopy(proto)
        ids.reid(track)
        track.set("Id", str(100 + index))
        name_track(track, name, color)
        setv(track, "IsContentSelectedInDocument", "true" if index == 0 else "false")
        setv(track, VOLUME + "/Manual", score["tracks"][key]["gain"] if midi else 1)
        setv(track, "TrackUnfolded", "true")
        lane = track.find("DeviceChain/AutomationLanes/AutomationLanes/AutomationLane")
        setv(lane, "LaneHeight", 72 if midi else 85)
        setv(lane, "IsContentSelectedInDocument", "true" if index == 0 else "false")
        track.find(DEVICES).clear()
        tracks.insert(index, track)
    return root, ids


def save(root, ids, project, name):
    ids.finish()
    validate(root)
    path = project / f"Blind Corner - {name}.als"
    path.write_bytes(packed(root))
    return path


def packed(root):
    raw = b'<?xml version="1.0" encoding="UTF-8"?>\n' + ET.tostring(root, encoding="utf-8")
    return gzip.compress(raw, mtime=0)


def write_set(score, project):
    root, ids = template(score, project, midi=True)
    tracks = root.find("LiveSet/Tracks")
    clip = cached("tract-form")[0].find(".//MidiClip")
    with tempfile.TemporaryDirectory(dir=project) as tmp:
        patches = Path(tmp)
        for track, (key, data) in zip(tracks.findall("MidiTrack"), score["tracks"].items(), strict=True):
            # The recording uses Tract Form 3. The editable part follows chapter 06's v4 patch.
            if key == "sub" and data["preset"] == "warm-analog-sub":
                data = dict(data, preset="05-black-satin", changes={"subLevel": 0.8, "ampRelease": 48})
            targets = install(track, data["product"], data, ids, patches)
            lanes = data.get("lanes", {})
            assert isinstance(lanes, dict)
            for name, points in lanes.items():
                automate(track, targets[name], points)
            high_pass(track, key, ids)
            mix(track, key, score)
            midi_regions(track, clip, data, *PARTS[key])
        for idx, slug in enumerate(("sendust", "lumenverb")):
            ret = tracks.findall("ReturnTrack")[idx]
            name_track(ret, CATALOG[slug]["name"], 11 + idx)
            setv(ret, VOLUME + "/Manual", (0.82, 0.48)[idx])
            effect = score["effects"][slug]
            install(ret, slug, dict(effect, changes={**effect.get("changes", {}), "mix": 1.0}), ids, patches)
            high_pass(ret, slug, ids)
        install(root.find("LiveSet/MainTrack"), "peak-mantle", score["effects"]["peak-mantle"], ids, patches)
    return save(root, ids, project, "From Scratch")


def write_stems(score, project, stems):
    root, ids = template(score, project, midi=False)
    clip = cached("lumenverb")[0].find(".//AudioClip")
    for track, key in zip(root.findall("LiveSet/Tracks/AudioTrack"), STEMS, strict=True):
        wav = stems / f"{key}.wav"
        with wave.open(str(wav)) as source:
            if (source.getnframes(), source.getsampwidth(), source.getframerate(), source.getnchannels()) != (
                FRAMES,
                3,
                48000,
                2,
            ):
                raise ValueError(f"{key} must be {FRAMES} frames of stereo 48 kHz PCM24")
        name, color = PARTS[key]
        region = als.audio_clip(clip, {"stem": wav, "clip": name, "color": color}, BEATS, BPM, project)
        for ref in region.iter("FileRef"):
            setv(ref, "Path", "")
        for path in ("IsWarped", "Sync", "Fade", "Fades/IsDefaultFadeIn", "Fades/IsDefaultFadeOut"):
            setv(region, path, "false")
        setv(region, "TimeSelection/OtherTime", 0)
        track.find("DeviceChain/MainSequencer/Sample/ArrangerAutomation/Events").append(region)
    dry = save(root, ids, project, "Audio Only")
    with tempfile.TemporaryDirectory(dir=project) as tmp:
        install(root.find("LiveSet/MainTrack"), "peak-mantle", score["effects"]["peak-mantle"], ids, Path(tmp))
    return dry, save(root, ids, project, "Stems + " + CATALOG["peak-mantle"]["name"])


def archive(project, files, destination):
    with zipfile.ZipFile(destination, "w") as out:
        out.writestr(zipfile.ZipInfo(project.name + "/Ableton Project Info/"), b"")
        for file in sorted(files):
            entry = zipfile.ZipInfo(file.relative_to(project.parent).as_posix())
            entry.compress_type = zipfile.ZIP_DEFLATED
            with out.open(entry, "w") as packed, file.open("rb") as source:
                shutil.copyfileobj(source, packed)


def check_notes(root, score):
    """Read absolute beats back from the local clip clocks, down to a sample."""

    def note(time, length, pitch, velocity):
        return round(time * SAMPLES_PER_BEAT), round(length * SAMPLES_PER_BEAT), pitch, velocity

    for track, data in zip(root.findall("LiveSet/Tracks/MidiTrack"), score["tracks"].values(), strict=True):
        actual = []
        for clip in track.iter("MidiClip"):
            start = float(clip.find("CurrentStart").get("Value"))
            if start != float(clip.get("Time")):
                raise ValueError("Misaligned MIDI clip")
            for key in clip.iter("KeyTrack"):
                pitch = int(key.find("MidiKey").get("Value"))
                actual.extend(
                    note(start + float(n.get("Time")), float(n.get("Duration")), pitch, int(n.get("Velocity")))
                    for n in key.iter("MidiNoteEvent")
                )
        if sorted(actual) != sorted(note(*row) for row in data["notes"]):
            raise ValueError(f"{data['preset']} MIDI notes changed")


def check_sum(dry, reference, offset=0, length=None):
    """Verify project-relative media against every corresponding sample in the premaster."""
    import numpy as np
    import soundfile

    with contextlib.ExitStack() as files:
        root = als.load_als(dry)
        stems = [
            files.enter_context(soundfile.SoundFile(dry.parent / e.get("Value")))
            for e in root.findall("LiveSet/Tracks//AudioClip/SampleRef/FileRef/RelativePath")
        ]
        if len(stems) != len(STEMS):
            raise ValueError("Incomplete stem list")
        with soundfile.SoundFile(reference) as pre:
            frames = len(pre) if length is None else length
            if offset + frames > len(pre) or any(len(wav) != frames for wav in stems):
                raise ValueError("Stem and premaster durations differ")
            pre.seek(offset)
            for block in pre.blocks(blocksize=65536, frames=frames):
                if np.any(np.sum([wav.read(len(block)) for wav in stems], axis=0) != block):
                    raise ValueError("Stem sum differs from the premaster")


def write_drop(dry, project):
    import soundfile

    root = als.load_als(dry)
    ls = root.find("LiveSet")
    if root.findall(".//PluginDevice") or len(ls.findall("Tracks/AudioTrack")) != len(STEMS):
        raise ValueError("The drop requires the audio-only project")
    (project / "Ableton Project Info").mkdir(parents=True, exist_ok=True)
    (project / "Samples/Imported").mkdir(parents=True, exist_ok=True)
    setv(ls, "Transport/LoopLength", DROP_BEATS)
    setv(ls, "SequencerNavigator/BeatTimeHelper/CurrentZoom", 0.4 * DROP_BEATS / BEATS)
    markers(ls, [(1, "Drop A   /   Original bar 33"), (5, "Original bar 37")])
    for clip in ls.findall("Tracks//AudioClip"):
        path = Path(clip.find("SampleRef/FileRef/RelativePath").get("Value"))
        audio, rate = soundfile.read(dry.parent / path, start=DROP_START, frames=DROP_FRAMES, dtype="int32")
        if len(audio) != DROP_FRAMES or rate != 48000:
            raise ValueError(f"Invalid stem for drop {path}")
        output = project / path.with_suffix(".flac")
        soundfile.write(output, audio, rate, subtype="PCM_24")
        if (soundfile.read(output, dtype="int32")[0] != audio).any():
            raise ValueError(f"Drop samples changed for {path}")
        als.set_clip_range(clip, DROP_BEATS)
        for ref in clip.iter("FileRef"):
            setv(ref, "RelativePath", output.relative_to(project).as_posix())
            setv(ref, "OriginalFileSize", output.stat().st_size)
        browser = clip.find(".//BrowserContentPath")
        browser.set("Value", browser.get("Value").removesuffix(".wav") + ".flac")
        setv(clip, "SampleRef/DefaultDuration", DROP_FRAMES)
        end = clip.findall("WarpMarkers/WarpMarker")[-1]
        end.set("BeatTime", str(DROP_BEATS))
        end.set("SecTime", str(DROP_FRAMES / rate))
    return save(root, als.Ids(ls), project, "Drop A")


def package_drop(dry):
    project = OUT / "Blind Corner Drop Project"
    drop = write_drop(dry, project)
    check_sum(drop, MUSIC / "premaster.wav", DROP_START, DROP_FRAMES)
    guide = project / "Drop A.txt"
    shutil.copyfile(Path(__file__).with_name(guide.name), guide)
    stems = [project / "Samples/Imported" / f"{PARTS[k][0]}.flac" for k in STEMS]
    archive(project, [drop, guide, *stems], OUT / "drop.zip")
    print("Matched bars 33–40 and wrote", OUT / "drop.zip")


def package():
    score = json.loads((MUSIC / "score.json").read_text())
    project = OUT / "Blind Corner Project"
    midi = write_set(score, project)
    check_notes(als.load_als(midi), score)
    notes = project / "MIDI"
    notes.mkdir(exist_ok=True)
    files = [midi]
    for index, key in enumerate(score["tracks"], 1):
        target = notes / f"{index:02d} {PARTS[key][0]}.mid"
        shutil.copyfile(MUSIC / f"midi/{key}.mid", target)
        files.append(target)
    for name in ("From Scratch.txt", "Stems.txt"):
        shutil.copyfile(Path(__file__).with_name(name), project / name)
    archive(project, [*files, project / "From Scratch.txt"], OUT / "session.zip")
    print("Matched the score and wrote", OUT / "session.zip", flush=True)
    dry, wet = write_stems(score, project, MUSIC / "stems")
    check_sum(dry, MUSIC / "premaster.wav")
    package_drop(dry)
    stems = [project / "Samples/Imported" / f"{PARTS[k][0]}.wav" for k in STEMS]
    archive(project, [dry, wet, project / "Stems.txt", *stems], OUT / "blind-corner-stems.zip")
    print("Matched the premaster and wrote", OUT / "blind-corner-stems.zip")


if __name__ == "__main__":
    package()
