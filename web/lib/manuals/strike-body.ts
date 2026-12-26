// Strike Body's manual: its pages and every parameter, as products/strike-body's code makes them
// (core/include/sb/params.h, performance.h, formulas.h and modulation.h, engine/src, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";
import { ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Strike Body is a percussion synthesizer for snares, claps, rims, toms and struck metal. Each hit is three layers locked in phase: a body, a tone that drops in pitch to its note; a shell of 24 resonating modes struck by one of six mallets; and a bed of wire with the stick’s click, ducked under the transient. A punch bus then disperses, scoops, rooms, drives and limits the whole hit. Kicks are left to Kick Stencil.",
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
  examples: [
    {
      title: "Turn a single MIDI lane into two snare strokes",
      preset: "Roller Snap Snare",
      setup:
        "A sampled break has a good shuffle but the backbeat gets lost under the bass. Put Strike Body on a second track and use one pitch for the accents and the quiet strokes between them.",
      steps: [
        "At 172 BPM, write MIDI 36 on sixteenths 5 and 13 at velocity 114. Add two more hits on 8 and 10 at velocities 48 and 58. Start with the break muted.",
        "On Play, keep Kit and set Ghost below to 42%. The first quiet stroke becomes a Ghost. The second still plays Main. Raise the threshold to 50% to hear both turn over.",
        "Leave Velocity routed to Force. The threshold changes the articulation, shortening the body and softening the click. Force still lets one Ghost answer the other more loudly.",
        "On Wire, keep Duck at 82% and stretch Duck Time from 40 to 85 ms. Listen for the stick landing first as you bring the break back in.",
      ],
      listen:
        "Loop the two quiet hits alone and switch Ghost below between 42% and 50%. If their hiss runs together, shorten Wire Decay from 520 to 300 ms.",
      controls: ["keyTrack", "ghostBelow", "force", "wireDuckMs", "wireDecay"],
    },
    {
      title: "Tune a tom run to the returning bass",
      preset: "Tensioned Floor Tom",
      setup:
        "Leave the last two beats of an A minor breakdown to the drums. Write a descending tom line that resolves an octave above the 55 Hz bass when it returns on the next downbeat.",
      steps: [
        "Keep Chromatic on Play. Set Body Hz to 110 Hz and solo Body. MIDI 60 now lands on A. The keys count semitones from that tuning.",
        "At 140 BPM play MIDI 67, 63 and 60 on consecutive eighths starting on beat three. That gives E, C and A with one eighth left clear.",
        "Bring Drop Time down to 35 ms so you can sing the interval after the attack. Turn Solo off and set Shell Decay to 650 ms. The shell follows each transposition.",
        "Compare Poly 4 with Split Sub. In Poly 4 the long bodies overlap. Split Sub fades the previous body at each strike and lets the shell ring across the change.",
      ],
      listen:
        "Add the bass and listen through the empty eighth. If the final A hangs over the downbeat, shorten Body Decay to 420 ms. Shortening the MIDI note has no effect on this drum.",
      controls: ["keyTrack", "bodyHz", "pitchTime", "chokeMode", "bodyDecay"],
    },
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. The stage draws the hit as frequency over time, rendered and measured from the engine (a Main hit at full velocity), under the lines its formulas draw: the body’s falling pitch, the shell’s modes fading at their own rates, the edges of the wire’s band and the click’s flash. While a hit sounds, a playhead follows it. Handles sit on the lines. Drag Body · decay, where the body’s line ends, for its note and decay; Drop, where it starts, for the drop; Shell · decay for the shell’s tune and decay; Wire · decay for the wire’s tone and decay; and Click for the click’s tone. Hover the picture to read what is there. Opening a layer’s page, or pointing at its station, lights that layer.",
    "On the stage’s right, Line them up shows the first 12 ms of the Sum, Body, Shell and Wire, with the body’s zero crossings drawn through every lane. Lock reads how well the last hit’s body and other layers add below 700 Hz over its first 14 ms: 100% fully in phase, 50% unrelated, 0% cancelling. Drag the Shell or Wire lane sideways to move that layer against the body (Shift for fine moves). Auto-align tries the body’s start phase in 22.5° steps, the shell’s alignment from 0 to 3.2 ms and the wire’s from 0 to 2 ms, each either way up, and keeps what reads the highest Lock for the sound as it plays, its macros and routes included. If nothing reads higher than what you have, it changes nothing. It never moves a layer ahead of the body, so the hit stays on the grid, and it is one undo step.",
    "Along the stage’s bottom are the stations, from what plays the hit to what leaves: Play, Body, Shell, Wire, Strike, Punch, Drive and Output. Click one to open its page in the deck. The source strip, captioned Motion, holds E1, E2, LFO, Vel, Note, Rnd, Whl and Matrix: E1, E2 and LFO open their pages, and the rest open the matrix. Until you pick another source, Alt-drag sets Env 1’s depth. Strike Body opens on the Body page at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size.",
    "The WAV corner, at the stage’s bottom right, renders one Main hit at full velocity: at 8× oversampling and the host’s sample rate, without Humanize, starting on its first sample and trimmed once it falls below −72 dBFS, with its peak at −0.5 dBFS. When it is ready, drag the corner onto a track. Change the sound and the corner waits to be clicked again. Files are saved as 32-bit float stereo WAVs in Music/Human Being Audio/Strike Body/One-Shots, named for the preset, the body’s note and Hz, and the time. The macro bar’s right end shows the last hit’s articulation and velocity, then the voicing, and opens the Play page.",
  ],
  pages: [
    {
      title: "Play",
      body: [
        `The voicing column sets how hits play. VOICE is the choke. Split Sub fades only the ringing hits’ body when a new hit lands, so their shell and wire ring on; Mono fades every ringing hit; Poly 4 chokes nothing. Strike Body plays up to four hits at once, and a fifth takes the oldest, which fades out over 2 ms. KEYS is Kit or Chromatic, and QUALITY oversamples the drive stage 2×, 4× or 8×. ${ON_RENDER} SOLO plays one layer alone, whatever the layers’ mutes. A note-off is ignored: a hit plays itself out.`,
        "In Kit mode, each octave’s C plays Main, C# Ghost, D Rim, and D# and E Roll. Every other key plays Main, and a Main hit softer than GHOST BELOW plays as Ghost. Ghost is quieter and shorter, with a softer click. Rim keeps about a quarter of the body, raises the shell 4.5 semitones, strikes it nearer the edge and lifts the click. Roll is shorter, with a brighter click. In Chromatic mode every key plays Main: C4 at Body Hz and the others transposed, the shell with it.",
        "The four pads strike Main, Ghost, Rim and Roll, from full velocity at the top to a quarter at the bottom; in Kit mode they show each one’s key. Beside them are the performance values. Punch, Tight, Metal and Smack each move a set of other values by fixed amounts, listed below; the pages’ pictures and the controls’ live marks show the values as they play. Force is how hard the hit plays. The matrix’s first route sends Velocity to Force at full depth, so Force follows velocity; remove that route and every hit plays at the Force set.",
        "Dynamics gives velocity a separate level control after Drive and the limiter. At 100%, halving velocity adds 6 dB of attenuation. At 0%, only articulation and the matrix respond to velocity. Try removing the Force route and turning up Dynamics to play the same colour at different levels.",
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
      title: "Strike",
      body: [
        "Set Attack Width to zero for a centred hit. Drag the second dot across to choose how long the field takes to open, and up to set Wire Tail. Wire Tail is Width on the Wire page. The shell starts at the chosen fraction of its Spread and opens to the full setting over the same time. At zero Width Time both layers use their final widths throughout.",
        "Choose Two, Three or Four under Clap Hands. Each hand excites the wire, with Wire Decay beginning at the last hand. Drag the last strike across to change the average gap. Texture lengthens the contacts and shifts the inner strikes off the grid. The click still plays once. Try Layered Neuro Clap and move Spread to hear the hands separate.",
      ],
      sections: ["Strike"],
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
        "Bypass is the host’s bypass switch, and the editor does not show it. While it is on, Strike Body is silent; a hit that was sounding ends there and does not carry on when you turn it off. Quality and Bypass belong to the session: presets, Undo and A/B leave them alone.",
      ],
      sections: ["Output", "Host"],
    },
    {
      title: "Modulators and the matrix",
      body: [
        "Env 1 and Env 2 are drawn curves that play once from every hit over their TIME, then hold their last point. The LFO has eight shapes. MODE is Sync, Retrig (restarting with each hit), Free or Free R, and RATE is a note value from 8 bars to 1/32 in Sync and Retrig, or 0.05 to 20 Hz in the Free modes. PHASE sets where its cycle starts, and drawing on its curve switches its shape to Custom. None of them has a depth of its own: a route’s amount sets how far each moves its control.",
        "The matrix holds sixteen routes. Its sources are Env 1, Env 2, the LFO, Velocity, Note (0 at C4, reaching ±1 two octaves either side, so a full-depth route to Body Hz tracks the keyboard), Random (a new value each hit, in the same sequence every time), Wheel (CC1) and the eight macros. Its destinations are Strike Body’s forty-five continuous values, grouped as Performance, Body, Shell, Wire, Click, Punch, Drive and Output. Every new patch and starting point begins with one route, Velocity to Force.",
        "Each destination moves when the engine reads it. The shell’s modes, strike position, start phase, Drop Time, the decays, Duck Time, Tight, Metal, Force, Dynamics, Humanize, Attack Width, Width Time and the clap settings are read once per hit, so a route changes the next hit, not one already ringing. Body Hz, the drop’s depth and curve, FM, the levels, Punch, Tension, Buzz, Duck and the click’s and wire’s tones and Wire Width are read every sample. The disperser, Scoop, Room, Drive, Smack, the alignments and Output are read every block and follow the newest hit.",
      ],
      sections: ["Env 1", "Env 2", "LFO"],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters, so a controller’s first bank holds them.",
    punch:
      "Up to 6 semitones more drop, 25% more Drop Curve and 35% less Drop Time, and the body’s level rises with it.",
    tight: "The room’s ring shortens or lengthens with it too.",
    metal:
      "It also raises Tension, Strike Pos, Stretch and Spread, lengthens Shell Decay by up to 35%, lowers Hi Damp and adds Body FM.",
    force: "The matrix’s first route makes it the hit’s velocity.",
    bodyHz:
      "Shown with its note name. In Chromatic mode it is the pitch of C4.",
    bodyWave: "In order: Pure Sine, Warm Sine, Tri-Punch and Sub-Square.",
    bodyPhase: "Auto-align sets it.",
    pitchDrop: "Punch adds up to 6 semitones.",
    pitchCurve: "Above 50% it settles slowly after the snap.",
    pitchTime: "It reaches that point whatever its curve.",
    bodyDecay: "Ghost, Rim and Roll shorten it.",
    shellModel:
      "In order: Snare Shell, Kirchhoff Plate, Drumhead, Metallic Bar, Hollow Pipe and Glass Bell.",
    malletType:
      "In order: Wood Stick, Hard Felt, Metal Hammer, Rim Flam, Skin Thump (filtered noise) and Laser Snap.",
    shellTune:
      "Kept within 45 Hz to 4.4 kHz. Metal adds up to 3.5 semitones, and Ghost, Rim and Roll raise it.",
    strikePos: "Rim, Ghost and Roll strike nearer the edge.",
    shellDecay: "Tight and Metal scale it.",
    shellOffsetMs:
      "It moves smoothly; drag the stage’s Shell lane to set it. Earlier makes the whole hit start later.",
    shellInvert: "Invert on the Shell page. Auto-align sets it.",
    wireColor: "In order: Snare Wire, Crushed Metal and Air Sizzle.",
    clickAmt:
      "The click is part of the wire layer, so Wire Mute and Wire Polarity take it too. Punch adds up to 32%.",
    wireDuck: "Punch adds up to 22%.",
    wireTone: "Crushed Metal’s sample-and-hold steps at 1.4 times it.",
    wireDecay: "Ghost, Rim and Roll shorten it.",
    wireOffsetMs:
      "It moves smoothly; drag the stage’s Wire lane to set it. Earlier makes the whole hit start later.",
    wireInvert: "Invert on the Wire page. Auto-align sets it.",
    humanize:
      "At 0 every hit is identical. The stage’s picture and the WAV bounce leave it out.",
    disperserAmt: "Smack adds up to 55%.",
    disperserHz: "CORNER on the Punch page.",
    drive:
      "It also sets how much of the shaped sound is mixed in. Punch and Smack add to it.",
    scoopAmt: "Off within 1% of 0. Punch and Smack add to it.",
    roomAmt: "Off below 0.3%. A full-depth route sweeps its whole range.",
    subMono: "Through a 24 dB/octave crossover.",
    lfoShape: "Drift eases to a new random level each cycle.",
    keyTrack:
      "In Kit, each octave’s C and the keys above E play Main. KEYS on the Play page.",
    chokeMode: "VOICE on the Play page.",
    quality: "Presets, Undo and A/B leave it alone.",
    bypass:
      "The host’s bypass switch, not shown in the editor. Presets, Undo, A/B and the WAV bounce leave it alone.",
    bodyMute: "Mute on the Body page.",
    shellMute: "Mute on the Shell page.",
    wireMute: "Mute on the Wire page.",
    layerSolo: "SOLO on the Play page.",
  },
};

export default manual;
