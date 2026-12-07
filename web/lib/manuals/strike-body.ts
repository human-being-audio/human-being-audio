// Strike Body's manual: its pages and every parameter, as products/strike-body's code makes them
// (core/include/sb/params.h, performance.h, formulas.h and modulation.h, engine/src, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Strike Body is a percussion synthesizer for snares, claps, rims, toms and struck metal. Each hit is three layers locked in phase: a body, a tone that drops in pitch to its note; a shell of 24 resonating modes struck by one of six mallets; and a bed of wire with the stick’s click, ducked under the transient. A punch bus then disperses, scoops, rooms, drives and limits the whole hit. Kicks are left to Datum.",
    "Every decay is a time: how long its layer takes to fall 60 dB. Four performance values, Punch, Tight, Metal and Smack, each move a fixed set of the others at once, and the pictures on every page draw the hit from the formulas the engine plays.",
  ],
  quickStart: [
    "Insert Strike Body on an instrument track. In Kit mode, notes C2 to E2 (36 to 40) play Main, Ghost, Rim and Roll (D#2 and E2 are both Roll), and the pattern repeats in every octave. Or click Strike on the stage, or press a pad on the Play page: higher on a pad strikes harder.",
    "Open the library from the preset name, or right-click the name and pick a sound under Start from: Init Neuro Snare, Init Layered Clap, Init Steel Anvil, Init Tension Tom or Init Hyperpop Perc. Mutate varies the sound you have. Each is one undo step and strikes the hit once so you hear it.",
    "Tune it with Body Hz on the Body page, then set its length with Tight on the Play page: up shortens every decay, down lengthens them.",
    "Move Punch, Metal and Smack on the Play page to hear what each does, then shape the layers on their own pages.",
    "Click Auto-align on the stage to line the shell and the wire up with the body.",
    "Click the stage’s WAV corner to render the hit, then drag the corner onto a track.",
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. The stage draws the hit as frequency over time, rendered and measured from the engine (a Main hit at full velocity), under the lines its formulas draw: the body’s falling pitch, the shell’s modes fading at their own rates, the edges of the wire’s band and the click’s flash. While a hit sounds, a playhead follows it. Handles sit on the lines. Drag Body · decay, where the body’s line ends, for its note and decay; Drop, where it starts, for the drop; Shell · decay for the shell’s tune and decay; Wire · decay for the wire’s tone and decay; and Click for the click’s tone. Hover the picture to read what is there. Opening a layer’s page, or pointing at its station, lights that layer.",
    "On the stage’s right, Line them up shows the first 12 ms of the Sum, Body, Shell and Wire, with the body’s zero crossings drawn through every lane. Lock reads how well the last hit’s body and other layers add below 700 Hz over its first 14 ms: 100% fully in phase, 50% unrelated, 0% cancelling. Drag the Shell or Wire lane sideways to move that layer against the body (Shift for fine moves). Auto-align tries the body’s start phase in 22.5° steps, the shell’s alignment from 0 to 3.2 ms and the wire’s from 0 to 2 ms, each either way up, and keeps what adds best below 700 Hz. It never moves a layer ahead of the body, so the hit stays on the grid, and it is one undo step.",
    "Along the stage’s bottom are the stations, from what plays the hit to what leaves: Play, Body, Shell, Wire, Punch, Drive and Output. Click one to open its page in the deck. The source strip, captioned Motion, holds E1, E2, LFO, Vel, Note, Rnd and Matrix: E1, E2 and LFO open their pages, and the rest open the matrix. Until you pick another source, Alt-drag sets Env 1’s depth. Strike Body opens on the Body page at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size.",
    "The WAV corner, at the stage’s bottom right, renders one Main hit at full velocity: at 8× oversampling and the host’s sample rate, without Humanize, starting on its first sample and trimmed once it falls below −72 dBFS, with its peak at −0.5 dBFS. When it is ready, drag the corner onto a track. Change the sound and the corner waits to be clicked again. Files are saved as 32-bit float stereo WAVs in Music/Human Being Audio/Strike Body/One-Shots, named for the preset, the body’s note and Hz, and the time. The macro bar’s right end shows the last hit’s articulation and velocity, then the voicing, and opens the Play page.",
  ],
  pages: [
    {
      title: "Play",
      body: [
        "The voicing column sets how hits play. VOICE is the choke. Split Sub fades only the ringing hits’ body when a new hit lands, so their shell and wire ring on; Mono fades every ringing hit; Poly 4 chokes nothing. Strike Body plays up to four hits at once, and a fifth takes the oldest, which fades out over 2 ms. KEYS is Kit or Chromatic, and QUALITY oversamples the drive stage 2×, 4× or 8×. ON RENDER sets the step a bounce or export plays at when your host renders offline: As live, or a step above the one you play at. Your session keeps it, presets and A/B leave it as it is, and a host that renders in real time plays the live step. SOLO plays one layer alone, whatever the layers’ mutes. A note-off is ignored: a hit plays itself out.",
        "In Kit mode, each octave’s C plays Main, C# Ghost, D Rim, and D# and E Roll. Every other key plays Main, and a Main hit softer than GHOST BELOW plays as Ghost. Ghost is quieter and shorter, with a softer click. Rim keeps about a quarter of the body, raises the shell 4.5 semitones, strikes it nearer the edge and lifts the click. Roll is shorter, with a brighter click. In Chromatic mode every key plays Main: C4 at Body Hz and the others transposed, the shell with it.",
        "The four pads strike Main, Ghost, Rim and Roll, from full velocity at the top to a quarter at the bottom; in Kit mode they show each one’s key. Beside them are the performance values. Punch, Tight, Metal and Smack each move a set of other values by fixed amounts, listed below; the pages’ pictures and the controls’ live marks show the values as they play. Force is how hard the hit plays. The matrix’s first route sends Velocity to Force at full depth, so Force follows velocity; remove that route and every hit plays at the Force set.",
        "Punch and Smack are on the Punch page too, and Humanize on the Output page.",
      ],
      sections: ["Play"],
    },
    {
      title: "Body",
      body: [
        "The body is the hit’s weight and its note: a tone that starts Drop above Body Hz and falls to it. The wave is Pure Sine, Warm Sine (with some 2nd and 3rd harmonic), Tri-Punch (with some 3rd and 5th) or Sub-Square (a sine driven toward a square). Mute silences the body. START PHASE is where its cycle starts, under a 0.2 ms fade-in so it never clicks; Auto-align sets it.",
        "The display draws the pitch over time, with the body’s level shaded under it. Drop sits where the pitch starts, Drop time where the drop has run out, and Body at its note; drag each. Drop Time is where the drop has fallen to 1/1000 of its depth, whatever Drop Curve’s shape. At 50% the drop is an exponential; lower holds the pitch up and falls late, and higher snaps down early and settles slowly. FM phase-modulates the body with a sine at FM Ratio times its pitch, deepest while the pitch drops.",
      ],
      sections: ["Body"],
    },
    {
      title: "Shell",
      body: [
        "The shell is the drum ringing: 24 modes, set by MODEL and struck by MALLET. Snare Shell, Kirchhoff Plate, Drumhead, Metallic Bar, Hollow Pipe and Glass Bell each tune the modes in their own ratios. The mallets are Wood Stick, Hard Felt, Metal Hammer, Rim Flam (two strikes 2.2 ms apart), Skin Thump (a short burst of filtered noise) and Laser Snap (a falling chirp). Invert flips the shell’s polarity and Mute silences it. The shell’s alignment against the body is set on the stage’s Shell lane or by Auto-align.",
        "The display draws each mode at its frequency, as loud as the strike position excites it, with what rings now lit. Drag Tune along it to move the shell’s root against Body Hz; the root stays within 45 Hz to 4.4 kHz. Shell Decay is the root mode’s time to fall 60 dB, and Hi Damp makes the higher modes die faster. Tension bends the modes sharp as they are struck and lets them settle over the first few tens of milliseconds; harder hits bend them further. Stretch spreads the modes above the root apart, or squeezes them together below 0. Spread pans the modes alternately left and right, keeping the first two in the middle.",
      ],
      sections: ["Shell"],
    },
    {
      title: "Wire",
      body: [
        "The Wire station opens WIRE · CLICK: the snare wires and the stick. The wire is a bed of noise. Snare Wire is band-passed around Wire Tone, Crushed Metal steps the noise through a sample-and-hold first, and Air Sizzle is mostly high-passed. Duck turns the wire down at the hit and lets it back over Duck Time, so the hit lands first. Buzz makes the wire rattle with the shell and body: quieter alone, louder while they ring. WIDTH spreads its noise from mono to independent left and right. Invert flips the polarity of the wire and the click, and Mute silences both.",
        "Click is the stick’s crack: a burst of about 0.1 ms followed by noise, under an envelope with a 2.2 ms time constant, through a band-pass at Click Tone. The display draws both filters; drag Wire tone and Click tone along their curves. The wire’s alignment against the body is set on the stage’s Wire lane or by Auto-align.",
      ],
      sections: ["Wire"],
    },
    {
      title: "Punch",
      body: [
        "PUNCH smears the attack in time and carves the boxy middle. The disperser is up to eight matched pairs of all-pass filters in series: it changes no level, only when each frequency arrives. DISPERSE brings the pairs in one by one, and CORNER sets where they work. The Group delay display draws how long each frequency is held back; drag its handle across for Corner and up or down for Disperse.",
        "Scoop cuts a bell at 380 Hz by up to 5.5 dB and lifts a shelf at 6.2 kHz by up to 4.2 dB; below 0 it lifts the bell by up to 3.5 dB and cuts the shelf by up to 4 dB. Drag its handle to the level you want at 380 Hz. Punch and Smack are on this page as well: both add to Scoop, and Smack to the disperser.",
      ],
      sections: ["Punch"],
    },
    {
      title: "Drive",
      body: [
        "DRIVE saturates the whole hit through one of eleven SHAPER curves: Clip, Tube, West Fold, Fold, Sine, Parabolic, Asym 7:1, Asym 4:1, Digital Wrap, Rectifier and Soft Bounce. It runs oversampled at Quality, with anti-aliasing. Drive raises the gain into the shaper by up to ×8.5 and mixes in more of the shaped sound, all of it from 74%; below 0.5% the hit passes through. Punch and Smack add to it.",
        "The Transfer display draws the curve against a straight line; drag its handle up or down for Drive. OUTPUT is on this page too.",
      ],
      sections: ["Drive"],
    },
    {
      title: "Output",
      body: [
        "The room adds early reflections from four delay lines, 8.3 to 31.9 ms long, that put the layers in one space. It is fed the hit high-passed at 220 Hz, so the sub stays dry, and its lines lose their top above 7.2 kHz. Room sets its level and how long it rings, and Tight shortens or lengthens it too; below 0.3% the room is off. The display draws the room’s first arrivals against the dry hit at 0 dB; drag the handle for Room. HUMANIZE is on this page as well.",
        "Mono below 120 Hz sums the lows to mono through a 24 dB/octave crossover. A DC blocker at 22 Hz follows, then OUTPUT, the level into the limiter. Limiter holds the output under −0.35 dBFS, measuring peaks between samples at 4×; its look-ahead is reported to the host as latency. With Limiter off, a soft guard begins at −0.35 dBFS and never lets a peak past +1.9 dBFS.",
        "Bypass is the host’s bypass switch, and the editor does not show it. While it is on, Strike Body is silent and its hits hold where they are. Quality and Bypass belong to the session: presets, Undo and A/B leave them alone.",
      ],
      sections: ["Output", "Host"],
    },
    {
      title: "Modulators and the matrix",
      body: [
        "Env 1 and Env 2 are drawn curves that play once from every hit over their TIME, then hold their last point. The LFO has eight shapes. MODE is Sync, Retrig (restarting with each hit), Free or Free R, and RATE is a note value from 8 bars to 1/32 in Sync and Retrig, or 0.05 to 20 Hz in the Free modes. PHASE sets where its cycle starts, and drawing on its curve switches its shape to Custom. None of them has a depth of its own: a route’s amount sets how far each moves its control.",
        "The matrix holds sixteen routes. Its sources are Env 1, Env 2, the LFO, Velocity, Note (0 at C4, reaching ±1 two octaves either side, so a full-depth route to Body Hz tracks the keyboard), Random (a new value each hit, in the same sequence every time) and the eight macros. Its destinations are Strike Body’s forty continuous values, grouped as Performance, Body, Shell, Wire, Click, Punch, Drive and Output. Every new patch and starting point begins with one route, Velocity to Force.",
        "Each destination moves when the engine reads it. The shell’s modes, strike position, start phase, Drop Time, the decays, Duck Time, Tight, Metal, Force and Humanize are read once per hit, so a route changes the next hit, not one already ringing. Body Hz, the drop’s depth and curve, FM, the levels, Punch, Tension, Buzz, Duck and the click’s and wire’s tones are read every sample. The disperser, Scoop, Room, Drive, Smack, the alignments and Output are read every block and follow the newest hit.",
      ],
      sections: ["Env 1", "Env 2", "LFO"],
    },
  ],
  parameters: {
    "macro{n}":
      "A macro: moves whatever the matrix routes it to. The first eight host parameters, so a controller’s first bank holds them.",
    punch:
      "Hits harder: adds up to 6 semitones to the drop, up to 25% to Drop Curve and shortens Drop Time by up to 35%, and adds to Body FM, the body’s level, Tension, Click, Wire Duck, Scoop and Drive.",
    tight:
      "Scales every decay, the body’s, the shell’s and the wire’s: ×0.41 at +100%, ×2.45 at −100%. It shortens or lengthens the room’s ring too.",
    metal:
      "Makes the shell more metallic: raises its tune by up to 3.5 semitones and its Tension, Strike Pos, Stretch and Spread, lengthens Shell Decay by up to 35%, lowers Hi Damp, lifts the shell’s level, lowers the body’s and adds Body FM.",
    smack: "Adds up to 55% to the disperser, 25% to Scoop and 42% to Drive.",
    force:
      "How hard the hit plays: every layer’s level, from −12 dB at 0% to full at 100%, and how far the strike bends the shell’s modes. The matrix’s first route makes it the hit’s velocity.",
    bodyHz:
      "The note the body falls to, shown with its note name. The shell is tuned from it. In Chromatic mode it is the pitch of C4.",
    bodyWave:
      "The body’s wave: Pure Sine, Warm Sine (some 2nd and 3rd harmonic), Tri-Punch (some 3rd and 5th) or Sub-Square (a sine driven toward a square).",
    bodyPhase:
      "Where the body’s cycle starts, under a 0.2 ms fade-in. Auto-align sets it.",
    pitchDrop:
      "How far above Body Hz the body’s pitch starts. Punch adds up to 6 semitones.",
    pitchCurve:
      "The drop’s shape: 50% is an exponential, lower holds the pitch up and falls late, higher snaps down early and settles slowly.",
    pitchTime:
      "When the drop has fallen to 1/1000 of its depth, whatever its curve. Punch shortens it by up to 35%.",
    bodyDecay:
      "How long the body takes to fall 60 dB, before Tight. Ghost, Rim and Roll shorten it.",
    bodyFm:
      "How far a sine at FM Ratio phase-modulates the body, deepest while the pitch drops and fading with the body.",
    bodyFmRatio: "The FM sine’s frequency, as a multiple of the body’s pitch.",
    bodyLevel: "The body’s level.",
    shellModel:
      "The shell’s geometry, which sets the ratios of its 24 modes: Snare Shell, Kirchhoff Plate, Drumhead, Metallic Bar, Hollow Pipe or Glass Bell.",
    malletType:
      "What strikes the shell: Wood Stick, Hard Felt, Metal Hammer, Rim Flam (two strikes 2.2 ms apart), Skin Thump (filtered noise) or Laser Snap (a falling chirp).",
    shellTune:
      "The shell’s root against Body Hz, kept within 45 Hz to 4.4 kHz. Metal adds up to 3.5 semitones, and Ghost, Rim and Roll raise it.",
    shellTension:
      "How far the strike bends the modes sharp before they settle. Harder hits bend them further.",
    strikePos:
      "Where the shell is struck, from the centre, which favours the low modes, to the edge, which favours the higher ones. Rim, Ghost and Roll strike nearer the edge.",
    shellStretch:
      "Spreads the modes above the root apart, or squeezes them together below 0.",
    shellDecay:
      "How long the shell’s root mode takes to fall 60 dB, before Tight and Metal. Higher modes fall faster, by Hi Damp.",
    shellDamp: "How much faster the higher modes die than the root.",
    shellSpread:
      "Pans the modes alternately left and right; the first two stay in the middle.",
    shellOffsetMs:
      "Moves the shell against the body by up to 5 ms either way, smoothly. Drag the stage’s Shell lane to set it. Below 0 the other layers are delayed instead, so the hit starts later.",
    shellInvert:
      "Flips the shell’s polarity; Invert on the Shell page. Auto-align sets it.",
    shellLevel: "The shell’s level.",
    wireColor:
      "The wire’s noise: Snare Wire (band-passed at Wire Tone), Crushed Metal (stepped through a sample-and-hold first) or Air Sizzle (mostly high-passed).",
    wireBuzz:
      "Couples the wire to the ringing shell and body: the more Buzz, the more its level follows theirs.",
    clickAmt:
      "The level of the stick’s click. It is part of the wire layer, so Wire Mute and Wire Polarity take it too. Punch adds up to 32%.",
    clickTone: "The centre of the click’s band-pass.",
    wireDuck:
      "How far the wire is turned down at the hit, so the hit lands first. Punch adds up to 22%.",
    wireDuckMs: "How long the duck takes to let the wire back to within 0.1%.",
    wireTone:
      "Where the wire’s band sits; Crushed Metal’s sample-and-hold steps at 1.4 times it.",
    wireDecay:
      "How long the wire takes to fall 60 dB, before Tight. Ghost, Rim and Roll shorten it.",
    wireWidth:
      "Spreads the wire’s noise, from the same on both sides at 0 to independent left and right at 100%.",
    wireOffsetMs:
      "Moves the wire and click against the body by up to 5 ms either way, smoothly. Drag the stage’s Wire lane to set it. Below 0 the other layers are delayed instead, so the hit starts later.",
    wireInvert:
      "Flips the polarity of the wire and the click; Invert on the Wire page. Auto-align sets it.",
    wireLevel: "The wire’s level.",
    humanize:
      "Varies each hit’s pitch by up to ±0.35 semitone, its decays by up to ±14% and its strike position by up to ±10%. At 0 every hit is identical. The stage’s picture and the WAV bounce leave it out.",
    disperserAmt:
      "How many of the disperser’s eight all-pass pairs are in, from none to all. Smack adds up to 55%.",
    disperserHz: "Where the disperser’s pairs work; CORNER on the Punch page.",
    drive:
      "How hard the whole hit drives the shaper, up to ×8.5 gain, and how much of the shaped sound is mixed in. Punch and Smack add to it.",
    driveModel: "Which of the eleven shaper curves Drive goes through.",
    scoopAmt:
      "Cuts 380 Hz and lifts 6.2 kHz above 0, lifts 380 Hz and cuts 6.2 kHz below it. Off within 1% of 0. Punch and Smack add to it.",
    roomAmt:
      "The room’s level and how long it rings. Off below 0.3%. A full-depth route sweeps its whole range.",
    subMono:
      "Sums the hit below 120 Hz to mono, through a 24 dB/octave crossover.",
    limiter:
      "Holds the output under −0.35 dBFS, peaks between samples included. Off, a soft guard keeps peaks under +1.9 dBFS.",
    outputDb: "The level into the limiter.",
    "env{n}Time":
      "How long the envelope takes to play its drawn curve once from the hit; then it holds its last point.",
    lfoShape:
      "The LFO’s wave. Steps plays eight steps a cycle, Custom plays the drawn curve, and Drift eases to a new random level each cycle.",
    lfoMode:
      "Sync follows the host; Retrig restarts on each hit; Free runs on its own clock; Free R restarts it on each hit.",
    lfoRate:
      "The LFO’s cycle in bars and note values, in the Sync and Retrig modes.",
    lfoHz: "The LFO’s rate in the Free modes.",
    lfoPhase: "Where the LFO’s cycle starts.",
    keyTrack:
      "Kit: each octave’s C, C#, D, and D# and E play Main, Ghost, Rim and Roll, and other keys Main. Chromatic: every key plays Main, transposed from Body Hz at C4. KEYS on the Play page.",
    ghostBelow:
      "In Kit mode, a Main hit softer than this plays as Ghost. At 0 it never does.",
    chokeMode:
      "Split Sub fades only the ringing hits’ body; Poly 4 chokes nothing; Mono fades every ringing hit. VOICE on the Play page.",
    quality:
      "The drive stage’s oversampling. Presets, Undo and A/B leave it alone.",
    bypass:
      "The host’s bypass switch, not shown in the editor. On, Strike Body is silent and its hits hold. Presets, Undo, A/B and the WAV bounce leave it alone.",
    bodyMute: "Silences the body; Mute on the Body page.",
    shellMute: "Silences the shell; Mute on the Shell page.",
    wireMute: "Silences the wire and the click; Mute on the Wire page.",
    layerSolo:
      "Plays one layer alone, Body, Shell or Wire, whatever the mutes. SOLO on the Play page.",
  },
};

export default manual;
