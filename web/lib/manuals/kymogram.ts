// Kymogram's manual: its caliper stage, eight deck stations, Motion modulators and every parameter, as
// products/kymogram's code makes them (core/include/vn/params.h, sample.h and loop_law.h, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";
import { MICROTUNING, MPE_PLAY, ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Kymogram is a twelve-voice polyphonic, mono, legato and MPE sampler synthesizer built for Jungle, Drum & Bass, UK Garage, Footwork, Techno, House, Halftime and experimental music. Each voice plays one of 24 built-in sources — twelve scan tables of 64 frames and twelve samples — or a sample of your own, in Chromatic, Wavescan, Slice or Loop Synth mode, through a loop window you set with the caliper's jaws.",
    "Every voice then runs through a vintage converter, held at a clock from 4 kHz to 48 kHz, quantised to 6 to 24 bits (optionally on a µ-law curve) and smoothed by its output filter, and through a z-plane filter that morphs between two pole-zero shapes in sixteen models. The voices sum into bus drive, a stereo ensemble, a tempo-synced dub delay and a shimmer room, with a protective limiter at the output.",
  ],
  quickStart: [
    "Load Kymogram on a MIDI instrument track. A new instance opens on Init: the Minor 9 Stab sample, played chromatically through the Warm Tape LP filter.",
    "Press PLAY on the caliper to hear the audition while you hold it, or HOLD to keep it sounding while you shape the sound. The chip beside them picks what the audition plays from C4: one note, Min 7, Maj 7 or 9th. Or play from a keyboard or MPE controller.",
    "Drag across the waveform to move Start, and up and down to sweep the converter's Clock. Drag the left jaw to move Start while the window's end stays put, drag the right jaw or turn the mouse wheel to set Loop Length. Hold Shift for fine moves; double-click to reset Start and Loop Length.",
    "Drop an audio file anywhere on the editor, or press LOAD. Kymogram reads up to its first 30 seconds in mono or stereo, detects its pitch and places up to 16 slices on transients. Your session keeps the audio and its Additive analysis.",
    "Click the play-mode chip (or the Source station's PLAY MODE) to switch between Chromatic, Wavescan, Slice and Loop Synth. In Slice mode the slices appear as pills along the top of the waveform and play from C4 up.",
    "Open Engine, choose Granular and play a fresh note. Set Taps to 3 and pull the spacing handle to fan the reads out across the recording. Raise Spread to hear them separate in stereo.",
    "Press WAV to render the current sound, then drag it onto your DAW's timeline. Open the preset library from the top bar for 84 sounds. The Granular, Additive and Spectral categories have eight each. Try Threads on Glass Spindles, Stretch on Copper Keys and Isolate on Blue Hour. Each is the first macro.",
  ],
  examples: [
    {
      title: "Steal the double kick from bar two",
      preset: "Twelve Bit Rollers",
      setup:
        "Replace beat four of your break with a one-beat fill. Kymogram’s Jungle Break runs for two bars at 170 BPM. Its sixteen equal slices start on MIDI note 60, so each key gives you one eighth note of the groove.",
      steps: [
        "On TIME set MODE to Beats, FIT TO THE TEMPO to 2 bars and SPEED to 100%. Fit measures the full recording. The slices now follow the project tempo while the hits keep their pitch.",
        "Set SLICE KEYS to One Shot. Tap MIDI note 73. That slice contains two kicks a sixteenth apart in bar two. Note 74 is the snare right after them.",
        "Put a short 73 on beat four. Put 74 on the third and fourth sixteenths of that beat. Turn on Choke the slice before so the second snare cuts the first.",
        "For a variation, substitute 63 for 73. The opening hat now leads into a ghost snare.",
      ],
      listen:
        "Solo the fill and count two kicks, then two snares. If the last snare spills into the downbeat, switch SLICE KEYS to Gate, draw lengths of two, one and one sixteenths respectively and set Amp Release to 10 ms.",
      controls: [
        "timeMode",
        "timeFit",
        "sliceTrigger",
        "sliceChoke",
        "ampRelease",
      ],
    },
    {
      title: "Play a vowel as a lead oscillator",
      preset: "Siren Vowel",
      setup:
        "Leave a gap between vocal phrases for an instrumental answer. Use two bars of the same melody, a held MIDI note 65 sliding up to 68 on beat four of each bar. Overlap the notes for the Legato glide, then leave a sixteenth of silence at each bar line.",
      steps: [
        "On VOICING set MOTION and DRIFT to 0%. In SPACE turn DELAY down to 0%. This takes the slow LFO sweep off Start and clears the repeats for editing.",
        "In SOURCE leave Loop Synth on. Set START to 20% and LOOP LENGTH to 0.4%. That selects about 3.2 ms of Vocal Chop before Zero lock adjusts the ends. Kymogram repeats the window at the played frequency.",
        "In ENVELOPES set AMP RELEASE to 30 ms. Automate START to 70% in the second half of the gap before the next phrase. You’re now playing a later vowel from the same source. Try doubling LOOP LENGTH to 0.8% there to hear how the extra waveform detail changes the tone.",
        "Bring MOTION up to 25% over the final glide to let LFO 1 move the window again.",
      ],
      listen:
        "Compare the two sustained notes dry. If a buzz masks the vowel, increase CROSSFADE from 10% to 35% and audition the join again.",
      controls: ["motion", "start", "loopLength", "zeroLock", "loopXfade"],
    },
  ],
  layout: [
    "Kymogram follows the studio layout: top bar, stage, deck and the macro bar. The top bar holds Kymogram's mark (click for About), the preset name and its library, the CPU figure, Mutate and its amount, A/B compare, Undo/Redo and the output meter with the limiter's gain reduction. Kymogram opens at 1280 × 800, scaled to fit smaller screens.",
    "The caliper fills the left of the stage: the source's whole waveform (or, in Wavescan, a scan table's frames in depth with the one Start picks lit in front), the loop window between its jaws with the vernier slider's tenths engraved beneath, the crossfade drawn where it plays, a playhead for each sounding voice and, in Slice mode, a pill for each slice. Its header names the source and how it plays on the left and the converter's clock, bits, interpolation and output filter on the right; its foot holds PLAY, HOLD, the audition chord, the play mode, LOAD and the WAV drag-out.",
    "On the right of the stage sit three cards. Z-Plane draws the filter's poles and zeros on a polar map (frequency around the circle, low on the right; sharper nearer the rim) beside its response over the live spectrum, with a handle for Frequency across and Morph up. Converter draws each tick held and quantised as stairs and the output filter's line through them, and is a pad for Clock across and Bits up. Voices shows the output's stereo field, the twelve voices with the notes they play, and the stereo correlation.",
    "Below the stage, eight station tabs (Source, Time, Engine, Converter, Filter, Envelopes, Space, Voicing) open their deck pages, and the source strip beside them holds L1 to L4, F1, F2, FEnv, Vel, Key, Whl, AT, Sld and Matrix: drag a source onto any control to route it, or click it to open its page.",
  ],
  pages: [
    {
      title: "The caliper",
      body: [
        "The caliper is the source and its loop window at once. Drag across the waveform to move Start and up and down to sweep the converter's Clock: the first few pixels decide which. The left jaw moves Start while the window's end stays put, and the right jaw sets Loop Length, down to a single cycle; the mouse wheel sets Loop Length too. Shift moves finely, a double-click resets both, and a right-click opens Start's or Loop Length's menu for modulation and MIDI learn.",
        "In Slice mode the slices sit as pills along the top of the waveform: press one to play it, and its key is shown beneath. In Wavescan a scan table's frames stand in depth, the one Start picks lit in front, and a drag across scans them.",
        "PLAY sounds the audition while you hold it and HOLD keeps it sounding; the chip beside them sets what it plays from C4 (one note, Min 7, Maj 7 or 9th), and Slice mode always plays one slice. With Touch Play on, a press on the waveform sounds the audition too, until you let go. WAV renders the current sound as a stereo file — a four-note chord from C3 (one note in a mono mode), or each slice in turn an eighth apart in Slice mode — to drag onto your DAW's timeline.",
      ],
      sections: ["Setup"],
    },
    {
      title: "Source and the loop window",
      body: [
        "SOURCE picks one of twelve scan tables (Formant Choir, Spectral Metal, Brass Sweep, Bell Glass, Hollow Reed, Dark Reese, Acid Harmonic, Digital Organ, Bowed Formant, Crystal Pad, Sub Fold, Synth String), one of twelve samples (Minor 9 Stab, Tine Dub Chord, Jungle Break, Dusty Pad, Reese Sub, Vocal Chop, FM Metal Hit, Rave Whirl, Garage Organ, Industrial Loop, Glass Bells, Tape Choir) or User Sample, the file you loaded.",
        "PLAY MODE sets how a voice reads it. Chromatic plays from Start, loops the window and pitches the source from its root. Wavescan reads one of a scan table's 64 single-cycle frames at a time, with Start choosing the frame and SCAN gliding smoothly between frames or stepping. Slice gives each key from C4 (MIDI 60) up the next slice, and the keys above the last slice start the slices again. Loop Synth repeats the window at the note's frequency, so the window becomes the waveform.",
        "The centre of the page draws the loop seam as a voice plays it: the window's end running into its start, sample by sample, with the crossfade's two signals beside the one you hear. Drag either end to trim it; Zero lock moves both ends to the nearest zero crossings so short loops do not click. Start, Loop Length, Crossfade, Tune, Start Random and Vel → Start sit on the right.",
      ],
      sections: ["Source"],
    },
    {
      title: "Time",
      body: [
        "In Chromatic and Slice modes, Speed and Fit control how fast the head travels. Classic offers three time modes. Varispeed is tape: SPEED plays it faster or slower and the pitch follows, as a turntable does. Stretch keeps the key's pitch at any Speed: grains GRAIN long, each read at the key's pitch, are laid along a time head that moves through the window at Speed, and each is moved by up to 12 ms to where it lines up with the one before, so the joins do not comb. Beats is for drums: at each transient the whole hit plays as it was recorded, and the gap until the next is filled by looping the end of the hit.",
        "SMOOTH sets how the grains join. At 0% Stretch splices short grains with almost no crossfade, the metallic, ringing time-stretch of the 1990s samplers; at 100% they overlap by half and line up over the widest search. In Beats it sets the tail: none at 0% (gated chops), faded between, held to the next hit at 100%. FIT TO THE TEMPO sets Speed so that the whole source lasts from 1 beat to 16 bars at the host's tempo, and Speed then scales that (200% plays it in half the beats).",
        "Speed is smoothed, so it can be automated, ridden from a macro or modulated per voice without clicks; at 0% the head stops and Beats uses Stretch grains so you can scrub through a hit with Start. Freeze under Stretch or Beats holds the grains where the window starts. END FADE is how long a sound played once (the One Shot direction, or a One Shot slice) fades into its end, so it never stops mid-wave. SLICE KEYS plays a slice while its key is held (Gate) or whole (One Shot), and Choke cuts the slice before when the next one starts.",
        "The picture is a time map: time out across, to four times the window's length, and the window up. Varispeed is the time head alone; Stretch draws its grains along the head, each reading at the key's pitch; Beats draws each hit from its transient, marked in amber on the left, and its tail looping the end of the hit. While a note sounds, the white line is where its head reads and the dots on the right are its grains. Drag the handle to tilt the head, which sets Speed.",
      ],
      sections: ["Time"],
    },
    {
      title: "Engine",
      body: [
        "In Chromatic or Slice, pick an engine and play a new note. Held notes keep the engine they started with. Classic plays the mono mix with the Time page’s mode, seam crossfade and converter interpolation. Wavescan and Loop Synth always use Classic. The other engines read stereo, keep pitch independent of Speed and let you scrub a frozen head with Start.",
        "To scan the sample once a bar, choose Scrub on Engine and pick 1 bar. Hold a new note. Scrub takes a free LFO, syncs Ramp Up to the song and routes it to Start at +50% with Start centred. It turns Fit off, sets Speed to zero and switches Classic Varispeed to Stretch if Classic is selected. Other routes to Start still add to the sweep.",
        "Keep holding the key and change Scrub from 1 bar to 2 bars to halve the sweep speed. Click Ramp ↑ to sweep backwards and Ramp ↓ to go forwards again. In Granular you can adjust Size alongside both. These edits keep the same route and depth. Scrub shows the cycle length after LFO Speed and Feel. Picking a different length sets the LFO to ×1 and Straight. Choose Edit LFO in Scrub for more control. If the LFO is shared or no longer a synced ramp, edit it in Motion.",
        "Start, Speed and Fit stay in place as you switch engines. At zero Speed, drag Start or modulate it to scrub in either direction in Granular, Additive, Spectral, Classic Stretch and Beats. In Slice the sweep covers the slice you play. A reversed One Shot slice reads from the far edge of its window, so shorten Loop Length to move that edge with Start. In Wavescan, Start picks a frame. Wavescan and Loop Synth follow the key, so Speed and Fit dim.",
        "Granular scatters small pieces of the sound around the head. Drag Size to change their length. Choose two or more Taps and drag Spacing to hear several moments at once. Increase Jitter for less regular starts and Spread for a wider image. The moving marks show the grains that actually play.",
        "Additive rebuilds the pitched part of the sound from tracked tones. Drag Partials down to keep fewer of them, then move Shift to offset their frequencies together in Hz. Turn Noise down to uncover the tones, or raise it to bring back breath and attacks.",
        "Spectral draws the recording and the levels coming out of the engine. Drag Low and High to isolate a band. Raise Sift to leave the strongest peaks, then turn Blur up to let them linger. Comb follows the pitch of the note. Spectral and Additive share Formant.",
        "Every engine control, including Taps and Taper, is a matrix destination. Automate the control directly or assign several to a macro and automate it. The engine choice is saved with the sound.",
      ],
      sections: ["Engine"],
    },
    {
      title: "Converter",
      body: [
        "The converter samples and holds each voice at CLOCK, from 4 kHz to 48 kHz, rounds it to BITS (6 to 24, or on a µ-law companding curve), reads between samples with Hold, Linear, Cubic or Sinc interpolation and smooths it with the OUTPUT FILTER: a steep Butterworth, a gentle Warm 12 dB slope or Raw, with no filter at all. PREAMP then drives it into a soft, slightly uneven clip.",
        "The page's picture is the output filter's response from 20 Hz to 24 kHz, with the band above half the clock shaded where the converter's images begin and a line at the quantiser's smallest step; its caption reads the filter's −3 dB point and the step in dB. Drag the handle across for Clock and up and down for Bits. The preamp's transfer curve sits beside it, its handle setting Preamp.",
        "SUB adds a clean sine under each voice, locked to its note, at the note's octave or one octave below (SUB OCTAVE). FINE detunes the source in cents.",
      ],
      sections: ["Converter"],
    },
    {
      title: "Z-plane filter",
      body: [
        "Each voice runs through a z-plane filter that morphs between two pole-zero shapes. MODEL picks one of sixteen: Peak Morph, Vocal Ah-Ee, Phase Shift, Wing Phaser, Swept Formant, Acid 24-Notch, Sub Scoop, Dual Resonator, Flange Comb, Liquid LP-HP, Metal Cavity, Hollow Tube, Talkbox, Neuro Snarl, Warm Tape LP and Allpass Warp. POLES runs three of its sections (6-Pole) or all six (12-Pole).",
        "The page draws the filter's response over the spectrum of what plays. Drag its handle across for Frequency and up and down for Morph; Transform, Drive, Key Track and Env → Freq sit on the right, with Vel → Freq on the left.",
      ],
      sections: ["Z-Plane Filter"],
    },
    {
      title: "Envelopes",
      body: [
        "The amp envelope and the filter envelope sit side by side, each a graph whose points you drag, with Attack, Decay, Sustain and Release for both on the right. On the left, Vel → Level sets how much velocity sets each voice's level and Env → Freq how far the filter envelope moves the filter, up or down, in octaves.",
      ],
      sections: ["Envelopes"],
    },
    {
      title: "Space and output",
      body: [
        "After the voices are summed, BUS DRIVE saturates them on a warm, uneven curve, then the stereo ENSEMBLE (with its depth and rate), the DUB DELAY and the shimmer ROOM follow. The page draws the delay's repeats at their times in beats, each as loud as Feedback leaves it; drag its handle across for Delay Time (1/16 to 1/1, with triplets and dotted values) and up for Feedback. Each repeat is filtered by Delay Tone and gently saturated, and Ping-pong bounces them between left and right.",
        "Beside it the room's tail falls 60 dB over the decay Size sets; drag its handle across for Size and up for Room. Shimmer feeds an octave-up copy back into the room, and Damp darkens its tail. Spread places the voices across the stereo field, Output sets the level after the effects, and the Limiter holds the output under its Ceiling.",
      ],
      sections: ["Space"],
    },
    {
      title: "Voicing",
      body: [
        `The left column holds the studio's voicing: VOICE (Poly, Mono or Legato), PORTAMENTO (Always or Legato), GLIDE, BEND up to ±48 semitones, MPE, OCTAVE and QUALITY, which runs the voices and filters at 1×, 2× or 4× the host rate. ${ON_RENDER} ${MICROTUNING}`,
        MPE_PLAY,
        "The centre draws the keyboard from C2 to C7 as it plays the source, lighting the keys that sound: in Slice mode the slices' keys are marked from C4 up, and in Chromatic mode the caption names the source's root. The glide curve sits below it, with Drift and Motion on the right.",
      ],
      sections: ["Voicing"],
    },
    {
      title: "Motion and the matrix",
      body: [
        "Six modulators run beside the voices: four LFOs (L1 to L4), one for the whole instrument, and two function generators (F1 and F2), one per voice and restarted by its note. Each plays Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, a Custom curve you draw, Drift or an ADSR, in Sync, Retrig, Envelope, Free or Free R mode, and can follow another modulator's clock at a ratio. F1 starts as a drawn strike that loops while the note is held, F2 as four held steps.",
        "The 32-slot matrix routes L1 to L4, F1, F2, the amp and filter envelopes, Key, Velocity, Bend, Wheel, Slide, Pressure, Voice Rnd and the eight macros to any continuous control, each route with its own response curve and an optional via source that scales it. Motion scales everything the LFOs and function generators send at once, and you can automate all six lanes independently.",
      ],
      sections: [
        "Motion",
        "Mod 1",
        "Mod 2",
        "Mod 3",
        "Mod 4",
        "Mod 5",
        "Mod 6",
      ],
    },
  ],
  parameters: {
    "macro{n}":
      "The first eight host parameters, so a controller's first bank reaches all eight macros.",
    source:
      "User Sample is silent until you load a file; the caliper asks for one.",
    playMode:
      "With a sample rather than a scan table, Wavescan plays as Loop Synth.",
    start: "Drag across the caliper's waveform, or its left jaw, to move it.",
    loopLength:
      "Drag the caliper's right jaw, or turn the mouse wheel over it.",
    freeze:
      "In Granular, Additive and Spectral, move Start to scrub the frozen sound. Under Classic Varispeed the held window is 40 ms long, or shorter when Loop Length is shorter; under Stretch and Beats the window stays and the grains hold where it starts.",
    timeSpeed:
      "Drag the time map’s handle, or use Speed beside Start on Engine. For a synced sweep choose Scrub on Engine.",
    timeMode:
      "Sets Classic playback in Chromatic and Slice modes. Wavescan and Loop Synth play at the key’s pitch.",
    zeroLock: "On by default.",
    dacClock:
      "Drag up and down on the caliper, or across the Converter card and page, to sweep it.",
    bits: "Drag up and down on the Converter card or page to set it.",
    zFreq:
      "Drag across the filter's response, on the Z-Plane card or the Filter page.",
    zMorph:
      "Drag up and down on the filter's response, on the Z-Plane card or the Filter page.",
    quality: "Presets leave it as it is.",
    touchPlay: "Presets leave it as it is.",
    "mod{n}Speed":
      "Automate Speed independently on all four LFOs and both function generators.",
  },
};

export default manual;
