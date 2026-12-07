// Valence's manual: its pages and every parameter, as products/valence's code makes them
// (core/include/vl, engine/src, ui/src, plugin/src, and the shared filters and character stage in modules/dsp).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Valence is a polyphonic synthesizer of up to sixteen voices. Each voice has two oscillators (saw stacks, classic shapes, wavetables, and pulsar and FM modes that read the tables), a sub an octave below and noise. They run through two filters with a saturation stage between them, and a character stage, phaser, chorus, tape delay and reverb follow.",
    "The two filters can run one after the other, side by side, or split between the oscillators, and the saturation can sit between them or after the second. The window draws this signal path as a beam of light whose height is frequency: the light at each stage is the spectrum measured there in the engine, and the filters, the drive, the mix and the output on it are handles.",
  ],
  quickStart: [
    "Insert Valence on an instrument track and play chords. In Poly 16 it plays up to sixteen notes.",
    "Open the library from the preset name. Every factory preset has its own eight macros; move them first.",
    "On the beam, drag the FILTER 1 plate up and down to sweep its cutoff, and sideways to set its resonance. Drag the SATURATE block up and down for Drive.",
    "Click a station under the beam (SOURCE, MIX, FILTER 1, SATURATE, FILTER 2, SPACE or OUT) to open its page in the deck. On the Source page, pick Osc 1’s mode and table.",
    "Change ROUTE at the top left of the beam to hear the filters in series, in parallel or split between the oscillators.",
    "Drop a .wav, .aif, .aiff or .flac file on the window to turn it into the User WAV table. Osc 1 switches to it straight away.",
  ],
  layout: [
    "The window is the studio’s: the top bar, the signal path, the deck of pages and the macro bar. The signal path is drawn as a beam from 40 Hz at the bottom to 20 kHz at the top, and the light in it at each stage is measured from the engine. Along the rail under it are the stations, in the order the sound passes them: SOURCE, MIX, FILTER 1, SATURATE, FILTER 2, SPACE and OUT. Click one to open its page. In Parallel and Split the beam divides into two lanes between a SPLIT and a SUM.",
    "ROUTE sits at the top left of the beam, and the source strip, captioned MOTION, at its top right: Vel, Wheel, AT, Slide, Bend, Key, Env A, Env F, LFO 1, LFO 2 and Matrix. Env A, Env F, LFO 1 and LFO 2 open their own pages; the others open the matrix.",
    "The beam’s handles work as controls do. Drag a filter plate up and down for its cutoff (the beam’s height is the whole 40 Hz to 20 kHz) and sideways for its resonance; the resonance moves only once the hand has clearly gone sideways. The wheel over a plate sets its resonance. Drag the SATURATE block, the MIX lens or the OUT meter up and down for Drive, the oscillator balance or the output level. Hold Shift for fine moves, double-click to reset, and right-click for the control’s menu. The OUT meter reads the peak, and LIMITING while the limiter works.",
    "The macro bar’s right end shows the note held and sums up the voicing, and opens the Output page. Valence opens on the Filter 1 page at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size. Voice mode, bend range, octave, oversampling, routing, the cutoff link and most LFO settings are setup choices rather than host parameters, so a host can’t automate them.",
  ],
  pages: [
    {
      title: "Source",
      body: [
        "The Source page has three tabs: OSC 1, OSC 2 and SUB · NOISE. Both oscillators have the same eight modes. Saw Stack is up to nine detuned saws: DENSITY sets how many (a fraction fades the last one in), DETUNE how far apart they are, and SPREAD how wide they pan, with the centre saw in the middle; the stack’s level stays steady as the count changes. Away from 50%, SHAPE · WIDTH blends the saws toward pulses. Pulse Stack is nine detuned pulses: SHAPE · WIDTH sets their width and MORPH spreads the widths apart. Classic VA is a band-limited saw, pulse, triangle and sine: MORPH crossfades between two of them (saw to pulse with the first table; the table’s place in the list picks the pair) and SHAPE · WIDTH sets the pulse width.",
        "The other modes read a TABLE. Wavetable plays one of sixteen band-limited tables of 32 frames, and MORPH moves through the frames. WavePWM subtracts the table from a copy of itself offset by SHAPE · WIDTH. Formant and Grain play two overlapping windowed grains of the table, with SHAPE · WIDTH setting the grains’ formant; in Grain, DETUNE shortens the grains. TZFM is through-zero FM: a sine modulates the table’s pitch at a ratio MORPH picks (1 to 7), SHAPE · WIDTH sets the depth, and DETUNE detunes the right side against the left. DENSITY, DETUNE, SPREAD, MORPH and SHAPE · WIDTH live on the OSC 1 tab but play on both oscillators (Osc 2 stacks at most five saws), and each dims when neither oscillator’s mode reads it.",
        "The OSC 1 picture shows the swarm’s voices drifting at their real detune, or the table’s frames receding with the live one lit. Drag it to set Detune or Morph. Under it, MIX shows Osc 1, Osc 2, Sub and Noise as levels; drag each to set it. The OSC 2 tab holds the balance (OSC 1 : OSC 2, an equal-power crossfade), HARD SYNC, SEMITONES, FINE, PHASE FM and RING MOD.",
        "SUB · NOISE holds the sub and the noise. The sub plays an octave below Osc 1. Sine, Triangle and Square go through the filters with the oscillators. Direct Sine and Direct Tri go straight to the output: in mono, after the effects and the mono crossover, untouched by the filters and the saturation. Direct Punch is a direct sine that starts 18 semitones above and falls to pitch within a few tens of milliseconds. Noise is stereo white noise, at the same level whatever the oversampling.",
        "A User WAV is a file dropped on the window: it is summed to mono, cut into 32 frames and resynthesized into a band-limited table, and it is kept with the session. Dropping one switches Osc 1 to the User WAV table, and to Wavetable if Osc 1 was Saw Stack, Classic VA or Pulse Stack, as one undo step. Until a file is dropped, User WAV plays the Neuro Growl table.",
      ],
      sections: ["Source"],
    },
    {
      title: "Route",
      body: [
        "ROUTE, at the top left of the beam, wires the two filters. Serial 4 runs Filter 1, the saturation, then Filter 2, and Filter Balance crossfades between the sound after Filter 1 and after Filter 2. Serial 6 adds a resonant two-pole low-pass after the saturation, tuned 8% above Cutoff 1 and following Res 1, before Filter 2; its output is always Filter 2’s, so Filter Balance does nothing there.",
        "Parallel sends the same mix into both filters (the SPLIT reads 50 : 50), and Filter Balance mixes their outputs. Split sends Osc 1, the filtered sub and half the noise into Filter 1, and Osc 2, the ring modulation and the other half of the noise into Filter 2. In both, saturation before Filter 2 sits on Filter 1’s lane only; after Filter 2, it is on the two lanes summed.",
      ],
      sections: ["Route"],
    },
    {
      title: "Filter 1",
      body: [
        "The row along the top picks Filter 1’s model, from the studio’s shared filters. LP 24 and LP 12 are state-variable low-passes, with HP 12, BP 12 and Notch beside them; the state-variable models stop short of self-oscillation. Ladder 24, 18, 12 and 6 tap a four-pole ladder after four, three, two or one poles. It self-oscillates from about 90% resonance, and a faint noise floor lets it ring from silence. Vowel is three formant filters: the cutoff walks through the vowels A, E, I, O and U, and Resonance focuses them. Comb+ and Comb− are feedback combs whose lowest tooth sits on the cutoff: Comb+ has teeth at every multiple of it, Comb− at the odd ones; Resonance sets the feedback. Stagger 5 is five resonant band-passes from 0.36 to 2.55 times the cutoff, summed so notches fall between the peaks. FreqShift moves every partial by the same number of hertz: none with the cutoff at 1 kHz, out to 1600 Hz either way at the ends, with Resonance adding feedback and a few hertz between left and right. VariSlope is a low-pass whose slope Resonance sets with its resonance: the more resonance, the steeper, up to 36 dB/octave.",
        "RESPONSE is measured from the engine’s own filter at −34 dBFS, over the light it shapes and the waveform leaving it. The curve follows the cutoff as modulation plays it, so it moves as the sound does; its handle stays on the cutoff as the controls hold it: drag it across for the frequency, and up and down for the resonance. For FreqShift the picture shows a low A’s partials and where the shift moves them. The FILTER ENVELOPE beside it is Env F, which both filters share.",
        "Key Track moves both cutoffs with the note, around C4 (note 60): at 100% they follow the note an octave per octave. Saturate after pole 1 is the ladders’ drive: on, the ladder saturates after its first pole, so that pole softens the top of the input first; off, it saturates the input. It changes the ladder models only, in both filters.",
      ],
      sections: ["Filter 1"],
    },
    {
      title: "Saturate",
      body: [
        "The saturation runs on every voice, between the filters, inside the oversampled engine. Light Asym, Soft Asym and Tube Asym are asymmetric soft clippers, at 2:1, 7.6:1 and 4:1 between their two sides, so they add even harmonics. Hard Asym is a hard clipper with a bias that grows with Drive. Parabolic C1 leaves the signal clean below −6 dBFS and rounds it into a hard ceiling. Sine Fold folds the wave back on itself, Digital Wrap wraps it round like an overflowing number, Rectifier folds the negative half up for octave grit, and Soft Bounce rebounds softly off each rail. Bit/Rate holds samples, from 96 kHz down to under 4 kHz, and cuts bits as Drive rises. Key Crush holds samples at a rate that follows the note, so its aliasing stays in tune. Bright Drive, Mid Drive, Scoop Fuzz, Octave Fuzz and Metal Fuzz are voiced overdrives, with their own EQ before and after.",
        "Drive raises the input and lowers the output together, so the level stays near where it was. Most curves are anti-aliased on top of the oversampling; Bit/Rate and Key Crush alias on purpose. A DC blocker follows. Saturate after Filter 2 moves the stage from between the filters to after Filter 2 (the beam’s label says after F2).",
        "TRANSFER draws the curve at the current Drive, against a dashed straight line; drag it up and down for Drive. HARMONICS shows the 2nd to 7th harmonics it adds to a sine. FILTER BALANCE sits here too. CHARACTER, on the right, colours the voices summed, before the effects: Clean leaves them alone; Vintage Air adds a gentle 1.65 dB shelf at 16.5 kHz; Sub Boost lifts 68 Hz by 3.8 dB, dips 285 Hz by 1.5 dB and soft-clips; Disperser smears the phase below about 400 Hz without changing the level; Fixed-Pt 24 rounds the signal to a coarse fixed-point grid with dither, with a little air; Bass Enhancer lifts 58 Hz by 4.4 dB and adds odd harmonics to the lows below 155 Hz; Stereo Wide widens everything above 175 Hz; Speaker Cab is a cabinet’s EQ (a lift at 108 Hz, a scoop at 380 Hz, presence at 2.2 kHz and a low-pass at 6.8 kHz) with a soft clip.",
      ],
      sections: ["Saturate"],
    },
    {
      title: "Filter 2",
      body: [
        "Filter 2 has the same models as Filter 1, except that its only ladder is Ladder 24, and it adds Bypass, which passes the sound untouched. Its page is laid out as Filter 1’s. Filter 2 follows Key Track as Filter 1 does, and takes three quarters of the filter envelope’s sweep.",
        "Follow Filter 1 cutoff (Link cutoff to Filter 2 on the Filter 1 page) makes Filter 2 ride Filter 1: Cutoff 2 becomes an offset, Cutoff 1 times Cutoff 2 ÷ 2.4 kHz, so at 2.4 kHz the two match. Filter 2 then follows Filter 1’s key tracking, envelope and modulation, and its RESPONSE shows where it really is.",
      ],
      sections: ["Filter 2"],
    },
    {
      title: "Space",
      body: [
        "“Phaser, chorus, tape delay and reverb, in that order.” They follow the character stage and are shared by every voice. The phaser is twelve all-pass poles a side, swept between 200 Hz and 3.6 kHz with left and right a quarter-cycle apart, with feedback; at 100% it is half wet. The chorus is two slowly modulated delay lines a side, crossed between the sides.",
        "The delay is a ping-pong tape delay: the left echo comes at Delay Time and the right at three quarters of it, each feeding the other at a fixed 42%, through a band of 120 Hz to 4.6 kHz with gentle saturation, wow and flutter. A change of Delay Time glides, bending the echoes’ pitch as tape does. The reverb is a four-line feedback network: REVERB RT60 is how long its tail takes to fall 60 dB at 1 kHz, and the highs fall sooner.",
        "ONE HIT, AFTERWARDS draws what one hit becomes over 2.4 s: the dry hit, the echoes at the engine’s own times and levels (left above the line, right below), and the reverb’s tail beneath them. The Delay handle sets the first echo’s time across and its level up; the Reverb handle sets the tail’s length across and its level down.",
      ],
      sections: ["Space"],
    },
    {
      title: "Output",
      body: [
        "The voicing column: VOICE is how notes play. Poly 16 plays up to sixteen voices, taking the quietest releasing voice, then the oldest, when it runs out. Mono plays one voice and starts the envelopes on every note; releasing a note returns to the one still held. Legato is Mono with overlapping notes tied, so the envelopes carry on. Mono Punch is Mono with a lift on every note: Filter 1’s cutoff up to 1.8 octaves higher and the level up to 55% louder, gone within a few tens of milliseconds. Unison 2x and Unison 4x play two or four voices per note, detuned by Hyper Detune and panned left and right by Hyper Spread. Uni 4x LFO is Unison 4x with each voice reading the LFOs a quarter of a cycle apart. BEND sets the pitch wheel’s range, and an RPN 0 message from your controller can set it too. MPE On plays an MPE controller: a note on each of channels 2 to 16 is its own voice, bent by its own channel (48 semitones either way until an RPN 0 on those channels sets another range) on top of channel 1’s wheel, and pressed and slid by its own channel, so Aftertouch, MPE Slide and Bend move each note on its own. Channel 1’s wheel, the mod wheel, sustain and All Notes Off still reach every voice; a member channel’s own sustain, All Notes Off and polyphonic pressure reach only its notes. Your session keeps it, presets and A/B leave it as it is, and with MPE Off every channel plays as one. OCTAVE shifts the instrument by up to two octaves either way, and QUALITY runs the voices at 1×, 2× or 4× oversampling. ON RENDER sets the step a bounce or export plays at when your host renders offline: As live, or a step above the one you play at. Your session keeps it, presets and A/B leave it as it is, and a host that renders in real time plays the live step. Sustain (CC64) holds notes.",
        "Glide slides each new note in from the last note played, in every voice mode, on an RC curve that arrives at the glide time; the graph above shows the curve. OUTPUT sets the level into a true-peak limiter that holds the output under −0.3 dBFS with 1.5 ms of look-ahead. MONO BELOW sums left and right to mono below its crossover; at its lowest it is off. AT THE OUTPUT shows the spectrum leaving Valence, the band summed to mono (drag across to set it) and how much the limiter takes off. VOICES lights one dot per sounding voice.",
      ],
      sections: ["Output"],
    },
    {
      title: "Env A and Env F",
      body: [
        "Env A shapes each voice’s level, and Env F sweeps the filters. Each stage is a one-pole curve, as an analog envelope’s is, scaled so its time is true: the attack peaks at the attack time, and decay and release close 60 dB of their gap in theirs. An envelope started again during its release rises from where it is. Velocity sets a voice’s level too, from a quarter at the softest to full.",
        "AMOUNT (ENVELOPE on the filter pages) sets how far Env F moves the cutoffs: up to 5.2 octaves on Filter 1 at full velocity, scaled down to 45% of that at the softest, and three quarters as far on Filter 2. Negative sweeps them down. Env F also feeds the LFOs’ Env destinations, and both envelopes are matrix sources.",
      ],
      sections: ["Env A", "Env F"],
    },
    {
      title: "LFO 1 and LFO 2",
      body: [
        "Each LFO has a shape, a mode, a length or rate, Feel, Speed, Phase, Swing and Depth, with the curve editor and shape strip. Both LFOs are shared by every voice and follow the newest note: Retrig, Envelope and Free R start again with it. In Envelope mode the LFO plays once from the note, holds at SUSTAIN while the note is held and, with Loop to sustain on, repeats up to it.",
        "MOVES sends the LFO to one destination of its own, scaled by DEPTH; routes from the LFO in the matrix take its full swing whatever DEPTH is. LFO 1 moves Cutoff 1 or both cutoffs (up to 3 octaves either way), Wave Morph, Pitch (up to 1.5 semitones), Hyper Detune, Shape / PW, Filter Bal or Drive. LFO 2 moves Wave Morph, Cutoff 2, Osc 2 Pitch (up to 2 semitones), Shape / PW, Phaser Freq (the phaser’s sweep), FM Amount, Res 1 or Pan.",
        "Filter FM, on either LFO, lets Osc 1 move Filter 1’s cutoff at audio rate: with LFO 2, DEPTH sets how much; with LFO 1, the LFO sweeps it from none to DEPTH. The Env destinations (Env Morph and Env Drive on LFO 1; Env FM, Env Sync and Env Pitch on LFO 2) hand the LFO’s DEPTH to the filter envelope instead: Env F then moves Wave Morph, Drive, Phase FM or Hard Sync, or the pitch by up to 24 semitones, and the LFO’s own wave goes there unused.",
      ],
      sections: ["LFO 1", "LFO 2"],
    },
    {
      title: "Matrix and responses",
      body: [
        "The matrix holds sixteen routes. Its sources are Velocity, ModWheel (CC1), Aftertouch (channel or polyphonic pressure), MPE Slide (CC74, centred at 64), KeyTrack (0 at C4, reaching ±1 three octaves either side), Env Amp, Env Filt, LFO 1, LFO 2, the eight macros and Bend (the pitch wheel, −1 to +1 of its range). With MPE On, Aftertouch, MPE Slide and Bend are each note’s own channel’s; a route to what every voice shares, such as the LFOs and the effects, follows the newest held note’s, and channel 1’s once no member channel’s note is held. Its fifty-one destinations are Valence’s continuous controls, grouped as Oscillators, Filters, Envelopes, LFOs, Effects and Voice, with Pan and Phaser Hz, which have no control of their own. A route to the Output control moves each voice’s level, by up to 24 dB at full depth.",
        "Routes to what a voice plays follow that voice’s own velocity, key and envelopes. The LFOs, the effects and the mono crossover are shared, so routes to them follow the newest note. In the init patch, aftertouch opens Filter 1 by 0.45 and Filter 2 by 0.35 of an octave and moves Wave Morph, and the wheel deepens LFO 1; the factory presets carry their own routes.",
      ],
    },
  ],
  parameters: {
    "macro{n}":
      "A macro: moves whatever the matrix routes it to. The first eight host parameters, so a controller’s first bank holds them.",
    "cutoff{n}":
      "The filter’s cutoff. Vowel reads it as the vowel, the combs as their lowest tooth, and FreqShift as the shift (none at 1 kHz). With the cutoffs linked, Cutoff 2 is an offset from Cutoff 1 instead.",
    "res{n}":
      "The filter’s resonance. On Vowel it focuses the formants, on the combs it is the feedback, on FreqShift the feedback and stereo spread, and on VariSlope it also steepens the slope.",
    drive:
      "How hard the voices drive the saturation. The output comes down as the input goes up, so the level stays near where it was.",
    filterBalance:
      "Mixes the two filters’ outputs, from Filter 1 alone to Filter 2 alone, half of each at Center. In Serial 4 it crossfades the sound after Filter 1 with the sound after Filter 2. Does nothing in Serial 6.",
    hyperDetune:
      "How far apart the stacked saws or pulses are tuned. It also detunes the unison voices, shortens Grain’s grains and detunes TZFM’s right side.",
    hyperDensity:
      "How many saws or pulses the stack plays, from 1 to 9; a fraction fades the last one in. Osc 2 plays at most 5.",
    wtMorph:
      "Moves through the table’s 32 frames. Classic VA crossfades between two shapes, Pulse Stack spreads its pulse widths, and TZFM picks its ratio. Saw Stack ignores it.",
    "osc{n}Mode":
      "The oscillator: Saw Stack, Classic VA, Wavetable, WavePWM, Formant, Pulse Stack, Grain or TZFM.",
    "osc{n}Wave":
      "The table the oscillator reads: one of sixteen factory tables, or User WAV, made from a dropped file.",
    hyperSpread:
      "How wide the stack pans, the centre voice staying in the middle. It also spreads the unison voices, and widens Formant, Grain and TZFM.",
    osc1Shape:
      "Saw Stack: blends the saws toward pulses away from 50%. Pulse Stack, Classic VA and WavePWM: the pulse width. Formant and Grain: the formant. TZFM: the FM depth. Wavetable ignores it.",
    subLevel: "The sub’s level.",
    subShape:
      "Sine, Triangle or Square an octave below Osc 1, through the filters; or Direct Sine, Direct Tri or Direct Punch, straight to the output in mono. Direct Punch starts 18 semitones high and falls to pitch.",
    noiseLevel: "The level of stereo white noise in the mix.",
    osc2Semi: "Osc 2’s pitch against Osc 1, in whole semitones.",
    osc2Fine: "Osc 2’s fine tuning, in cents.",
    oscBalance:
      "The balance between Osc 1 and Osc 2, an equal-power crossfade: at the middle each plays at 71% of its full level.",
    syncAmount:
      "Restarts Osc 2 on every cycle of Osc 1 and raises Osc 2 by up to two octaves, so turning it up sweeps the synced tone.",
    fmAmount: "How far Osc 1 modulates Osc 2’s phase.",
    ringMod: "Adds Osc 1 times Osc 2 to the mix.",
    filt1Type:
      "Filter 1’s model: LP 24, LP 12, Ladder 24, 18, 12 or 6, HP 12, BP 12, Notch, Vowel, Comb+, Comb−, Stagger 5, FreqShift or VariSlope.",
    filt2Type:
      "Filter 2’s model: as Filter 1’s, with only Ladder 24 among the ladders, and Bypass, which passes the sound untouched.",
    filterRouting:
      "Serial 4: Filter 1, saturation, Filter 2. Serial 6: the same with two more poles after Filter 1. Parallel: both filters hear the same mix. Split: Osc 1 and the sub into Filter 1, Osc 2 and the ring into Filter 2.",
    cutoffLink:
      "Makes Filter 2 ride Filter 1: its cutoff becomes Cutoff 1 times Cutoff 2 ÷ 2.4 kHz, and follows Filter 1’s key tracking, envelope and modulation.",
    keyTrack:
      "How far both cutoffs follow the note, around C4. At 100% they move an octave per octave.",
    satType:
      "The saturation’s curve: Off, or one of sixteen shapers and drives.",
    satPost:
      "Moves the saturation from between the filters to after Filter 2 (in Parallel and Split, after the two are summed).",
    ladderPreSat:
      "On, the ladder models saturate after their first pole, which softens the input’s top first; off, they saturate the input. Changes the ladders in both filters.",
    vintageAir:
      "The character stage on the summed voices, before the effects: Clean, Vintage Air, Sub Boost, Disperser, Fixed-Pt 24, Bass Enhancer, Stereo Wide or Speaker Cab.",
    filtEnvAmt:
      "How far Env F moves the cutoffs: up to 5.2 octaves on Filter 1 at full velocity, three quarters as far on Filter 2. Negative sweeps down.",
    ampAttack: "How long the level takes to rise to full.",
    ampDecay:
      "How long the level takes to fall to the sustain level (60 dB of the gap).",
    ampSustain: "The level held while the key is down.",
    ampRelease:
      "How long the level takes to fall 60 dB after the key is let go.",
    filtAttack: "How long the filter envelope takes to rise to full.",
    filtDecay:
      "How long the filter envelope takes to fall to its sustain level.",
    filtSustain: "The filter envelope’s level while the key is down.",
    filtRelease:
      "How long the filter envelope takes to fall 60 dB after the key is let go.",
    "lfo{n}Shape":
      "The LFO’s wave: Sine, Triangle, Ramp up, Ramp down, Square, Steps, Custom (the drawn curve), Drift (a smooth random walk) or ADSR.",
    "lfo{n}Mode":
      "Sync follows the host; Retrig restarts on each new note; Envelope plays once from the note; Free runs in Hz on its own clock; Free R restarts it on each new note.",
    "lfo{n}Length":
      "The LFO’s cycle in the Sync, Retrig and Envelope modes, from 32 bars to 1/32.",
    "lfo{n}Feel": "Straight, Dotted (×1.5) or Triplet (×2/3) lengths.",
    "lfo{n}Rate": "The LFO’s rate in the Free modes.",
    "lfo{n}Speed":
      "Reads the cycle faster or slower in musical steps, from ÷4 to ×4.",
    "lfo{n}Phase": "Where the LFO’s cycle starts. LFO 2 starts at 270°.",
    "lfo{n}Swing":
      "Delays every second sixteenth, in the host’s time: 50% is straight.",
    "lfo{n}Sustain":
      "In Envelope mode, where the cycle holds while the note is held.",
    "lfo{n}Loop":
      "In Envelope mode, repeats from the start to the sustain point while the note is held.",
    lfo1Dest:
      "What LFO 1 moves: Cutoff 1, Cutoff 1+2, Wave Morph, Pitch, Hyper Detune, Shape / PW, Filter Bal, Drive or Filter FM; or Env Morph or Env Drive, where Env F moves it instead.",
    lfo2Dest:
      "What LFO 2 moves: Wave Morph, Cutoff 2, Osc 2 Pitch, Shape / PW, Phaser Freq, FM Amount, Res 1, Pan or Filter FM; or Env FM, Env Sync or Env Pitch, where Env F moves it instead.",
    "lfo{n}Amt":
      "How far the LFO moves its MOVES destination; negative turns it upside down. For an Env destination, how far Env F moves it.",
    phaserMix: "How much phaser is heard; at 100% it is half wet.",
    phaserRate: "How fast the phaser sweeps.",
    chorusMix: "How much chorus is heard.",
    delayMix: "The level of the delay’s echoes.",
    delayTime:
      "The left echo’s time; the right comes at three quarters of it. A change glides, as tape does.",
    reverbMix: "How much reverb is heard.",
    reverbDecay:
      "How long the reverb takes to fall 60 dB at 1 kHz (REVERB RT60 on the Space page).",
    playMode:
      "Poly 16, Mono, Legato, Mono Punch (a lift of cutoff and level on each note), Unison 2x, Unison 4x, or Uni 4x LFO (each unison voice reads the LFOs a quarter-cycle apart).",
    glide:
      "How long each new note takes to slide in from the last one. Off at 0.",
    bendRange:
      "The pitch wheel’s range. An RPN 0 message from your controller can set it too.",
    octave: "Shifts the whole instrument by up to two octaves either way.",
    quality:
      "Runs the voices at 1×, 2× or 4× the host rate. Presets and undo leave it as it is.",
    outputGain:
      "The level into the limiter, which holds the output under −0.3 dBFS. A matrix route to it moves each voice’s level instead.",
    monoSubHz:
      "Below this frequency left and right are summed to mono. Off at its lowest.",
  },
};

export default manual;
