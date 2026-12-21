// Diptych's manual: its pages and every parameter, as products/diptych's code makes them
// (core/include/dp/params.h, circuit.h and modulation.h, engine/src, ui/src, plugin/src) and the shared filter
// (modules/dsp/include/hba/dsp/filter.h).
import type { ProductManual } from "../manuals.ts";
import { ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Diptych is a dual filter. Either slot can play any of 45 models, including six from Nitride and all sixteen Z-plane designs from Kymogram. The two are wired in series, in parallel, left and right, or mid and side.",
    "The picture in the middle is each filter’s response and the whole plug-in’s, in to out, drawn from the formulas the engine plays. Four Motion modulators, an envelope follower, MIDI and eight macros move any value through a 32-route matrix.",
  ],
  quickStart: [
    "Insert Diptych on an audio track or bus. It plays stereo to stereo, mono to mono, or a mono track onto a stereo output. A new instance opens on Init: LP 24 at 1.2 kHz into HP 12 at 150 Hz, with Mod 1 sweeping Filter 1 once a bar.",
    "Drag a filter’s numbered handle on the stage: sideways for its cutoff, up and down for its resonance.",
    "Click either model above the graph, choose an instrument and play through a few filters. Try Nitride’s Phase Warp into Kymogram’s Neuro Snarl. Click Show response to return to the circuit.",
    "Pick how the two are wired under the circuit: Serial, Parallel, Left/Right or Mid/Side. Drag BALANCE to lean the sound on one filter.",
    "Open the library from the preset name to explore 100 factory sounds. Start in Signature. Try Snarl in Razorwire Reese on a bass line, Speak in The Last Payphone on a voice or Spring in Night Bus Dub on a chord. The fourth macro in each brings in a second Motion lane.",
    "To play a cutoff from a keyboard, send MIDI to Diptych and route Key to the cutoff at +100%.",
  ],
  examples: [
    {
      title: "Play a melody with the snare wire",
      preset: "Tuned Pipe",
      setup:
        "Isolate the noisy tail of a snare. Place short copies on the last three eighths of bar four. Insert Diptych on this audio track. Send a second track’s MIDI to the effect so each slice excites a different ringing pitch.",
      steps: [
        "Turn Motion and Glide down to zero. In the matrix, keep Key → Filter 1 Cutoff at +100% and remove Key → Output Gain. Now the notes change pitch without also moving the output fader.",
        "Start MIDI notes 60, 63 and 67 a sixteenth before their respective hits so the filters settle before the sound arrives. Comb+ starts at 261.63 Hz on middle C. The wire supplies the energy for C, E♭ and G, so leave room after each slice for the filter to ring.",
        "Leave Link on for the first pass. Filter 2’s 4 kHz low-pass rises with the comb and lets through roughly the same number of harmonics on every note. Switch Link off and listen for a darker top note.",
        "Repeat the figure a bar later with Glide at 45 ms. Move the MIDI starts right onto the hits to hear the pitch travel into place.",
      ],
      listen:
        "Solo the return to beat one. If the G masks the kick, lower Filter 1 Feedback from 80% to 60%. If the pitches wobble on the straight pass, check Motion and the incoming pitch wheel.",
      controls: ["f1Cutoff", "f1Res", "link", "f2Cutoff", "glide"],
    },
    {
      title: "Widen the last chord without moving its centre",
      preset: "Halo Sides",
      setup:
        "Loop four bars of a wide chord part under a centred vocal. Listen to the pad alone first. The side channel contains the difference between left and right, so a mono pad gives this effect nothing to work on.",
      steps: [
        "Keep Mid/Side and centre Balance. Switch Filter 1 off. This takes the preset’s moving low-pass out of the middle and leaves the original chord behind the singer.",
        "Set Filter 2 Level to 0 dB before bringing the voice back. Start with Motion at zero. Sweep Tune on the side comb between 600 and 900 Hz until the edge sits clear of the words.",
        "Raise Motion to 35%. Mod 1 now sweeps the comb over two bars. Leave it running while you automate Balance from −65% on bar three to 0% on the final chord. That brings back the sides while the middle stays at full level.",
      ],
      listen:
        "Fold to mono after Diptych. The flourish should disappear and the chord should stay put. If the centre dips on the last chord, check that Balance stops at zero and trim Filter 2 Level until the limiter stays quiet.",
      controls: ["routing", "f1On", "f2Level", "motion", "balance"],
    },
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. The two selectors above the response show the model and instrument in each slot. The instrument’s mark follows the model. Lime and violet identify the slots throughout the circuit. The response fills its left side, from 20 Hz to 20 kHz and from −42 to +30 dB: Filter 1’s curve in lime, Filter 2’s in violet, and what comes out in ink, with a fainter line for the second channel where the two differ. While audio plays, the input’s spectrum is shaded behind and a ghost line shows the curve at rest. SINGS marks the frequency where a filter resonates on its own at its current setting. The curves are the response to a signal too quiet to clip; a model that saturates departs from them as it is driven. FreqShift moves every frequency, so it has no curve.",
    "Each filter has a numbered handle on its own curve. Drag it sideways for the cutoff and up and down for the resonance. Its ring shows where the routes put it at rest, and its dot where it plays now. On the right, CIRCUIT draws how the two are wired, each filter a plate named for its model and as bright as it is in the circuit; click a plate to open its filter’s page. Under the plates are the four routings, BALANCE and Link.",
    "Along the stage’s foot are five stations: Filter 1, Filter 2, Circuit, Follow and Output, each with a small live picture and its value line. Click one to open its page in the deck. The source strip at the top right holds M1 to M4, Env, Key, Bnd, Whl, Sld, AT and the matrix. A modulator’s chip opens its page, Env opens the Follow page, and the others open the matrix. The macro bar’s right end shows the last MIDI note and the voicing (Glide when it is above 0, and Quality) and opens the Output page. Diptych opens on the Filter 1 page at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size.",
  ],
  pages: [
    {
      title: "Filter 1 and Filter 2",
      body: [
        "Open either filter’s page from its station or circuit plate. Browse filters opens the same gallery as the model selector above the graph. The arrows step through all 45 models in browser order, from left to right across each row. The thumbnails compare a 1 kHz setting, 50% resonance and 35% shape. The filter page stays live as you choose. The picture shows the filter alone, in its light, with the other filter faint behind it. With Spread set apart from 0 in Serial or Parallel, the right channel’s curve is drawn behind the left’s. A caption says when the curve is small-signal because the model saturates. Drag the handle as on the stage.",
        "The browser groups the original 23 Studio models under HBA-2X9, Tract Form and Diptych. The MODEL menu keeps them in six families. Clean: LP 12, LP 24, HP 12, HP 24, BP 12, BP 24, Notch, Peak, Allpass and Morph, state-variable filters of one or two stages that stop just short of resonating on their own; Morph’s SHAPE moves it from low-pass through band-pass to high-pass. Analog: Ladder 6, 12, 18 and 24 (one to four poles) and Sallen-Key (a two-pole, 12 dB low-pass), circuits that saturate inside their feedback loop and can resonate on their own. Vari LP and Vari HP blend slopes from 6 to 36 dB per octave. Vari BP starts as a gentle low-pass and blends in one, two and then three band-pass stages as you raise SLOPE.",
        "Formant: Vowel walks the cutoff through the vowels A, E, I, O and U, from 120 Hz to 7.68 kHz, with three formants on each; Stagger 5 is five resonant band-passes from 0.36 to 2.55 times the cutoff, with notches between them. Comb: Comb+ has teeth at the tuned pitch and every multiple of it; Comb− at the pitch and its odd multiples. FreqShift moves each partial by the same number of hertz. The base shift centres at 1 kHz and reaches ±1600 Hz. Except in Mid/Side, a stereo offset starts at ±1.2 Hz and widens to ±6.2 Hz with FEEDBACK.",
        "Nitride’s four-pole low-passes differ in their feedback and tone. Sine LP 24 bends the feedback with a sine wave, Comp LP 24 saturates the input and feedback, and Edge LP 24 blends in the second pole. Diode 18 uses three poles. Morph 12 sweeps through a notch at 50%. Phase Warp mixes a chain of six allpasses with the original signal.",
        "Kymogram’s sixteen models use twelve poles each. Try Vocal Ah-Ee or Wing Phaser and move MORPH between the two designs. TRANSFORM narrows the resonances as you turn it up. FREQUENCY is a reference position for the entire map. Its 20 Hz to 20 kHz range covers three to seven octaves depending on the model. The middle of the control, about 632 Hz, plays the original register. Key tracking and Spread move this control, so individual poles travel a smaller interval.",
        "The INSTRUMENT menu appears for Nitride and Kymogram. These selections stay with the preset and session. Choose Studio in this menu to hear the previous MODEL setting and its automation again. Selecting any HBA-2X9, Tract Form or Diptych tile also returns control to MODEL. The original 23 automation positions are unchanged.",
        "Each model names its own controls, and the page renames the first three to match. CUTOFF reads TUNE on the combs, VOWEL on the Vowel and SHIFT on FreqShift. RESONANCE reads FEEDBACK on the combs and FreqShift and FOCUS on the Vowel. SHAPE controls the slope on Vari filters and changes character with the chosen model. Controls that have no effect dim. SPREAD recedes in Left/Right and Mid/Side, where each filter has a channel to itself. Changing the model crossfades from the old one over 10 ms.",
      ],
      sections: ["Filter 1", "Filter 2"],
    },
    {
      title: "Circuit",
      body: [
        "ROUTING wires the two. Serial feeds Filter 1 into Filter 2. Parallel plays both on the same input and adds them. Left/Right gives Filter 1 the left channel and Filter 2 the right. Mid/Side gives Filter 1 the mid and Filter 2 the side. A filter that is off is a wire in Serial and an open branch in Parallel (with both off, the signal passes dry); in Left/Right and Mid/Side its channel passes untouched. Changing the routing crossfades over 10 ms.",
        "BALANCE leans the sound on one filter: at −100% Filter 1 alone, at +100% Filter 2 alone, and both whole at 0. In Serial the filter it leans away from fades toward a wire; in Parallel its branch fades out; in Left/Right Balance is the stereo balance; in Mid/Side it is the width, from mid alone to side alone. Link Filter 2 to Filter 1 makes Filter 2’s cutoff move by the same interval as whatever moves Filter 1’s (a route, a macro or the played note), so the two keep the interval they were set at. Setting Filter 1’s cutoff by hand leaves Filter 2’s where it is.",
        "The page’s picture is the whole plug-in in to out, with Input, Output and Mix and without the limiter: Magnitude, or Phase from −180° to +180°, drawn as dots so a wrap reads as a jump. Under Left/Right and Mid/Side it shows both channels. Both filters’ handles are on it, and beside it are Balance, Mix, both cutoffs, both resonances and Motion.",
      ],
      sections: ["Circuit"],
    },
    {
      title: "Follow",
      body: [
        "The follower turns how loud a signal is into the Env source, from 0 to 1, for the matrix to route to anything. LISTENS TO picks the input (after Input) or the sidechain. To use the sidechain, turn on Diptych’s sidechain input in your host (it is off by default) and send a track to it; while it is off, Sidechain listens to the input. The follower reads the louder of the two channels.",
        "SENS sets how hard it hears, ATTACK how long it takes to rise 90% of the way to a louder level, and RELEASE how long it takes to fall 90% of the way. The picture draws the rise and the fall at those times; drag its two handles to set them. While audio plays, a line marks where the follower is now.",
      ],
      sections: ["Follow"],
    },
    {
      title: "Output",
      body: [
        `The voicing column holds QUALITY: the filters and their drives run 2×, 4× or 8× oversampled. ${ON_RENDER} GLIDE sets how long the Key source takes to come 90% of the way to a new note. Limit turns the limiter on. INPUT sets the level into the filters, OUTPUT the level of everything that leaves, dry and filtered, and MIX the balance of the two. The dry signal takes the same oversampling round trip as the filtered one, so the two stay in phase at any Mix.`,
        "LEVELS shows the input’s and output’s sample peaks from −60 to +6 dBFS, the limiter’s gain reduction, and the latency in samples and milliseconds. With Limit on, a look-ahead limiter holds sample peaks at CEILING, followed by a soft clip there; peaks between samples can pass. With Limit off, a soft clip from +6 dBFS and a hard cap at +12 dBFS stay. The latency is the limiter’s look-ahead plus the oversampling, and Diptych reports it to your host.",
        "Diptych tells your host how long it rings on after the input stops, from the cutoffs and resonances its routes can reach. A filter that can resonate on its own there, the ladders among them, reports an endless tail.",
      ],
      sections: ["Output"],
    },
    {
      title: "Motion and the matrix",
      body: [
        "Four modulators, Mod 1 to Mod 4, each with its own page. Mod 1 is on in a new Diptych and the others are off. Each has a shape (Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift or ADSR), a MODE, a LENGTH or a RATE, SPEED, FEEL, PHASE, SWING or SUSTAIN, and DEPTH. FOLLOW makes a modulator play another’s shape at RATIO. Retrig, Envelope and Free R start from a MIDI note, so they need MIDI sent to Diptych. What a modulator sends is its shape times its Depth times Motion. A host can automate a modulator’s Speed and Motion; a macro or a route can move its Phase, Depth, Rate, Sustain, Speed and Swing.",
        "The matrix holds thirty-two routes. Its sources are the four modulators, Env (the follower), Key, Bend, Wheel (CC1), Slide (CC74, 0 at 64), Pressure (channel or polyphonic aftertouch) and the eight macros. Key is the last note held, glided by Glide: 0 at middle C, so a Key route to a cutoff at +100% tracks the note one semitone per semitone, and the cutoff as set is the cutoff at middle C. Key stays on the last note after you let go. Bend is the pitch wheel in semitones, ±2 unless your controller sets another range with RPN 0, so a Bend route to a cutoff at +100% bends it by the same interval. A full-depth route moves a cutoff eight octaves.",
        "Each route can be scaled by a second source. Click the × at the end of a row and pick Scaled by and a source; right-click it to clear it. A source that runs from 0 to 1 lets the route through by its value, and one that runs either way by its value brought into 0 to 1. Destinations are grouped as Filter 1, Filter 2, Circuit, Follower, Output and Motion; models, switches, Quality, Glide and the macros are not destinations.",
        "Init’s routes are a start: Mod 1 sweeps Filter 1’s cutoff an octave and a half each way (at full Motion), the wheel opens it by up to two octaves, pressure adds up to 30% resonance, slide moves Filter 2’s cutoff up to two octaves either way, and Bend moves both cutoffs. Its macros are Open, Reso, Drive, Second, Edge, Balance, Motion and Dry.",
      ],
      sections: ["Matrix", "Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters, so a controller’s first bank holds them.",
    "f{n}Cutoff":
      "Shown with its note. A full-depth route moves it eight octaves.",
    "f{n}Res":
      "Feedback on the combs and FreqShift, Focus on the Vowel. The clean models stop just short of resonating on their own.",
    "f{n}Shape":
      "At 50%, Diptych Morph gives a band-pass and Nitride Morph 12 gives a notch. Kymogram blends its two designs.",
    "f{n}Drive":
      "Up to 30 dB. A signal too quiet to clip comes up by up to 6 dB, and at 0 it is clean for anything under 0 dBFS.",
    "f{n}Spread":
      "At +100% the left is half an octave below and the right half an octave above; negative turns that round.",
    "f{n}Model":
      "The 23 Studio filters cover Clean, Analog, Slope, Formant, Comb and Shift.",
    "f{n}Instrument":
      "Choose Studio for the automated Model control, or one of the six Nitride or sixteen Kymogram filters.",
    routing:
      "Serial feeds Filter 1 into Filter 2, and Mid/Side gives Filter 1 the mid and Filter 2 the side.",
    balance: "−100% is Filter 1 alone, +100% Filter 2 alone.",
    link: "A route, a macro or the played note on Filter 1 carries Filter 2; setting Filter 1’s cutoff by hand leaves Filter 2’s where it is.",
    limit: "Off, a hard cap at +12 dBFS stays as well.",
    envSource:
      "While the host’s sidechain input is off, Sidechain hears the input.",
    quality: "Presets, undo and A/B leave it alone.",
    glide: "Not a modulation destination.",
    "mod{n}Speed": "The only one of a modulator’s values a host can automate.",
    "mod{n}Shape":
      "Custom plays the drawn curve, Drift is a smooth random walk, and ADSR a rise, fall, plateau and release.",
    "mod{n}Mode":
      "Sync follows the host’s position; Retrig restarts on each MIDI note; Envelope plays once from the note; Free and Free R run in Hz, Free R restarting on each note.",
  },
};

export default manual;
