// Continuum's manual: its pages and every parameter, as products/continuum's code makes them
// (core/include/cn, engine/src/engine.cpp and sculpt.cpp, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Continuum is a sound-design effect with three engines for turning one sound into another. Transport moves the partials of what comes in towards a target’s, so they glide in pitch to where the target’s are: one of ten built-in sounds you can play from MIDI, the sidechain, a spectrum you captured, or Continuum’s own sculpture. Corpus rings the input through short impulses picked from a grid of textures, built-in or cut from your own audio file. Sculpt records the last few bars and reshapes the whole phrase at once, moving its parts in time, mirroring it, echoing it or scattering its phases, and plays it back locked to the bar.",
    "Cascade runs Transport into Corpus. Whatever the engine, the low end can stay mono and out of the effect, the transients can pass around it, and the result finishes through a filter, a tilt EQ, width and a true-peak limiter. Every engine has the same latency, so switching between them doesn’t shift the sound in time.",
  ],
  quickStart: [
    "Insert Continuum on an audio track or bus and play audio through it. No audio to hand? Pick a loop from AUD on the stage’s top strip (Neuro Bass, Drum Break, Choir Pad or Pluck Arp): it plays through Continuum at the host’s tempo, added to any input.",
    "Choose an engine on the top strip: Transport, Corpus, Sculpt or Cascade. A dot on the stations along the bottom marks what is at work.",
    "In Transport, click the Transport station, pick a TARGET BANK, and drag the large picture: sideways sets Morph, how far the sound moves towards the target, and up and down Pitch Shift. Play a MIDI note into Continuum to set the target’s pitch.",
    "In Corpus, drag the picture to move through the grid of textures: sideways is Brightness, up and down Roughness. Raise Kernel Len for longer rings.",
    "In Sculpt, play a few bars and click Capture. Once the sculpture is rendered it plays in time with the host; drag the picture sideways for Time Warp and up and down for Dispersion, and try each SCULPT MODE.",
    "Open the library from the preset name and move the eight macros along the bottom to hear each preset’s main moves.",
    "Click DRAG WAV at the picture’s top right to render the audition loop through your settings. When it is ready, drag it onto a track.",
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. The stage’s top strip holds the engine (Transport, Corpus, Sculpt, Cascade), Capture, Load WAV, Freeze, AUD (the audition loop) and the source strip: Mod 1 to 6, Env, Centroid, Flux and the matrix. Below it the large picture draws the engine at work: in Transport and Cascade, partials gliding from the input to the target, with the mono sub marked; in Corpus, the grid of textures with the input’s tracked position, the current impulse and its response; in Sculpt, the phrase as a heat map with the shifted peaks and the playhead. The picture is also a control: drag it to move its two main values. It shows the Corpus or Sculpt picture while that page is open, otherwise the engine’s.",
    "Along the bottom are the stations, Transport, Corpus, Sculpt, Guard, Filter and Motion, each with a summary of its settings; click one to open its page in the deck. Continuum opens at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size. The macro bar’s right end reads the FFT size, the latency and the mono sub’s frequency.",
    "Continuum takes MIDI and a stereo sidechain as well as audio. A held note sets the pitch of the built-in targets, restarts the Retrig and Envelope modulators, and feeds the Note source; the mod wheel and aftertouch feed Wheel and Pressure. The sidechain is a Transport target. Drop a WAV, AIFF or FLAC file anywhere on the editor, or use Load WAV, to bring your own audio in.",
  ],
  pages: [
    {
      title: "Top Strip",
      body: [
        "The engine tokens choose what Continuum does: Transport, Corpus, Sculpt, or Cascade (Transport into Corpus). A change crossfades from the dry sound over 6 ms, and every engine has the same latency, one and a half times the FFT size plus the limiter’s look-ahead. Freeze holds the input’s spectrum still, so Transport and Cascade keep morphing the last moment you played; it has no effect in Corpus or Sculpt. AUD plays a built-in loop into Continuum at the host’s tempo, added to the input.",
        "Capture records. On the Sculpt page, in the Sculpt engine, or with the Transport target set to Sculpt, it takes the last Capture Len of what came in and renders a sculpture from it; if what it takes is silent, it uses the audition loop instead, or Drum Break when that is Off. Otherwise it takes the input’s spectrum at that moment as the Capture B target. Load WAV opens a WAV, AIFF or FLAC file (or drop one on the editor): it becomes the corpus, cut into a grid of its own in place of the world until you click Use Built-in on the Corpus page; its average spectrum becomes the Capture B target, in place of one you capture; and it is sculpted. Use Built-in lets go of both. The session remembers the file and the capture.",
        "DRAG WAV, at the picture’s top right, renders Capture Len of the audition loop (Neuro Bass when it is Off) through your settings and your sculpture, and writes it to Music/Human Being Audio/Continuum/Exports in your home folder. It shows the phrase’s length in seconds; once the render is ready, dragging it drops the file onto a track.",
      ],
      sections: ["Top Strip"],
    },
    {
      title: "Transport",
      body: [
        "Each frame, Transport takes the input’s spectrum and the target’s and moves the energy of one onto the other along the shortest path in pitch, so the input’s partials glide up or down to where the target’s are rather than fading between two sounds. Morph is how far along that path the sound is: at 0%, with Pitch Shift, Bloom, Freeze and Decorrelate off, the input passes through untouched. TARGET SOURCE picks what it moves towards: Internal, one of ten built-in sounds chosen in TARGET BANK; Sidechain, the live stereo sidechain; Capture B, a spectrum held still; or Sculpt, Continuum’s own sculpture as it plays.",
        "The built-in targets sit on A2 (110 Hz) until a MIDI note sets their root, and pitch bend moves them. Glass Choir is a sung minor-ninth chord; Bowed Brass a brass harmonic series; Metal Gong the clustered modes of a bronze plate; Vocal Formant a vowel drifting from Ah through Oh to Ee; Neuro Growl biting formant ridges; Crystal Bell high chimes; Foley Wood hollow marimba-like modes; Tape Swarm a detuned fifth and octave; Harmonic Organ drawbar partials; and Sub Resonator a fifth and octave that pull the highs into the bass.",
        "The picture draws the path from the input to the target at the current Morph, with a handle for Morph sideways and Pitch Shift up and down. Beside it are Coherence, Focus, Amp Lock, Formant, Bloom and Cascade. Bloom feeds the result back into the input’s spectrum, so the sound keeps ringing after the input stops; in Transport and Cascade, with Bloom above 0%, Continuum tells the host its tail never ends.",
      ],
      sections: ["Transport"],
    },
    {
      title: "Corpus",
      body: [
        "Corpus plays the input through a short impulse, like a convolution reverb whose room is a texture. Each CORPUS WORLD (Metals, Woods, Vocals, Glass, Foley, Springs, Caverns or Grains) is a grid of six by six impulses sorted by brightness and roughness, and Corpus blends the four nearest the current position. Brightness and Roughness set that position; Auto-Track pulls it towards the input’s own brightness and noisiness, so a sound picks the impulses that resemble it. In the Corpus engine, Morph blends the dry sound with the convolved one.",
        "Kernel Len sets how long each impulse rings, and Damping makes its high end die away sooner, more so in its tail. At 1024 pt the longest impulse is half as long as at 2048 pt. A file you load is cut into a grid of its own; Use Built-in goes back to the world. The picture draws the grid with the manual and tracked positions, the impulse playing and its frequency response, with a handle for Kernel Len and Damping. Cascade and Decorrelate sit here too, with Mix.",
      ],
      sections: ["Corpus"],
    },
    {
      title: "Sculpt",
      body: [
        "Continuum always keeps the last few seconds of its input. Capture takes the last 1, 2 or 4 bars at the host’s tempo (CAPTURE LEN), up to about 11 seconds at 48 kHz, and a background thread takes one huge FFT of the whole phrase and reshapes it in four ways (SCULPT MODE). Group Delay moves each part of the phrase earlier or later, by pitch and by how loud a peak it is. Palindrome, with Time Warp above zero, folds the phrase into a sound that swells to its middle and dies away the same, and below zero plays it backwards. Spectral Echo adds echoes before and after every sound at the phrase’s length divided by Echo Div. Phase Cloud keeps the phrase’s spectrum but scatters its timing into a smooth, endless wash.",
        "Time Warp, Echo Div, Dispersion and Peak Bias shape the sculpture; moving one renders it again in the background and crossfades to the new one in 40 ms. Because a render takes a moment, only the macros reach them from the matrix, not the modulators. With Bar-locked playback on (Bar Sync), the sculpture loops in time with the host’s bar; off, it loops on its own. Scrub moves where in the loop it plays. In the Sculpt engine, Morph blends the dry sound with the sculpture. The picture draws the phrase as a heat map with the moved peaks and the playhead, with a handle for Time Warp and Dispersion.",
      ],
      sections: ["Sculpt"],
    },
    {
      title: "Guard",
      body: [
        "Guard keeps the parts of a sound that shouldn’t be smeared. With LR4 Mono Sub Shield on, a crossover at Mono Below sends the sub around every engine in mono and adds it back, so the low end stays solid and centred; the dry sound is split the same way, so a part-way Mix doesn’t thin it. Trans Bypass sends the input’s transients around the engine too, and Trans Sens decides how sharp a hit must be to count. The picture draws the crossover with a handle for Mono Below, and the sub’s stereo correlation.",
        "FFT RESOLUTION sets the size of Transport’s frames and Corpus’s blocks: 2048 pt resolves pitch more finely, 1024 pt about halves the latency. The True-Peak Safety Limiter holds the output, between samples too, at Ceiling, with look-ahead; it runs even when off, so the latency doesn’t change. Width, Output, Mix and Motion sit beside it.",
      ],
      sections: ["Guard"],
    },
    {
      title: "Filter",
      body: [
        "FILTER TOPOLOGY picks a low-pass, band-pass, high-pass or notch state-variable filter for the effected sound above the sub, set by Filter and Resonance. Tilt then tilts it around 1 kHz, and Width widens or narrows it; neither touches the mono sub or the bypassed transients. The picture draws the filter and tilt together, with a handle for Filter and Resonance. Decorrelate, Bloom, Mix and Output sit beside it.",
      ],
      sections: ["Filter"],
    },
    {
      title: "Motion",
      body: [
        "Six modulators, Mod 1 to Mod 6, each with its own page. Each has a shape (Sine, Triangle, Ramp Up, Ramp Down, Square, S&H, Custom, Drift or ADSR), a mode (Sync, Retrig, Envelope, Free or Free R), a length or rate, Feel, Speed, Phase, Swing and Depth. Retrig, Envelope and Free R restart on a MIDI note sent to Continuum. Follow makes a modulator play another’s shape at a ratio. Mod 1 and Mod 2 are on in a new instance; the rest are off. Motion, on the matrix page, scales what every modulator sends.",
        "The matrix holds thirty-two routes. Its sources are the six modulators; Env, the input’s level; Centroid, its brightness; Flux, how fast its spectrum changes, high on onsets; Wheel (CC1), Pressure (channel or poly aftertouch) and Note (0 at C3, ±1 three octaves away); and the eight macros. Its destinations are Continuum’s continuous values. In a new instance the macros are Morph, Glide, Corpus, Cloud, Filter, Formant, Tilt and Space; Mod 1 moves Morph, Mod 2 Brightness, Centroid the filter and Flux Decorrelate.",
      ],
      sections: [
        "Matrix",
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
      "A macro: moves whatever the matrix routes it to. The first eight host parameters, so a controller’s first bank holds them.",
    engineMode:
      "What Continuum does: Transport (morph towards a target), Corpus (convolve through a grid of textures), Sculpt (reshape a captured phrase) or Cascade (Transport into Corpus).",
    freeze:
      "Holds the input’s spectrum still, so Transport and Cascade keep morphing the last moment played; there, its tail never ends while it is on.",
    auditionLoop:
      "A built-in loop played into Continuum at the host’s tempo, added to the input. DRAG WAV renders it; with Off, it renders Neuro Bass.",
    targetSource:
      "What Transport moves towards: a built-in sound (Internal), the sidechain, a spectrum held still (Capture B), or the sculpture as it plays (Sculpt).",
    targetBank:
      "The built-in target, on A2 until a MIDI note sets its root: Glass Choir, Bowed Brass, Metal Gong, Vocal Formant, Neuro Growl, Crystal Bell, Foley Wood, Tape Swarm, Harmonic Organ or Sub Resonator.",
    morph:
      "How far the sound moves: in Transport, along the path from the input to the target; in Corpus and Sculpt, from the dry sound to the effect. In Cascade it sets both, shared out by Cascade.",
    transportShift:
      "Shifts the transported partials up or down, by up to two octaves.",
    phaseCoherence:
      "Locks the phases around each peak, so held tones stay clear; lower is more smeared and phasey.",
    otSharpness:
      "How much the transport favours the strongest partials: higher concentrates the movement on the loudest peaks.",
    ampLock:
      "Keeps the level of the input: at 100% the result is as loud as what came in; lower moves it towards the target’s level as Morph rises.",
    otFormant:
      "Keeps the input’s tone colour while its partials move, so a voice keeps its vowel; at 0% the colour moves with them.",
    feedback:
      "In Transport and Cascade, feeds the result back into the input’s spectrum, so it blooms and keeps ringing after the input stops; above 0% the host is told the tail never ends.",
    mix: "The blend of the dry sound and Continuum’s, before Output and the limiter.",
    corpusX:
      "Where in the corpus grid the impulses come from, from dark to bright.",
    corpusY:
      "Where in the corpus grid the impulses come from, from smooth to rough and noisy.",
    corpusFollow:
      "Pulls the grid position towards the input’s own brightness and noisiness; at 100% the input alone chooses.",
    kernelLen:
      "How long each corpus impulse rings. At 1024 pt the longest is about half as long.",
    corpusDamp:
      "Makes the high end of each corpus impulse die away sooner, more so in its tail.",
    cascadeBalance:
      "In Cascade, how much of the transported sound goes on through Corpus: higher is more Corpus and less Transport.",
    stereoDecor:
      "Pulls left and right apart above the mono sub, in Transport’s phases and in Corpus’s impulses.",
    outputGain: "The level after Mix, before the limiter.",
    delayWarp:
      "How strongly the sculpture is reshaped. In Group Delay it moves parts earlier or later, in Palindrome positive folds and negative reverses, and in Spectral Echo and Phase Cloud only its size counts.",
    echoRate:
      "In Spectral Echo, the echoes’ distance as a division of the phrase: 4 puts them a quarter of the phrase away.",
    sculptSpread:
      "Spreads the sculpture: across pitch in Group Delay, and between left and right above 140 Hz in every mode; in Phase Cloud it also roughens the scatter.",
    sculptAmpWeight:
      "In Group Delay, how much a peak’s loudness, rather than its pitch, decides how far it moves; in Spectral Echo, how strong the echoes are.",
    sculptPos: "Where in the loop the sculpture plays from, all the way round.",
    sculptSync:
      "Loops the sculpture in time with the host’s bar; off, it loops on its own clock.",
    motion: "Scales what all six modulators send.",
    subSplit:
      "Where Sub Shield’s crossover sits: everything below it stays mono and skips the engines.",
    transientBypass:
      "How much of the input’s transients pass around the engine untouched.",
    transientSens:
      "How sharp a hit must be to count as a transient; higher catches softer ones.",
    filterHz: "The post filter’s frequency.",
    filterRes: "The post filter’s resonance.",
    toneTilt:
      "Tilts the effected sound around 1 kHz: positive is brighter, negative darker.",
    width:
      "The width of the effected sound above the sub: 0% is mono, 100% as it is, 200% twice the side.",
    ceiling: "The highest true peak the limiter lets out.",
    corpusWorld:
      "The set of textures Corpus draws from: Metals, Woods, Vocals, Glass, Foley, Springs, Caverns or Grains. A file you load takes its place until Use Built-in.",
    sculptMode:
      "How the captured phrase is reshaped: Group Delay, Palindrome, Spectral Echo or Phase Cloud.",
    filterMode:
      "The post filter’s type: low-pass, band-pass, high-pass or notch.",
    subShield:
      "Keeps everything below Mono Below mono and out of the engines; the dry sound is phase-matched to the split, so Mix doesn’t thin the low end.",
    limit:
      "A true-peak limiter with look-ahead, holding the output at Ceiling.",
    captureBars:
      "How much Capture records for Sculpt: 1, 2 or 4 bars at the host’s tempo, and how long DRAG WAV renders.",
    quality:
      "The size of Transport’s frames and Corpus’s blocks: 2048 pt for finer pitch, 1024 pt for about half the latency.",
    "mod{n}On": "Turns the modulator on. Off, it sends nothing.",
    "mod{n}Mode":
      "Sync follows the host’s position; Retrig restarts on each MIDI note; Envelope plays once from the note; Free and Free R run in Hz, Free R restarting on each note.",
    "mod{n}Rate":
      "The modulator’s length, from 32 bars to 1/32, in every mode but Free and Free R.",
    "mod{n}Feel":
      "Plays the length straight, dotted (×1.5) or as a triplet (×2/3).",
    "mod{n}Speed":
      "Reads the cycle faster or slower, in musical steps from ÷4 to ×4.",
    "mod{n}Swing":
      "Delays every second sixteenth, in Sync and Retrig: 50% is straight, 75% the most.",
    "mod{n}Phase": "Where the modulator’s cycle starts.",
    "mod{n}Depth": "How far the modulator moves what it is routed to.",
    "mod{n}Shape":
      "The modulator’s wave. Custom plays the drawn curve, Drift is a smooth random walk, and ADSR a rise, fall, plateau and release.",
    "mod{n}Hz": "The modulator’s rate in the Free modes.",
    "mod{n}Sustain":
      "In Envelope mode, where the shape holds while the note is held.",
    "mod{n}Loop":
      "In Envelope mode, repeats the shape up to the sustain point while the note is held.",
    "mod{n}Follow":
      "Own, or another modulator whose shape this one plays at Ratio.",
    "mod{n}Ratio": "How fast a follower runs against its leader.",
  },
};

export default manual;
