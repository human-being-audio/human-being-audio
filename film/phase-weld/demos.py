"""The walkthrough's Live sets. Bars and beats here count from zero; Live's display counts from one."""

import json
import sys

import numpy as np
import soundfile as sf

from lab import RATE, play
from live_set import WORK, Set
from weld_parts import CHORDS, STEMS, groove, loud

VOICE = WORK / "voice"
GREEN, AMBER, BLUE, ROSE, SAND = 20, 3, 23, 13, 1
# Only the move being shown does anything: no makeup gain, drive, glue, ducking or motion behind it.
STILL = dict(
    force=0,
    parting=0,
    subLock=0,
    subDuck=0,
    subGain=0,
    autoGain=0,
    drive=0,
    bodyGlue=0,
    transPunch=0,
    motion=0,
    mod1On=0,
    mod2On=0,
    mod3On=0,
    mod4On=0,
    mod5On=0,
    mod6On=0,
)


def write(name, audio):
    path = STEMS / f"{name}.wav"
    sf.write(path, audio, RATE, "PCM_24")
    return path


def cue(*names):
    """The narration cues as clips: {name: (seconds, wav)}."""
    table = {c["id"]: c for c in json.loads((VOICE / "cues.json").read_text())}
    read, rate = sf.read(VOICE / "read.wav")
    assert rate == RATE
    out = {}
    for n in names:
        a = read[round(table[n]["start"] * rate) : round(table[n]["end"] * rate)]
        fade = np.ones(len(a))
        fade[:240], fade[-480:] = np.linspace(0, 1, 240), np.linspace(1, 0, 480)
        a = a * fade
        out[n] = (len(a) / rate, write(f"voice-{n}", np.stack([a, a], 1) * 0.9))
    return out


def kick(name="PW Kick", preset="07-zero-deg-kick-sub-lock", lock=32, track=68, end=128):
    """Kicks as they fall, then locked from beat `lock`, then the whole track from beat `track`. A beat is 0.5 s."""
    s = Set(120.0, end + 8).start(name)
    n = end // 4 + 4
    parts = {k: write(f"{k}-long", a) for k, a in groove(n).items()}
    s.track("Kick", AMBER, [(0, parts["kick"], "Kick", end, 0)], 0.75)
    sub = s.track("Sub", GREEN, [(0, parts["sub"], "One long F", end, 0)], 0.75)
    for name, color, gain in (("Tops", SAND, 0.7), ("Pad", BLUE, 0.42), ("Keys", ROSE, 0.5)):
        s.track(name, color, [(track, parts[name.lower()], name, end - track, 0)], gain)
    s.phase_weld(sub, preset, STILL, {"subLock": [(0, 0), (lock, 0), (lock + 2, 1), (end, 1)]}, key="Kick")
    return s.save()


def kick_chapter():
    return kick("PW Kick Chapter", lock=44, track=96, end=168)


def rollers_set(name="PW Break"):
    """In bars: clash to 9, Force pulled left by 11, Delta from 22 to 28, the focus band closing from 30 to 33."""
    s = Set(171.428571, 160).start(name)
    b, r = STEMS / "break.wav", STEMS / "reese.wav"
    loop = [(0, 64), (64, 64), (128, 32)]
    s.track("Break", AMBER, [(at, b, "Break", n, 0) for at, n in loop], 0.62)
    bass = s.track("Reese", GREEN, [(at, r, "Reese", n, 0) for at, n in loop], 0.62)
    state = STILL | dict(
        sensitivity=8,
        spread=0.35,
        attackMs=1,
        releaseMs=90,
        duckFloorDb=-24,
        focusLowHz=110,
        focusHighHz=14000,
        sineWeight=1,
        transWeight=1,
        noiseWeight=1,
        limit=0,
    )
    bar = 4
    s.phase_weld(
        bass,
        "26-neuro-break-carve",
        state,
        {
            "force": [(0, 0.5), (9 * bar, 0.5), (11 * bar, 0.05), (160, 0.05)],
            "deltaListen": [(0, 0), (22 * bar - 0.01, 0), (22 * bar, 1), (28 * bar - 0.01, 1), (28 * bar, 0), (160, 0)],
            "focusLowHz": [(0, 0.378), (30 * bar, 0.378), (33 * bar, 0.588), (160, 0.588)],
            "focusHighHz": [(0, 0.909), (30 * bar, 0.909), (33 * bar, 0.646), (160, 0.646)],
        },
        key="Break",
    )
    return s.save()


def magnet(name="PW Magnet"):
    """A held chord and a melody. Force to the right from beat 7, Delta at 40, the melody unheard from 44, drums at 80."""
    n = 112
    chord = loud(
        play(
            "hba-2x9", "43-saw-stack-cathedral", [(0, n - 0.1, k, 0.8) for k in (41, 53, 56, 60, 63, 67, 72, 75, 79)], n
        ),
        -20,
    )
    tune = [72, 79, 84, 80, 75, 72, 77, 79]
    notes = [(i + (0.5 if i % 4 == 3 else 0), 0.4, tune[i % 8], 0.95) for i in range(n - 1)]
    melody = loud(play("vitrelith", "26-velvet-kalimba-pluck", notes, n), -18)
    s = Set(120.0, n).start(name)
    lead = s.track("Melody", AMBER, [(0, write("melody", melody), "Melody", n, 0)], 0.8)
    s.volume(lead, [(0, 0.8), (43, 0.8), (44, 0.0003162277571), (n, 0.0003162277571)])
    held = s.track("Chord", GREEN, [(0, write("chord", chord), "One held chord", n, 0)], 0.8)
    parts = groove(16)
    for label, color, gain in (("Kick", SAND, 0.5), ("Tops", BLUE, 0.6)):
        s.track(label, color, [(80, write(f"{label.lower()}-short", parts[label.lower()]), label, n - 80, 0)], gain)
    state = STILL | dict(
        attractCeilDb=12,
        magnetHarm=1,
        magnetGlue=0,
        sensitivity=8,
        spread=0,
        releaseMs=90,
        attackMs=1,
        focusLowHz=250,
        focusHighHz=6000,
        transWeight=1,
        noiseWeight=1,
        limit=0,
    )
    s.phase_weld(
        held,
        "19-sympathetic-harmonic-weld",
        state,
        {
            "force": [(0, 0.5), (7, 0.5), (11, 1), (n, 1)],
            "deltaListen": [(0, 0), (39.99, 0), (40, 1), (n, 1)],
            "outputGain": [(0, 24 / 36), (39.99, 24 / 36), (40, 30 / 36), (n, 30 / 36)],
        },
        key="Melody",
    )
    return s.save()


PAD = STILL | dict(
    sensitivity=24,
    partWidth=1.25,
    focusLowHz=150,
    focusHighHz=9000,
    partFreqHz=220,
    stereoLink=1,
    transWeight=1,
    noiseWeight=1,
    sineWeight=1,
    spread=1,
    releaseMs=280,
    attackMs=8,
)


def voice(name="PW Voice"):
    """The narrator over a pad: as it is, under Live's Compressor, then beside Phase Weld. 1 beat is 0.5 s."""
    c = cue("voice1", "voice2", "voice3", "voice4", "voice5")
    at = {"voice1": 4.0}
    at["voice2"] = np.ceil((at["voice1"] + c["voice1"][0] * 2 + 3) / 4) * 4
    at["voice3"] = np.ceil((at["voice2"] + c["voice2"][0] * 2 + 5) / 4) * 4
    at["voice4"] = at["voice3"] + c["voice3"][0] * 2 + 5
    at["voice5"] = at["voice4"] + c["voice4"][0] * 2 + 4
    total = int(np.ceil((at["voice5"] + c["voice5"][0] * 2 + 6) / 4) * 4)
    s = Set(120.0, total).start(name)
    s.track("Voice", AMBER, [(at[k], c[k][1], "Voice", None, 0) for k in at], 0.9, 80)
    pad = write(
        "bed",
        loud(
            play(
                "hba-2x9",
                "47-formant-choir-drift",
                [(b * 8, 7.9, k, 0.8) for b in range(total // 8 + 1) for k in CHORDS[b % 4]],
                total + 8,
            ),
            -24,
        ),
    )
    cut1, cut2 = at["voice2"] - 1, at["voice3"] - 1
    s.track("Pad", BLUE, [(0, pad, "Pad", cut1, 0)], 1.0, 60)
    ducked = s.track("Pad + Compressor", ROSE, [(cut1, pad, "Pad, ducked", cut2 - cut1, cut1 / 2)], 1.0, 60)
    parted = s.track("Pad + Phase Weld", GREEN, [(cut2, pad, "Pad, parted", total - cut2, cut2 / 2)], 1.0, 60)
    s.ducker(ducked, "Voice")
    s.phase_weld(
        parted,
        "01-stereo-parting-halo",
        PAD | dict(force=-0.3, parting=1),
        {
            "parting": [(0, 1), (at["voice4"] + 3, 1), (at["voice4"] + 5, 0.35), (at["voice4"] + 7, 1), (total, 1)],
        },
        key="Voice",
    )
    (WORK / "voice-times.json").write_text(json.dumps(dict(at=at, cuts=[cut1, cut2], beats=total)))
    return s.save()


def peers(name="PW Peers", linked=True):
    """One voice on bus 1, a pad and keys that both follow it. No sidechain is routed. Unlinked, it is all to click."""
    c = cue("peer1", "peer2")
    at = {"peer1": 4.0}
    at["peer2"] = at["peer1"] + c["peer1"][0] * 2 + 3
    total = int(np.ceil((at["peer2"] + c["peer2"][0] * 2 + 12) / 4) * 4)
    s = Set(120.0, total).start(name)
    v = s.track("Voice", AMBER, [(at[k], c[k][1], "Voice", None, 0) for k in at], 0.9, 80)
    s.phase_weld(v, "01-stereo-parting-halo", STILL | dict(mix=0 if linked else 1, peerSendBus=int(linked), peerRole=4))
    pad, keys = STEMS / "bed.wav", STEMS / "keys.wav"
    for n, col, wav, gain in (("Pad", BLUE, pad, 1.0), ("Keys", GREEN, keys, 0.7)):
        t = s.track(n, col, [(0, wav, n, min(total, 128), 0)], gain, 80)
        s.phase_weld(t, "01-stereo-parting-halo", PAD | dict(force=-0.3, parting=1, triggerSource=2 if linked else 0))
    (WORK / "peer-times.json").write_text(json.dumps(dict(at=at, beats=total)))
    return s.save()


def peer_clicks():
    return peers("PW Peer Clicks", linked=False)


def setup(name="PW Start"):
    """Kick and bass with nothing on them, ready for the first steps."""
    s = Set(120.0, 64).start(name)
    s.track("Kick", AMBER, [(0, STEMS / "kick.wav", "Kick", 64, 0)], 0.75, 110)
    s.track("Bass", GREEN, [(0, STEMS / "sub.wav", "Bass", 64, 0)], 0.75, 110)
    return s.save()


if __name__ == "__main__":
    makers = dict(
        kick=kick,
        kick2=kick_chapter,
        rollers=rollers_set,
        magnet=magnet,
        voice=voice,
        peers=peers,
        clicks=peer_clicks,
        setup=setup,
    )
    for name in sys.argv[1:] or makers:
        print(makers[name]())
