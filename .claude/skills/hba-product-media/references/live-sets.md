# Live sets from JSON (scripts/make_live_set.py)

Writing the `.als` directly is faster and more exact than building a set by clicking: the preset, the
automation and the lane layout come out the same every time, and Live opens it ready to record.

## Spec

```json
{
  "product": "kick-stencil",                 // key in scripts/profiles.json
  "name": "Kick Stencil Demo - Neuro",       // set file name; also Live's window title
  "bpm": 172, "bars": 16,
  "window": [1240, 580],              // plug-in window position (pt); right half of a 2560x1440 display
  "laneHeight": 150,
  "tracks": [{
    "kind": "midi",                   // or "audio"
    "name": "Kick Stencil", "color": 20,
    "preset": "01-neuro-core-52",     // products/<slug>/presets/<preset>.json, or a .json path (relative to this set file); omit for a plain track
    "state": {"refBassMode": "0"},    // plug-in values to override, as the plug-in stores them (real units/indices)
    "bundle": {"steps": []},          // Kick Stencil only: keys in the KickStencilStateJson bundle (pitchCurve, ampCurve, slots, steps)
    "params": {"punchAmt": 0.72},     // what the set automates: normalised 0..1 start values
    "automation": {"punchAmt": [[0, 0.45], [32, 0.95], [64, 0.9]]},   // [beat, normalised value]
    "lanes": ["punchAmt"],            // lanes to unfold under the track, in order
    "notes": [[0, 7.6, 41, 0.92]],    // MIDI clip: [beat, length, key, velocity 0..1]; [] = empty clip
    "clip": "Seq · Neuro Core 52",
    "stem": "~/.cache/hba-media/stems/stem-reese.wav", "loop": false,   // audio tracks
    "gain": 1.0,
    "sidechain": "Kick"               // key the device from the set's track of that name, post FX (needs a device)
  }]
}
```

A track with `preset` (or `state` alone) gets the product's device. `sidechain` switches the device's sidechain on
and routes it from another track of the set, written the way Live saves it: Target
`AudioIn/Track.<that track's Id>/PostFxOut`, the track's name and "Post FX" as the display strings. Live delay-compensates
the key against the plug-in's latency. In Live the device's sidechain section shows the track and "Post FX". Paths may use `~`; quote the project dir
because "Demo Project" has a space. Several tracks are fine: Strike Body used one
instance per drum voice (several MIDI tracks), Tract Form a bass track over a drum stem on an audio track.

## What the script does

- Starts from Live's DefaultLiveSet template, keeps its return tracks and main track, and builds each track from
  the template's MIDI/audio track.
- Copies the plug-in device from a Live-saved QA set (`qaSets` in profiles.json; one per product) and rewrites
  its VST3 ProcessorState: `'VC2!' + uint32 length + APVTS XML + JUCE private data`. The XML gets every PARAM of
  the preset (from `preset2state`), the preset name attribute, and per-product extras (profiles.json).
- Adds a ParameterList entry per automated parameter. Live's `ParameterId` for a JUCE parameter is
  `String::hashCode(paramID) & 0x7fffffff`; an entry with `ParameterId -1` is silently ignored.
- Writes AutomationEnvelopes and AutomationLanes. A lane's `SelectedEnvelope` is the parameter's index in
  `params` plus the device's lane offset: 1 for most, 4 when the plug-in has a sidechain bus (Pole Field, Kick Stencil,
  Prism Vein), because Device On and the sidechain entries come first. The first lane is the track's own row.
- Copies MIDI clips from the Tract Form QA set and audio clips from the Livecut Redux QA set as templates; an
  audio clip is warped to the set tempo from the stem's real length.
- Sets tempo (including the main track's tempo envelope), the 16-bar time selection, Arrangement view, and gives
  every automation target, pointee and `ControllerTargets.N` a unique Id (Live rejects the set with
  "non-unique Pointee IDs" otherwise; the script checks before writing).

## preset2state

`scripts/build_preset2state.sh <slug>` rebuilds the product's core library from the current sources and compiles
`scripts/preset2state/<slug>.cpp` into `~/.cache/hba-media/bin/preset2state-<slug>`. It prints `@meta` rows
(`@name`, plus `@bank`, `@matrix`, `@laneNCurve`, `@bundle`, `@mask` depending on the product) and then
`key<TAB>value<TAB>display name` for every parameter. For a new product, copy the closest file and use that
product's own preset parser and param spec table; the build script finds the namespace from `core/include/<ns>`.
If a product's API changes (Subprint's curve serialiser moved to `hba::core::serialiseCurveJson`), fix the .cpp.

## A product with no QA set

Clone another studio device and swap the class ID. Every studio VST3 class ID is
`ABCDEF01-9182FAEB-48626D75-xxxxxxxx`; read the plug-in's from
`~/Library/Audio/Plug-Ins/VST3/<Name>.vst3/Contents/Resources/moduleinfo.json` ("Audio Module Class" CID) and set
in profiles.json: `vst3` (the name Live shows), `root` (the processor's APVTS state type, from its
`AudioProcessorValueTreeState` constructor), `nameAttr` (the preset-name property), `laneOffset` (4 if it has a
sidechain bus, else 1), `cloneFrom` and `cid`. Live stores the CID as four signed int32s on both the device's `Uid` and its stored
`Vst3Preset/Uid`; the script sets both. Prism Vein was made this way from Pole Field and loaded first time. For an
instrument, clone an instrument (Tract Form) so the device lands on a MIDI track with the right bus layout.
A renamed product's QA set still holds its former name and class ID, so clone that device the same way (Subprint from
Lineage, Kick Stencil from Datum).

## State quirks per product

- Pole Field: clear `imprintData`/`imprintName*` (session data from the QA set); 2.x state is `modMatrix`, `macroNames` and a
  `PoleFieldModCurves` child (see products.md), and `dropUnknownParams` strips 1.x PARAMs.
- Cutline: `grooveBank` holds the serialised groove bank; 4.0 state carries `kit="1"`, without which a session with
  no `keysMode` PARAM loads with Keys off (profiles.json sets it).
- Torus Glide: `TorusGlideMatrix@json`, `TorusGlideModCurves@lane1Curve..lane4Curve` (the Motion modulators), and
  the routes and macro names as the root's `modMatrix` and `macroNames` attributes; strip the old `TorusGlideCurves`.
- Strike Body: the root may be self-closing; missing PARAMs are added.
- Subprint: `SubprintCurves@laneNCurve`.
- Kick Stencil: `KickStencilStateJson` holds the kick's curves, the kit and the pattern (not the parameters: `state`
  overrides those on its own).
- Prism Vein: synthesised root `PrismVein` with `PrismVeinState="2"`, `PrismVeinPresetName`, `chords`, `modMatrix`,
  `macroNames` and a `PrismVeinModCurves` child (the v2 state; see products.md).
