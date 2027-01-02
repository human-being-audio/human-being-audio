// Cutline's manual: its pages and every parameter, as products/cutline's code makes them
// (core/include/cl/params.h, groove.h and pattern.h, engine/src and engine/include/cl, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Cutline is a drum machine and sequencer. You write a beat on eight lanes, in steps of three layers (Core, Groove and Detail); each lane plays a drum Cutline synthesises itself, and the same beat goes out as MIDI to any drum instrument you play it into. Four scenes, A to D, each hold a pattern of up to four bars and a fill you draw by hand.",
    "The grid is what plays. Nothing in playback is random: Density brings the layers in, Core first, and every step is drawn where it lands and as tall as the velocity it sends. A PLAY pad performs repeats, rolls and drops locked to the grid, and a MIDI slicer plays your own chords through a gate of steps.",
  ],
  quickStart: [
    "Cutline comes as a VST3, a CLAP, an Audio Unit, an AAX Native plugin and a standalone app. In Pro Tools on Mac or Windows, insert Cutline on an instrument track. The VST3 and CLAP are instruments with MIDI in and MIDI out; the Audio Unit is a MIDI effect. It plays only while the host’s transport runs, and follows the host’s position and tempo.",
    "Route its MIDI to a drum instrument. In Ableton Live, put Cutline on a MIDI track; on the drum instrument’s track, set MIDI From to Cutline’s track, pick Cutline in the chooser under it, and set Monitor to In. In Logic Pro, insert Cutline in the MIDI FX slot of the drum instrument’s track. In Reaper, put Cutline before the drum instrument in the same track’s FX chain. In FL Studio, give Cutline a MIDI output port in its wrapper settings and set the drum instrument’s MIDI input port to the same number.",
    "On the Output page, pick the Kit map that matches the drum instrument, so each lane plays the right drum. Every note goes out on MIDI channel 1.",
    "Cutline’s own kit plays on its main audio output, with eight more to send lanes to: eight synthesised drums, one per lane, at −6 dB, each preset with a kit of its own. It plays by lane, so it sounds the same whatever the kit map. To hear only your drum instrument, turn Audition kit off on the Output page. The Audio Unit, a MIDI effect, makes no sound of its own, so in Logic the kit is silent.",
    "Press play in the host. A new Cutline plays scene A: kick on 1 and 3, snare on 2 and 4, and the closed hat on every eighth.",
    "Click the preset name to choose from 100 factory presets, including 19 for the MIDI Slicer. To change just the beat in the current scene, open Patterns on the stage. Click an empty step to draw it with the brush’s layer, and drag along a lane to paint.",
    "Try Pirate Reply with Cutline’s own kit. Turn Raid to bring out the second percussion part as the first fades back. For an external instrument, hold a chord on Slicer: Folding Fan and raise Cascade to spread the notes and lengthen their gates.",
    "Strike a lane from the pads on the Play page to hear its drum, with the transport stopped too; its note goes out as well.",
    "Drag MIDI or WAV from the stage’s bottom right corner onto a track to take the scene as a clip.",
  ],
  examples: [
    {
      title: "Walk the hat accent across a two-bar break",
      preset: "Liquid",
      setup:
        "A straight hat pattern has started to sound predictable. Give the closed hat a five-step loop against scene A’s 32 steps. Cutline’s own kit lets you hear the result with no second instrument.",
      steps: [
        "Loop the first two bars in Live at 172 BPM. In Groove, set Swing to 0% and leave Rate at 1×. Solo the closed hat using S beside its lane.",
        "On that lane, keep step 3 and clear steps 1, 2, 4 and 5. Right-click the lane name and set its loop to 5 steps. Watch the lit hits on steps 3, 8 and 13 of bar one.",
        "Count again from one in the second bar. The accents now land on 2, 7 and 12. The lane starts over when the two-bar pattern wraps.",
        "Release solo. On Lanes set the hat’s Pocket to 5 ms late. Restore Swing to 18% and hear how the even-numbered steps slip further back.",
      ],
      listen:
        "Tap the snare through both bars. If the hat masks the second snare in bar one, select Closed Hat on Kit and lower its Level from −8 to −11 dB.",
      controls: ["scene", "seqRate", "swing", "voice5Level"],
    },
    {
      title: "Split a held chord into bass and stabs",
      preset: "Slicer: Neuro Bass + Stab",
      setup:
        "Write a two-bar answer to a drum break using one chord. Put Cutline VST3 on a MIDI track in Live and start with its own sound. Leave the break on a separate track.",
      steps: [
        "Start the transport in scene A and play MIDI 29, 53, 56 and 60 together. Hold MIDI is on, so the F minor chord keeps playing through the gate after you release it.",
        "On Slicer keep Bass / Stab and set Density to 0%. The lowest F follows the kick pattern on steps 1 and 11 of each bar. The upper notes skip step 1 even though its gate is lit.",
        "Raise Density to 50%. Listen for the extra bass hit on step 12 of bar two. The chord still answers on 4, 8, 11 and 13 of both bars.",
        "Click gate step 11 to clear it. The low note keeps its place. With Swing at 0%, shorten Gate to 15%. The bass on step 12 now ends just before the chord on step 13.",
      ],
      listen:
        "Solo Cutline and count the extra low hit before beat four. If that pair of bass notes crowds the snare, return Density to 0% and leave the chord rhythm intact.",
      controls: ["slicerStyle", "slicerLatch", "density", "gateLen"],
    },
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. The stage is the grid. Along its top are the scene letters A to D, the grid’s tools, and the Motion strip, whose MO1 and MO2 chips open the two modulators’ pages and whose Matrix chip opens the matrix. Along its foot are the seven stations (Groove, Fill, Lanes, Kit, Play, Slicer and Output), each with a line of what it is doing, and the MIDI and WAV drag-out. Click a station to open its page in the deck. Cutline opens on the Groove page at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size.",
    "The macro bar’s right end reads where the host is (“Bar 5.3”, or Stopped), the scene playing, the scene it is heading to, and Fill on a bar that fills. The top bar’s meter reads the kit on Main, not the lanes sent to other outputs. In the library, a preset’s strip is its rhythm: the notes of the first one and a half bars of its scene A at its own Density, sixteenth by sixteenth.",
  ],
  pages: [
    {
      title: "The grid",
      body: [
        "The grid shows the edited scene’s pattern: eight lanes of sixteen steps a bar, over one, two or four bars. Each lit step is drawn where its hits land (with Swing, Shift, nudge, the lane’s pocket, ratchets and flams) and as tall as the velocity it sends. Core is full ink, Groove lighter and Detail lightest. A step that Density, a mute or a solo silences is an outline, a fill step is in Cutline’s light, and the notes Cutline sends light up as they go out. Hover a step to read it, as in “Clap · 1.2.1 · Groove · vel 96 · on the grid”.",
        "Click an empty step to light it with the brush’s layer: Core at velocity 112, Groove at 96, Detail at 64. Drag along a lane to paint. On a lit step, click to clear it, drag sideways to erase it and every lit step you pass on the lane, or drag up and down for its velocity. Option-drag (Alt-drag on Windows and Linux) a lit step to nudge it, in 1/96 of a beat, up to a quarter beat either way. Option-click it for a flam: a grace hit 20 ms early and 40 softer. Shift-click it to step its ratchet through 2, 3 and 4 even hits and back to one. Right-click a step for its layer, ratchet, flam and nudge. Each press is one undo step.",
        "Left of the steps, each lane shows its name, its note, and its loop and pocket when it has them, with M and S to mute and solo it. The names follow the kit map. Click a name to open its drum on the Kit page (on the Lanes page, it picks that lane). Right-click it to loop the lane’s first 3, 5, 6, 7 or 12 steps, set its pocket 5 or 10 ms early or late, or reset the lane.",
        "Over the grid: the scenes A to D (the one the grid edits is underlined, the one playing has a dot, and one waiting to take over pulses), the pattern’s length (1, 2 or 4 bars; lengthening repeats the bars it has), Pattern or Fill (which the grid shows), the brush, Vary, Copy to next, Clear and Patterns. Vary writes three changes into the pattern’s last bar, moving, adding, removing or ornamenting Groove and Detail hits. The same pattern always gives the same variation, and Core steps, lane settings and the fill are left as they are. Copy to next copies the scene into the next one (D into A) and picks it. Clear empties the scene’s steps, or its fill in the Fill view. Patterns loads one of 120 factory beats into the scene, by category; in the Fill view it is Fills, with 17 fills.",
        "Under the lanes, the phrase strip shows the eight bars that hold the playing bar (sixteen with a fill every 16 bars), the pattern bar in each, and the bars that fill. MIDI and WAV, at the stage’s bottom right, hand the edited scene to the host: drag one onto a track. The clip starts at the pattern’s first bar and is as long as it takes to loop: the pattern’s bars, or with a fill every 2 to 16 bars, the whole cycle, so each fill is where it plays. MIDI is what the engine plays, with macros, routes, Motion and Shift. WAV is the kit playing it, every lane through Main and the Bus whatever its Output, as a 32-bit float stereo file at the host’s sample rate. Both play with the mod wheel and the pitch bend where they are when you drag. In MIDI Slicer mode the clip plays the chord you are holding. While the clip has no notes, as with no steps, no chord held or Clip Slice, the two are greyed and hand nothing over.",
      ],
    },
    {
      title: "Groove",
      body: [
        "Three pictures, picked by the tabs over them, each a control. Density draws how many hits a bar plays as Density rises, a step for each hit that comes in: Groove steps up to 50%, Detail steps above. Drag the handle along it. Swing draws one beat as played against straight, with the off-beat sixteenths moved late; drag the second sixteenth. Dynamics draws each written velocity against what it plays at, with the scene’s own velocities on the line; one handle sets Velocity and the other Dynamics.",
        "On the left, RATE plays the pattern at half, normal or double speed against the host. SCENES SWITCH sets when a scene picked on the stage’s letters takes over while the host plays: at once, or on the next 1/16, beat or bar. Stopped, it changes at once. On the right are Density, Swing, Dynamics, Velocity, Gate and Shift.",
      ],
      sections: ["Groove"],
    },
    {
      title: "Fill",
      body: [
        "Each scene has one fill, drawn by hand over the last 1, 2 or 4 beats of a bar (LENGTH). EVERY plays it every 2, 4, 8 or 16 bars, on the bars that are a multiple of that count from bar 1; it is Off until you pick one. Fill now plays it on every bar while it is on. A lane with nothing drawn in the fill keeps playing the pattern, and a fill’s steps play at any Density.",
        "The picture is the phrase as it will play: eight bars (sixteen when the fill is every 16 bars), each with the pattern bar that falls there and its fill where it fills. Click bar 2, 4, 8 or 16 to fill every that many bars, and the bar of the count in use to turn fills off. Draw the fill switches the grid to the fill, which shows the pattern’s last bar; Back to the pattern returns. A fill step has no layer and is drawn at velocity 96.",
      ],
      sections: ["Fill"],
    },
    {
      title: "Lanes",
      body: [
        "One drum at a time: pick it from the list on the left, or click its name on the grid. LANE sets it to play, muted or solo. The picture is the lane in exact time: every hit it plays across the pattern, where it lands and how hard. Drag its top band sideways to move the whole lane earlier or later, 1 ms at a time up to 20 ms, and drag the loop’s end for the loop’s length.",
        "Loop (steps) loops the lane’s first 3, 5, 6, 7 or 12 steps against the pattern, or follows the pattern. Pocket (ms) sets it 5 or 10 ms early or late. Note shows the note it sends: the kit map’s, or its own, set on the Output page. A lane’s loop, pocket, mute, solo and note belong to the scene.",
      ],
    },
    {
      title: "Kit",
      body: [
        "The Kit station opens a page for each lane’s drum, picked by the tabs over the picture, and one for the bus. ENGINE picks how the drum is made. Oscillator sweeps an oscillator down in pitch: Wave from sine to a driven square, FM from a modulator an octave up, and Click. Resonator strikes a body’s 24 modes: Material (drumhead, shell, pipe, plate, bar or bell), Strike from centre to rim, and Mallet from soft felt to a hard stick. Noise plays a band of noise over a tuned body: Color sets the band, Body the tone against the noise, Snap the attack against the tail. Metal sounds six square waves at a cymbal’s ratios through a band: Color, Ring and Noise. Clap plays bursts of filtered noise and a tail: Spread, Bursts (1 to 6) and Width.",
        "Every voice also has Pitch (its fundamental), Decay (the time it takes to fall 60 dB), Level, Sweep (how far above Pitch the hit starts, gliding back with Sweep time) and Pan. The picture is the next hit as it will play at full velocity, the macros, Motion and the controllers’ routes applied: its frequencies from the strike until it has died away (a quarter of a second for the shortest, several for the longest), with the pitch line falling from its sweep and the lines each engine sounds fading as the hit dies away. Drag the pitch line’s end for Decay (across) and Pitch (up and down), and its knee for Sweep time and Sweep. Through the bus filter sends the drum to the bus’s filter. New Kick (or the lane’s name) draws that lane a new voice, from what that drum can be, at the level the lane plays; New kit does it for all eight. Each is one undo step.",
        "The Bus tab is what every lane on Main plays through: the filter (low-pass or high-pass at 24 or 12 dB, band-pass, comb or vowel) for the voices sent to it, then Drive (a saturator, made up so the kit keeps its loudness), Glue (a compressor), Pump (the kick’s hit ducks every other voice) and two shelves. The picture is a quiet sine’s gain through the bus as it plays, at the host’s rate, for the voices sent through the filter and for the rest; drag the cutoff along the curve for Cutoff (across) and Resonance (up and down), and each shelf’s corner for its frequency and gain, which LOW, LOW FREQ, HIGH and HIGH FREQ also set. Kit level sets how loud the kit plays.",
        "Output, on each drum’s page, sends its lane to Main or to one of eight more stereo outputs, named after the lanes, in a VST3 or CLAP host that has the output switched on; otherwise the lane plays on Main, as every lane does in the app. A lane sent out skips the Bus, its filter, Drive, Glue, Pump and shelves, and the PLAY pad’s Drop filter; Kit level still sets it, and a kick sent out still ducks the lanes left on Main. The MIDI Slicer’s synth stays on Main.",
      ],
      sections: ["Kit", "Bus"],
    },
    {
      title: "Play",
      body: [
        "Pick a program and press the pad. While the host plays, the program starts on the next sixteenth; it lets go as soon as you do, and the pattern comes back in time, because its place always comes from the host. Hold keeps it engaged after you let go; double-click the pad to switch Hold. The pad names the program’s zones, and under them draws the notes Cutline sent over the last bar, one row per lane.",
        "Repeat loops the stretch of the pattern that starts on the sixteenth it engages: X picks 1, 1/2, 1/4 or 1/8 of a beat. Y moves the repeats over the bar: below the middle they fall, to a quarter of their velocity and an octave down at the bottom; above it they rise, from a third of their velocity and an octave down at the top, back to as played; at the middle they repeat as played. The pitch moves Cutline’s kit only; the velocity moves the MIDI too. Roll rolls one lane, the kick, snare or closed hat from the bottom up, at 1/8, 1/16, 1/16T or 1/32 across X, rising from velocity 72 to 120 through each bar; the other lanes keep playing. Density sets Density with X and Dynamics with Y while held. Rate plays the pattern at half, two thirds, one and a half or double speed across X; Y under 30% keeps only the kick and snare, and over 70% drops the kick. Drop’s four zones, left to right, are silence, the kick alone, the kick and snare, and everything but the kick; its Y sweeps a DJ filter over the kit, a low-pass down to 180 Hz below the open middle and a high-pass up to 3 kHz above it. Fill plays every bar’s fill while held: X ratchets each fill hit 1 to 4 times, and Y builds the fill from 30% of its velocity up to full.",
        "Click the pad and the keyboard plays it: 1 to 6 pick the program, the arrows move the puck (Shift moves it finely), and Return switches Hold; every other key goes to the host. Right-click the pad to learn a MIDI controller for X, Y or the program; the pad marks the controller it learned. Pad MIDI (C4 to F4) lets notes 60 to 65 on Cutline’s input engage Repeat to Fill while they are held, in Drums mode. XY TO CC sends the pad’s position as MIDI while it is engaged.",
        "Beside the pad, one pad per lane strikes its drum, from full velocity at the top to a quarter at the bottom, and shows the note it sends. A struck note lasts 120 ms and sounds with the transport stopped too. Under them, KEYS sets what notes played into Cutline do to its kit, in Drums mode: Lanes strikes the lane whose note it is; Pitch plays the Keys lane a semitone a key from C4; RND gives every key its own variation of it; Roll repeats it while the key is held, from 1/4 on C up to 1/128T on B, on the grid while the host plays; Flam plays a grace hit before it, 50 ms early on C closing to 6 ms on B. LANE picks the Keys lane. Keys play the kit only, never the MIDI output, and Pad MIDI’s notes are left to the pad.",
      ],
      sections: ["Play"],
    },
    {
      title: "MIDI Slicer",
      body: [
        "The Slicer station opens this page. Mode switches Cutline between Drums and MIDI Slicer. In MIDI Slicer, the notes you hold on Cutline’s input play through the gate, a row of up to 32 steps that takes the grid’s place on the stage, with the phrase they make drawn under it. The phrase is as long as the playing scene’s pattern, which the 1, 2 or 4 bars over the gate set, and the gate loops inside it. Drag the gate’s end for its length. Gate steps past the pattern’s end are dimmed: they do not play until the pattern is longer. Click a gate step to light it, click it again to clear it, drag up and down for its velocity, Shift-click to ratchet it, and Option-click to strum its chord. Option-drag it (Alt-drag on Windows and Linux) to nudge it early or late, or right-click it for its nudge, ratchet and strum.",
        "STYLE sets how the held notes play. Stab Chop plays every held note on each lit step, and strums a step only when it is flammed. Strum / Flam strums every step, up on beats 1 and 3 and down on 2 and 4. Break Arp plays one held note a step, lowest first. Bass / Stab plays the lowest held note on the kick lane’s hits and the others on the gate, except on the first step of each bar. Clip Slice replays the notes you played in, at their place in the bar, every bar, with Swing.",
        "The picture shows a chord strummed as the style plays it, against a sixteenth at the tempo; drag its handle for Strum. Hold MIDI keeps a chord after you let go. On the right are Strum, Gate, Swing, Dynamics, Density and Velocity; Density matters to Bass / Stab, whose bass follows the kick as Density plays it. On the PLAY pad in this mode, Repeat loops the phrase, Roll repeats the held notes, Rate and Drop’s silence work, and Density and Fill change nothing.",
      ],
      sections: ["Slicer"],
    },
    {
      title: "Output",
      body: [
        "KIT MAP picks the notes the eight lanes send. Live Rack / GM sends General MIDI drum notes. Strike Body plays its articulations, with kick and snare both on its Main note. Chromatic sends 36 to 43 (C2 to G2), for a sampler’s slices or an eight-pad rack. The other seven are laid out for the drum instruments they name. The keyboard shows each lane’s note: drag a lane’s dot along its row to give it its own note in this scene, and double-click it to go back to the kit map’s.",
        "Every note, CC and bend goes out on MIDI channel 1. Cutline does not pass the MIDI it receives on to the instrument. Bypassed, it ends every note it has sounding, then lets its input through; a drum of its own kit that was ringing does not carry on when it comes back. CC EVERY sets how often continuous MIDI goes out.",
        "Audition kit turns Cutline’s own sound on its audio outputs on or off: the kit (the Kit page), and in MIDI Slicer mode a small polyphonic synth for the chords. AUDITION sets its level. Shift is on this page too.",
      ],
      sections: ["Output"],
    },
    {
      title: "Motion",
      body: [
        "Two Motion modulators, each with its own page: open it from its chip on the stage’s Motion strip. Each is a shape over bars, locked to the host’s position: Sine, Triangle, Ramp up, Ramp down, Square, Steps or a drawn Custom curve, with a length from 32 bars to 1/32, Feel, Speed, Phase, Swing and Depth. SENDS also puts it out as MIDI: CC74, CC1, CC11, CC71, channel pressure or pitch bend. A send of zero is a CC value of 64, and pitch bend reaches a sixth of the bend range either way. Two modulators sending to the same place add. Sends go out only while the host plays; when it stops, the pitch bend goes back to centre.",
        "The matrix holds 32 routes. Its sources are the eight macros, the two modulators, the hit’s velocity, a random value drawn for every hit, and the mod wheel and pitch bend played in; its destinations are Density, Swing, Dynamics, Velocity, Gate, Shift and Strum, the modulators’ own Speed, Phase, Swing and Depth, every voice’s pitch, decay, level, tone, sweep and pan, and the bus. A voice reads its routes when it is struck, so velocity and random move each hit on its own; the rest are read at the start of every audio block. The grid draws with the values the engine plays, so a macro move or a Motion build shows on the grid as it plays.",
      ],
      sections: ["Motion 1", "Motion 2"],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters, so a controller’s first bank holds them.",
    density:
      "Within a layer the downbeat comes first, then the other beats, the eighths and the sixteenths, and on each, the kick, snare, hats, clap, ghost and percs in that order.",
    swing: "A bar plays with the Swing it starts with.",
    gateLen:
      "In MIDI Slicer mode it sets how long the notes hold toward the next lit step.",
    shiftMs: "The grid draws the hits where it puts them.",
    fillNow: "Presets, Undo and A/B leave it as it is.",
    scene: "The grid edits the scene it plays; pick it on the stage’s letters.",
    noteMap:
      "General MIDI, Strike Body, Chromatic (36 to 43), or the layout of one of seven drum instruments.",
    strumMs: "Break Arp and Clip Slice don’t use it.",
    padX: "Not saved in presets.",
    padY: "Not saved in presets.",
    padTouch: "On while the pad is pressed. Not saved in presets.",
    padHold: "Double-click the pad to switch it. Not saved in presets.",
    padCcMode:
      "CC74 + CC1 sends Y and X; CC74 + Vel sends Y and plays notes up to 22 harder or softer; CC1 + AT sends X, and Y as channel pressure.",
    "motion{n}Send": "Only while the host plays.",
  },
};

export default manual;
