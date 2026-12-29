"""Write Live 12 sets for the walkthroughs: unwarped audio clips, notes, a studio plug-in, Live's Compressor and their
automation.

The device and the track come from a set Live 12.2.7 saved with Phase Weld 1.2.1 in it (`template2.als`), the clips and
the sidechained Compressor from the factory song "Patience". Nothing here drives Live.
"""

import copy
import gzip
import json
import re
import shutil
import subprocess
import xml.etree.ElementTree as ET
from pathlib import Path

import soundfile as sf

FILM = Path(__file__).resolve().parents[1]
WORK = Path.home() / ".cache/hba-media/work/phase-weld"
TEMPLATE = WORK / "template Project/template2.als"
SONG = Path(
    "/Applications/Ableton Live 12 Suite.app/Contents/App-Resources/Core Library/Lessons/Demo Songs/"
    "Chuck Sutton - Patience (Live 12 Suite Demo).als"
)
TOOLS = Path.home() / ".cache/hba-media/bin"
# Each product's name in Live, its session's root element and the attribute that holds the preset's name, and the class
# ID its bundle's moduleinfo.json gives, where it is not the template's own.
PRODUCTS = {
    "phase-weld": ("Phase Weld", "PhaseWeld", "PhaseWeldPresetName", None),
    "prism-vein": ("Prism Vein", "PrismVein", "PrismVeinPresetName", "ABCDEF019182FAEB48626D755072766E"),
    "backplane": ("Backplane", "Backplane", "BackplanePresetName", "ABCDEF019182FAEB48626D75426B706C"),
}


def read(path):
    return ET.fromstring(gzip.decompress(Path(path).read_bytes()))


def parameter_id(key):
    h = 0
    for c in key:
        h = (31 * h + ord(c)) & 0xFFFFFFFF
    return h & 0x7FFFFFFF


class Set:
    curve_count = 6

    def __init__(self, bpm, beats, work=WORK):
        self.work = work
        self.root = read(TEMPLATE)
        self.live = self.root.find("LiveSet")
        self.bpm, self.beats = bpm, beats
        self.next = 90000
        song = read(SONG)
        self.clip = next(c for c in song.iter("AudioClip") if c.find("IsWarped").get("Value") == "false")
        self.compressor = next(
            c for c in song.iter("Compressor2") if c.find("SideChain/OnOff/Manual").get("Value") == "true"
        )
        self.room = next(song.iter("Reverb"))
        self.midi = next(t for t in song.iter("MidiTrack") if t.find(".//MidiClip") is not None)
        tracks = self.live.find("Tracks")
        self.blank = copy.deepcopy(tracks.find("AudioTrack"))
        self.weld = copy.deepcopy(self.blank.find(".//PluginDevice"))
        devices = self.blank.find("DeviceChain/DeviceChain/Devices")
        for d in list(devices):
            devices.remove(d)
        for t in tracks.findall("AudioTrack"):
            tracks.remove(t)
        self.tracks, self.names = tracks, {}

    def fresh(self, element):
        for e in element.iter():
            if e.get("Id") and (
                e.tag.endswith("Target") or e.tag.startswith("ControllerTargets") or e.tag == "Pointee"
            ):
                self.next += 1
                e.set("Id", str(self.next))
        return element

    def track(self, name, color, clips, gain=1.0, height=90):
        t = self.fresh(copy.deepcopy(self.blank))
        number = 200 + len(self.names)
        self.names[name] = number
        t.set("Id", str(number))
        t.find("Name/EffectiveName").set("Value", name)
        t.find("Name/UserName").set("Value", name)
        t.find("Color").set("Value", str(color))
        t.find("DeviceChain/Mixer/Volume/Manual").set("Value", str(gain))
        t.find("DeviceChain/AutomationLanes/AutomationLanes")[0].find("LaneHeight").set("Value", str(height))
        events = t.find("DeviceChain/MainSequencer/Sample/ArrangerAutomation/Events")
        for e in list(events):
            events.remove(e)
        for n, (start, wav, label, length, offset) in enumerate(clips):
            events.append(self.audio(n, start, Path(wav), label, color, length, offset))
        self.tracks.insert(len(self.names) - 1, t)
        return t

    def audio(self, n, start, wav, label, color, length=None, offset=0.0):
        """A clip at `start` beats, `length` beats long, read from `offset` seconds into the file."""
        info = sf.info(wav)
        seconds = info.frames / info.samplerate
        beats = length or (seconds - offset) * self.bpm / 60
        c = copy.deepcopy(self.clip)
        c.set("Id", str(n))
        c.set("Time", repr(float(start)))
        c.find("CurrentStart").set("Value", repr(float(start)))
        c.find("CurrentEnd").set("Value", repr(float(start + beats)))
        end = min(seconds, offset + beats * 60 / self.bpm)
        for key, value in dict(
            LoopStart=offset, LoopEnd=end, StartRelative=0, OutMarker=seconds, HiddenLoopStart=0, HiddenLoopEnd=seconds
        ).items():
            c.find(f"Loop/{key}").set("Value", repr(float(value)))
        c.find("Name").set("Value", label)
        c.find("Color").set("Value", str(color))
        ref = c.find("SampleRef/FileRef")
        ref.find("RelativePathType").set("Value", "3")
        ref.find("RelativePath").set("Value", f"Samples/Imported/{wav.name}")
        ref.find("Path").set("Value", str(self.folder / "Samples/Imported" / wav.name))
        ref.find("LivePackName").set("Value", "")
        ref.find("LivePackId").set("Value", "")
        ref.find("OriginalFileSize").set("Value", str(wav.stat().st_size))
        ref.find("OriginalCrc").set("Value", "0")
        c.find("SampleRef/DefaultDuration").set("Value", str(info.frames))
        c.find("SampleRef/DefaultSampleRate").set("Value", str(info.samplerate))
        self.files.add(wav)
        return c

    def notes(self, name, color, notes, beats, label, target=None, height=90):
        """A MIDI track whose notes, (beat, length, key), play the plug-in on the track named `target`, or its own. No label, no clip."""
        t = copy.deepcopy(self.midi)
        t.find("DeviceChain/Mixer/Sends")[:] = copy.deepcopy(self.blank.find("DeviceChain/Mixer/Sends"))[:]
        self.fresh(t)
        number = 200 + len(self.names)
        self.names[name] = number
        t.set("Id", str(number))
        t.find("TrackGroupId").set("Value", "-1")
        t.find("TrackUnfolded").set("Value", "true")
        for mark in t.iter("IsContentSelectedInDocument"):
            mark.set("Value", "false")
        t.find("Name/EffectiveName").set("Value", name)
        t.find("Name/UserName").set("Value", name)
        t.find("Color").set("Value", str(color))
        t.find("DeviceChain/AutomationLanes/AutomationLanes")[0].find("LaneHeight").set("Value", str(height))
        for box in ("DeviceChain/DeviceChain/Devices", "AutomationEnvelopes/Envelopes", "TakeLanes/TakeLanes"):
            if (found := t.find(box)) is not None:
                found[:] = []
        clip = copy.deepcopy(next(self.midi.iter("MidiClip")))
        for slot in t.iter("ClipSlot"):
            if (value := slot.find("ClipSlot/Value")) is not None:
                value[:] = []
        events = t.find("DeviceChain/MainSequencer/ClipTimeable/ArrangerAutomation/Events")
        events[:] = [clip] if label else []
        clip.set("Id", "0")
        clip.set("Time", "0")
        for key, value in dict(CurrentStart=0, CurrentEnd=beats).items():
            clip.find(key).set("Value", repr(float(value)))
        for key, value in dict(
            LoopStart=0, LoopEnd=beats, StartRelative=0, OutMarker=beats, HiddenLoopStart=0, HiddenLoopEnd=beats
        ).items():
            clip.find(f"Loop/{key}").set("Value", repr(float(value)))
        clip.find("Loop/LoopOn").set("Value", "false")
        clip.find("Name").set("Value", label)
        clip.find("Color").set("Value", str(color))
        clip.find("Envelopes/Envelopes")[:] = []
        keys = clip.find("Notes/KeyTracks")
        keys[:] = []
        count = 0
        for n, key in enumerate(sorted({k for _, _, k in notes})):
            row = ET.SubElement(keys, "KeyTrack", Id=str(n))
            held = ET.SubElement(row, "Notes")
            for at, length, _ in (note for note in notes if note[2] == key):
                count += 1
                ET.SubElement(
                    held,
                    "MidiNoteEvent",
                    Time=repr(float(at)),
                    Duration=repr(float(length)),
                    Velocity="100",
                    OffVelocity="64",
                    NoteId=str(count),
                )
            ET.SubElement(row, "MidiKey", Value=str(key))
        clip.find("Notes/PerNoteEventStore/EventLists")[:] = []
        clip.find("ScaleInformation/Root").set("Value", "5")  # F minor, as every part here is
        clip.find("Notes/NoteIdGenerator/NextId").set("Value", str(count + 1))
        if target:
            out = t.find("DeviceChain/MidiOutputRouting")
            out.find("Target").set("Value", f"MidiOut/Track.{self.names[target]}/DeviceIn.0.0")
        self.tracks.insert(len(self.names) - 1, t)
        return t

    def key(self, device, source):
        device.find("SideChain/OnOff/Manual").set("Value", "true")
        route = device.find("SideChain/RoutedInput/Routable")
        route.find("Target").set("Value", f"AudioIn/Track.{self.names[source]}/PostFxOut")
        number = list(self.names).index(source) + 1
        route.find("UpperDisplayString").set("Value", f"{number}-{source}")
        route.find("LowerDisplayString").set("Value", "Post FX")

    def phase_weld(self, track, preset, state, automation=None, key=None, window=(620, 215)):
        return self.plug_in("phase-weld", track, preset, state, automation, key, window)

    def plug_in(
        self, product, track, preset, state, automation=None, key=None, window=(620, 215), routes=None, extra=None
    ):
        """`state` in the plug-in's own units, `automation` normalised: {id: [(beat, 0..1)]}."""
        title, tag, title_key, class_id = PRODUCTS[product]
        presets = FILM.parent / "products" / product / "presets"
        d = self.fresh(copy.deepcopy(self.weld))
        d.set("Id", str(len(track.find("DeviceChain/DeviceChain/Devices"))))
        info = d.find("PluginDesc/Vst3PluginInfo")
        info.find("WinPosX").set("Value", str(window[0]))
        info.find("WinPosY").set("Value", str(window[1]))
        if class_id:
            info.find("Name").set("Value", title)
            for uid in info.iter("Uid"):
                for n in range(4):
                    word = int(class_id[8 * n : 8 * n + 8], 16)
                    uid.find(f"Fields.{n}").set("Value", str(word - (1 << 32) if word >> 31 else word))
        out = subprocess.run(
            [TOOLS / f"preset2state-{product}", presets / f"{preset}.json"],
            capture_output=True,
            text=True,
            check=True,
        ).stdout
        rows = [r.split("\t") for r in out.splitlines() if r]
        meta = {r[0][1:]: r[1] for r in rows if r[0][0] == "@"}
        values = {r[0]: r[1] for r in rows if r[0][0] != "@"}
        names = {r[0]: r[2] for r in rows if r[0][0] != "@"}
        unknown = set(state) - set(values)
        assert not unknown, unknown
        values |= {k: str(v) for k, v in state.items()}
        stored = info.find(".//ProcessorState")
        blob = bytes.fromhex("".join(stored.text.split()))
        i, j = blob.find(b"<?xml"), blob.find(b"</PhaseWeld>") + 12
        root = ET.Element(tag) if class_id else ET.fromstring(blob[i:j])
        root.set(title_key, meta["name"])
        programs = (presets / "programs.txt").read_text().split()
        root.set("hostProgram", str([p.removesuffix(".json") for p in programs].index(preset)))
        root.set("modMatrix", meta["modMatrix"] if routes is None else json.dumps(routes))
        if "lutCurve" in meta:
            root.set("lutCurve", meta["lutCurve"])
        root.set("macroNames", meta["macroNames"].replace("\\n", "\n"))
        for lane in range(1, self.curve_count + 1):
            root.set(f"lane{lane}Curve", meta[f"lane{lane}Curve"])
        for k, v in (extra or {}).items():
            root.set(k, v)
        held = {p.get("id"): p for p in root.findall("PARAM")}
        for k, v in values.items():
            (held[k] if k in held else ET.SubElement(root, "PARAM", id=k)).set("value", v)
        self.fit(track, d, root, names, automation)
        if key:
            self.key(d, key)
        return d

    def fit(self, track, d, root, names, automation=None):
        """The device `d` on `track`, holding `root` as its session, with its automated parameters in view."""
        stored = d.find("PluginDesc/Vst3PluginInfo").find(".//ProcessorState")
        blob = bytes.fromhex("".join(stored.text.split()))
        end = int.from_bytes(blob[4:8], "little") + 8
        xml = ('<?xml version="1.0" encoding="UTF-8"?> ' + ET.tostring(root, encoding="unicode")).encode()
        text = (blob[:4] + len(xml).to_bytes(4, "little") + xml + blob[end:]).hex().upper()
        stored.text = "\n" + "\n".join(text[k : k + 80] for k in range(0, len(text), 80)) + "\n"
        plist = d.find("ParameterList")
        proto = copy.deepcopy(plist[0])
        for p in list(plist):
            plist.remove(p)
        track.find("DeviceChain/DeviceChain/Devices").append(d)
        for n, (k, points) in enumerate((automation or {}).items()):
            p = self.fresh(copy.deepcopy(proto))
            p.set("Id", str(n))
            p.find("ParameterName").set("Value", names[k])
            p.find("ParameterId").set("Value", str(parameter_id(k)))
            p.find("VisualIndex").set("Value", str(n))
            p.find("ParameterValue/Manual").set("Value", str(points[0][1]))
            plist.append(p)
            self.automate(track, p.find("ParameterValue/AutomationTarget").get("Id"), points)

    def hear(self, track, source, output):
        """An audio track that plays one of a plug-in's extra outputs, by its number, as it arrives."""
        route = track.find("DeviceChain/AudioInputRouting")
        route.find("Target").set("Value", f"AudioIn/Track.{self.names[source]}/DeviceOut.0.S{output}")
        for mark in track.iter("MonitoringEnum"):
            mark.set("Value", "0")

    def reverb(self, track, decay):
        """Live's own Reverb, dry until its mix is automated."""
        d = self.fresh(copy.deepcopy(self.room))
        d.set("Id", str(len(track.find("DeviceChain/DeviceChain/Devices"))))
        d.find("DecayTime/Manual").set("Value", str(decay))
        d.find("MixDirect/Manual").set("Value", "0")
        track.find("DeviceChain/DeviceChain/Devices").append(d)
        return d

    def ducker(self, track, key, threshold=0.03, ratio=6.0, attack=8.0, release=420.0):
        d = self.fresh(copy.deepcopy(self.compressor))
        d.set("Id", str(len(track.find("DeviceChain/DeviceChain/Devices"))))
        for k, v in dict(Threshold=threshold, Ratio=ratio, Attack=attack, Release=release, Gain=0, DryWet=1).items():
            d.find(f"{k}/Manual").set("Value", str(v))
        d.find("GainCompensation").find("Manual").set("Value", "false")
        self.key(d, key)
        track.find("DeviceChain/DeviceChain/Devices").append(d)
        return d

    def automate(self, track, target, points, event="FloatEvent"):
        box = track.find("AutomationEnvelopes/Envelopes")
        env = ET.SubElement(box, "AutomationEnvelope", Id=str(len(box)))
        ET.SubElement(ET.SubElement(env, "EnvelopeTarget"), "PointeeId", Value=target)
        auto = ET.SubElement(env, "Automation")
        events = ET.SubElement(auto, "Events")
        show = (lambda v: str(v).lower()) if event == "BoolEvent" else (lambda v: repr(float(v)))
        ET.SubElement(events, event, Id="0", Time="-63072000", Value=show(points[0][1]))
        for n, (at, v) in enumerate(points, 1):
            ET.SubElement(events, event, Id=str(n), Time=repr(float(at)), Value=show(v))
        view = ET.SubElement(auto, "AutomationTransformViewState")
        ET.SubElement(view, "IsTransformPending", Value="false")
        ET.SubElement(view, "TimeAndValueTransforms")

    def volume(self, track, points):
        self.automate(track, track.find("DeviceChain/Mixer/Volume/AutomationTarget").get("Id"), points)

    def start(self, name):
        self.folder, self.files, self.name = self.work / f"{name} Project", set(), name
        return self

    def save(self):
        main = self.live.find("MainTrack")
        tempo = main.find("DeviceChain/Mixer/Tempo")
        tempo.find("Manual").set("Value", repr(self.bpm))
        target = tempo.find("AutomationTarget").get("Id")
        for env in main.iter("AutomationEnvelope"):
            if env.find("EnvelopeTarget/PointeeId").get("Value") == target:
                for e in env.find("Automation/Events"):
                    e.set("Value", repr(self.bpm))
        for k, v in dict(LoopStart=0, LoopLength=self.beats, LoopOn="false", CurrentTime=0).items():
            self.live.find(f"Transport/{k}").set("Value", str(v))
        self.live.find("TimeSelection/AnchorTime").set("Value", "0")
        self.live.find("TimeSelection/OtherTime").set("Value", str(self.beats))
        self.live.find("NextPointeeId").set("Value", str(self.next + 1000))
        xml = ET.tostring(self.root, encoding="utf-8")
        ids = re.findall(rb'<(?:\w*Target|ControllerTargets\.\d+|Pointee) Id="(\d+)"', xml)
        assert len(ids) == len(set(ids)), "duplicate pointee ids"
        (self.folder / "Ableton Project Info").mkdir(parents=True, exist_ok=True)
        samples = self.folder / "Samples/Imported"
        samples.mkdir(parents=True, exist_ok=True)
        for f in self.files:
            shutil.copyfile(f, samples / f.name)
        path = self.folder / f"{self.name}.als"
        path.write_bytes(gzip.compress(b'<?xml version="1.0" encoding="UTF-8"?>\n' + xml))
        return path
