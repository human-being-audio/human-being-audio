// Sendust's manual: its pages and every parameter, as products/sendust's code makes them
// (core/include/rm/params.h, tape.h and modulation.h, engine/src/engine.cpp, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";
import { ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Sendust is a tape echo you play. A Jiles–Atherton hysteresis tape head, biased so a quiet echo returns at exactly the Feedback you set, records onto a four-head tape loop with wow, flutter, an in-loop dub filter and Single, Ping-Pong, Multi-Tap or Kronecker 4×4 feedback, held in bounds up to 115% by a passive energy tank.",
    "Around the loop sit a dispersive spring tank, Smear that blurs each repeat toward reverb, Loop Shift that pitches every repeat up or down, Varispeed that bends the whole tape through an inertial motor, and reversed heads. Turn on Tape Bus to run the head on dry tracks. The LR4 Sub Anchor keeps the low end out of the echoes and, with Tape Bus on, mono.",
  ],
  quickStart: [
    "Insert Sendust on a track or Send bus. It plays stereo to stereo, mono to mono, or a mono track onto a stereo output, with an optional stereo sidechain input. On a Send track, set Mix to 100% and switch on Lock Mix on the Output page so changing presets keeps the return purely wet.",
    "A new instance opens on Init: Ferric 15 IPS tape and a Dotted 1/8. Ping-Pong echo at 48% Feedback and 36% Mix, Sub Anchor below 110 Hz, and eight macros: Spool, Dub, Darken, Shimmer, Drift, Spring, Haze and Echo.",
    "Drag the handle in the Echo Field: left and right is the echo time, up and down is Feedback, both in one move. With Sync on it lands on note values; turn Sync off to place it anywhere. The curves behind it show how long the echoes ring, and the band at the top is the bloom, from the lowest Feedback at which the loop can grow on its own: 100%, or lower with the dub filter's RESONANCE up.",
    "Play the pads beside the tape loop: tap Throw, Reverse, Freeze or Brake to latch it, hold it to play it only while held, and hit Kick to crash the spring. Hold the tape loop itself to brake the tape under your thumb, and turn the mouse wheel over it to bend Varispeed a semitone at a time.",
    "Open the library from the preset name to explore 100 factory presets. Try Bassbin SOS in Steppers, Thumb on the Hub in Motor, Rewind Hymn in Choir or Chapel Exit in Spring. Start with Macro 1, then bring in Macro 5 to hear the Motion lane on these four sounds.",
    "To play Sendust from MIDI clips, set MIDI Door on the Dub Loop page to Send Throw, Freeze, Choke, Brake, Spring Kick or Reverse: Spring Kick knocks the spring on every note, and the others act while a note is held.",
  ],
  examples: [
    {
      title: "Turn a chord stab into a reversed choir",
      preset: "Rewind Hymn",
      setup:
        "Insert Sendust on a short organ chord. Leave a bar of space after each stab. Keep Lock Mix off so the preset sets the balance.",
      steps: [
        "Listen for three backwards swells at uneven intervals and a higher voice as the loop feeds back.",
        "Raise Hymnal halfway. The spring fills the gaps and the stereo image narrows. Go further to soften the octave climb.",
        "Return Hymnal to zero, then raise Ground. Each repeat lands closer to the original chord and the higher voices die away.",
      ],
      listen:
        "Set Ground so you hear a high answer just once. Play a different chord in the following bar and check that the old harmony has cleared.",
      controls: ["reverse", "shift", "feedback", "spring", "width"],
    },
    {
      title: "Throw one rimshot across the bar line",
      preset: "MIDI Dub Throw",
      setup:
        "Insert Sendust on a percussion loop with a rim on beat two and a shaker on the following offbeat. Route a separate MIDI track to the effect. Catch only the rim, then decide whether its fourth tap or the kick gets the downbeat.",
      steps: [
        "On Dub Loop, change MIDI Door from Freeze to Send Throw. Set Feedback and Resonance to 0%. You can now hear the four playback heads without regeneration.",
        "Turn off Tape Bus for a clean original and set Mix to 35%. Draw one MIDI note starting just before the rim and ending a sixteenth later. Leave Throw off.",
        "On Heads, keep sync on and change Division to 1/4. Dotted spaces the heads three sixteenths apart. Count three, six, nine and twelve sixteenths from the rim.",
        "Set Head 4 to 0% to leave the downbeat free for the kick. Bring Feedback up to 30% and hear the first head feed the loop again.",
      ],
      listen:
        "Solo the percussion. If the shaker repeats, shorten the MIDI note. If the downbeat fills up again, reduce Feedback. The head levels control what comes out, independently of the loop.",
      controls: [
        "midiMode",
        "headBeats",
        "headPattern",
        "head4Level",
        "feedback",
      ],
    },
    {
      title: "Get more note out of a short bass",
      preset: "Ferric Bus Glue",
      setup:
        "Put Sendust after a bass instrument. Play a held A at 55 Hz, then three short notes on A, C and D. Listen alongside a kick on a separate track. The second harmonic of A at 110 Hz can help that short note carry.",
      steps: [
        "Keep Tape Bus on and set Mix to 0%. Only the dry path is audible, and it runs through the tape. On Tone, keep Mono Sub Anchor on at 90 Hz so the bottom octave stays centred.",
        "Set Head Bump to 0%. Compare Drive at 20% and 55%, trimming Output to match the apparent level. Listen for the short notes gaining an edge before the attack starts to flatten.",
        "On Tape, open Tape EQ. Set Head Bump to 40% and compare 15 IPS with 30 IPS. The peak moves from 108 to 148 Hz. Pick the speed by ear with the kick playing.",
        "At 15 IPS try Gap Loss at 45% to soften the upper buzz without moving that peak.",
      ],
      listen:
        "Check the phrase in mono. If A swamps its neighbours, halve Head Bump to 20%. If every note loses definition, back Drive down to 35%.",
      controls: ["tapeInDry", "subAnchor", "drive", "speed", "headBump"],
    },
  ],
  layout: [
    "The window follows the studio layout: the top bar, the stage, the deck of pages and the macro bar. The stage is played live. On its left is the Echo Field, echo time across and Feedback up, with the heads' times marked along its floor and Sync, Pattern and Routing in its header: click one to change it.",
    "In the middle the tape loop turns: the tape carries what has been recorded, the record head writes at the top and the four playback heads sit at their echo times around it, with the time, Feedback and how long the echoes ring at its centre. On the right are the five perform pads: Throw, Kick, Reverse, Freeze and Brake.",
    "Along the foot of the stage sit six stations: Tape, Heads, Dub Loop, Space, Tone and Output. Click any station to open its page in the deck. The source strip at the top right holds M1 to M4, Env, Key, Bnd, Whl, Sld, AT and the matrix. Sendust opens at 1280 × 800, or scaled to fit smaller screens; the size readout at the top right opens a menu from 70% to 200%, remembered per session.",
  ],
  pages: [
    {
      title: "Tape",
      body: [
        "Tape sets the head and the motion of the tape. FORMULATION selects Ferric, Chrome, Metal or Worn oxide; TAPE SPEED chooses 3.75, 7.5, 15 or 30 IPS, which moves both the Head Bump and the Gap Loss.",
        "The centre draws the B–H loop the head records, on fixed axes: more DRIVE draws a wider loop that reaches further into saturation, and BIAS tilts it for even harmonics. Drag the loop's tip for Drive and its centre for Bias; a dot follows the signal while audio plays. Switch the display to Tape EQ for the speed-coupled frequency response. Switch on Tape Bus to pass the dry signal through the head and its tone as well.",
      ],
      sections: ["Tape"],
    },
    {
      title: "Heads",
      body: [
        "Heads sets the four fractional Catmull-Rom Hermite playback heads. PATTERN arranges the four taps into 1/4, Dotted, Triplet, Golden, Cascade or Wide rhythmic ratios. Turn on Tempo Sync to lock the base tap to musical divisions of the host tempo, or leave it off to dial TAP TIME freely from 20 ms to 2.00 s with smooth capstan Doppler pitch glide.",
        "HEAD 1 through HEAD 4 set each playback head’s output level across the stereo panorama.",
      ],
      sections: ["Heads"],
    },
    {
      title: "Dub Loop",
      body: [
        "Dub Loop governs regeneration, feedback topology, in-loop filtering and MIDI playability. ROUTING chooses Single, Ping-Pong, Multi-Tap or Kronecker (an orthogonal 4×4 Givens scattering matrix across all four playback heads).",
        "FEEDBACK is the level a quiet repeat returns at, measured through the tape head, up to 115%. In every routing it is the gain of the loop's strongest mode (its most, where heads pressed against the tape's end leave their pattern's spacing), so with RESONANCE at 0 nothing grows below 100% wherever the heads sit. The resonance's peak lifts the loop above FEEDBACK, and the loop can grow from where FEEDBACK times the peak reaches 100%: 93% at the default 18% RESONANCE, 74% at 30% and 18% at 90%. Single and Ping-Pong grow right there. Multi-Tap's and Kronecker's heads meet the resonance apart in phase and hold on past it, by up to about half again the FEEDBACK with Kronecker's Golden pattern. The Echo Field's bloom starts at the lowest FEEDBACK where the loop can grow, so with several heads a loop drawn in it can still fall away; while it blooms the passive energy tank shown at the bottom right of the filter plot keeps it bounded. Shape every repeat with the resonant DUB CUTOFF / RESONANCE low-pass and LOOP HPF.",
        "Turn on Gated send to keep the echo’s input shut until you press Throw or hold a MIDI note, Sound-on-Sound Freeze to hold the tape loop indefinitely, or Tape Brake to spin the motor down. MIDI DOOR plays Send Throw, Freeze, Choke, Brake, Spring Kick or Reverse from notes.",
      ],
      sections: ["Dub Loop"],
    },
    {
      title: "Space",
      body: [
        "Space is what surrounds the loop. SPRING sends the echoes through a dispersive spring tank and mixes its return in beside them, outside the tape loop as on a Space Echo, so the spring never builds up in the repeats. The centre draws its ring in the mids falling 60 dB over SPRING DECAY, with what it returns now; drag the handle for the decay. The Kick pad on the stage knocks the tank for a crash.",
        "SMEAR runs the feedback through allpass diffusers that lengthen as you turn it up, so each repeat blurs further from echo toward reverb without coming back any louder. LOOP SHIFT pitches what returns into the loop, so each repeat climbs or falls by its interval: an octave up for shimmer, a fifth for a ladder, a semitone down for a spiral.",
        "VARISPEED runs the whole tape up to an octave faster or slower, and MOTOR sets how long the motor takes to reach a new speed or time, so every change bends the echoes’ pitch like a hand on the reel. REVERSE plays each head backwards.",
      ],
      sections: ["Space"],
    },
    {
      title: "Tone",
      body: [
        "Tone shapes the wet echo colour and mix guardrails. The centre plot draws the exact Head Bump + Gap Loss + 1 kHz Tilt response tested against sine probes within 0.05 dB, along with the shaded SUB ANCHOR zone and live spectrum overlay when audio plays.",
        "With Mono Sub Anchor (LR4) enabled, energy below SUB ANCHOR stays out of the echoes and the feedback loop. With Tape Bus on, those lows also pass the tape by and play in mono; with it off, the dry lows play as they came in. TILT pivots tonal balance around 1 kHz, WIDTH scales wet stereo spread from mono to 200%, TAPE WEAR introduces oxide dropouts, high-frequency darkening and subtle tape hiss, and SHIELD pulls sharp drum attacks out of the delay send with zero dry bleed.",
      ],
      sections: ["Tone"],
    },
    {
      title: "Output",
      body: [
        "Output combines level staging, equal-power dry/wet MIX, sidechain ducking, peak limiting and MIDI Key glide. Lock Mix (Send mode) preserves Mix when loading presets on a Send track. INPUT trims level before the tape and echo stages; OUTPUT trims the final blend before the limiter.",
        "The envelope follower listens to either main Input or Sidechain with configurable SENS, ATTACK and RELEASE, driving DUCK to tuck echoes cleanly under kicks or vocals. With Limit on, a constant-latency look-ahead peak limiter holds peaks at CEILING; Sendust reports its latency and accurate −90 dBFS tail length to the host.",
        `QUALITY oversamples the Jiles–Atherton tape head stages at 1×, 2× or 4× (default 2×; presets, Undo and A/B leave it alone). ${ON_RENDER}`,
      ],
      sections: ["Output"],
    },
    {
      title: "Motion and the matrix",
      body: [
        "Four Motion modulators (Mod 1 to Mod 4) offer Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift and ADSR shapes across Sync, Retrig, Envelope, Free and Free R modes, with FOLLOW/RATIO linking and stepped Speed automation.",
        "The 32-slot modulation matrix supports a per-route response curve and optional via scaling source on every slot. Sources are Mod 1–4, Env, Key, Bend, Wheel, Slide, Pressure and the eight macros.",
      ],
      sections: ["Matrix", "Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters, mapped to a controller’s first bank.",
    speed:
      "3.75, 7.5, 15 or 30 IPS. Gap Loss’s floor runs from 1.8 kHz at 3.75 IPS to 7.6 kHz at 30 IPS.",
    gapLoss: "Tape Wear lowers the cutoff further.",
    wow: "The left and right sides sway at slightly different rates.",
    flutter: "The left and right sides waver at slightly different rates.",
    headBeats: "From 1/32 to 1 Bar.",
    "head{n}Level":
      "Each head sits at its own place in the stereo field, spread by Width.",
    routing:
      "Kronecker mixes all four heads through an orthogonal 4×4 matrix, crossing the sides.",
    feedback:
      "Up to 115%; the loop’s level is held in bounds however high it goes.",
    dubCutoff: "A 12 dB/oct low-pass, from 120 Hz to 16 kHz.",
    sendThrow: "The input opens and closes over 8 ms, so the tails ring on.",
    freeze: "While it is on, Sendust tells your host its tail never ends.",
    brake: "The echoes fall up to 750 ms behind as the tape slows.",
    dubThrow:
      "With Gated send on it opens the gate; off, it pushes the echo’s input up.",
    shift:
      "The first repeat plays as recorded; each one after moves by the interval again.",
    varispeed: "On the tape loop, the mouse wheel moves it a semitone a step.",
    subAnchor: "A 24 dB/oct crossover.",
    tilt: "From −12 dB (darker) to +12 dB (brighter).",
    wear: "It also delays the right side very slightly.",
    mix: "With Tape Bus on, 0% plays the dry through the tape.",
    midiMode:
      "Spring Kick knocks the spring on each note; every other mode acts only while a note is held. In Freeze, Sendust tells your host its tail never ends.",
    envSource:
      "While the host’s sidechain input is off, Sidechain hears the input.",
    limit:
      "Its look-ahead is part of the latency Sendust reports to your host, on or off.",
    glide: "Not a modulation destination.",
    mixLock: "Presets, undo and A/B leave Mix Lock itself alone.",
    quality:
      "Presets, undo and A/B leave Quality alone; reported latency matches the active oversampling factor.",
    "mod{n}Speed": "Multiplies the clock speed of Motion lane {n}.",
    "mod{n}Shape":
      "Custom plays the drawn curve, Drift is a smooth random walk, and ADSR a rise, fall, plateau and release.",
    "mod{n}Mode":
      "Sync follows the host’s position; Retrig restarts on each MIDI note; Envelope plays once from the note; Free and Free R run in Hz, Free R restarting on each note.",
  },
};

export default manual;
