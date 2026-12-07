// Conduit's manual: its pages and every parameter, as products/conduit's code makes them
// (core/include/cd, engine/src/engine.cpp, engine/include/cd/field_bus.h, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Conduit is a mixing effect that lets two sounds share the same space without ducking one under the other. It goes on the track that should make room, and listens to a second sound, the Key: from its sidechain, from another Conduit over the Peer bus, or from the track itself. Where the Key is loud, band by band, Conduit carves the track down, turns the clashing middle out to the sides, or lifts the track in sympathy. Bands where the Key is quiet pass through unchanged.",
    "Below a crossover it does one more thing: it measures how far the track’s sub is out of phase with the Key’s low end, a kick say, and turns the sub into line, so the two add up instead of cancelling. Transient punch, glue, drive, a filter, tilt EQ, width and a true-peak limiter finish the sound.",
  ],
  quickStart: [
    "Insert Conduit on the track that should make room, a pad or bass say. No second sound to hand? Pick a scene from DEMO on the stage’s top strip (Kick + Sub, Vocal + Pad, Snare + Synth or Break + Reese): it plays both the track and the Key at the host’s tempo, and Hear adds the Key to the output.",
    "Give it a Key. With KEY on Sidechain, turn on Conduit’s sidechain input in your host (it is off by default) and send the vocal, snare or kick to it. Or put Conduit on that track too, click SEND on P1 in the stage’s Peer Field Bus panel and THRU so it passes the track through untouched, then click KEY on P1 in the first Conduit.",
    "Watch the stage: the track (Main), the Key and the Field, what Conduit is doing to each band. Drag on it to move Field X and Y: sideways pushes Force toward carving (left) or lifting (right), and up adds Parting. Double-click to centre it.",
    "Open the Field page from its station, and set Focus Low and Focus High around the band where the two clash. Toggle Delta to hear only what Conduit changes.",
    "On a kick and bass, open Sub Phase and raise Sub Lock: the phase radar turns toward 0° as the sub falls into line with the kick.",
    "Click DRAG WAV to render two bars of the demo scene through your settings; when it reads Drag WAV · 2 bars, drag it onto a track.",
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. The stage’s top strip holds KEY (the Trigger source), DEMO (the audition scene), Hear (Monitor Key), Delta and the source strip: Mod 1 to 6, Key Env, Collision, Phase Err, Centroid, Flux and the matrix. The large field display draws, across the spectrum, the track, the Key and the Field, with the focus band and the Sub Split and Part Floor marked; drag on it for Field X and Y, and DRAG WAV sits at its top right. On its right are the 0° sub phase radar, which opens the Sub Phase page, and the Peer Field Bus panel. Along the bottom are the stations, Field, Parting, Sub Phase, STN & Glue, Peer Bus, Master and Motion.",
    "While the track plays and no Key is coming in, the field display offers quick fixes: Use This Track (Self); Link P1 to P4, naming a Conduit already sending; or Send Key → P1, which makes this track a sender; and Play 2-Track Demo. On a sender with its Mix at 0%, Resume FX puts the Mix back to 100%.",
    "Conduit opens at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size. Its latency is the same whatever it is doing, and the dry sound is delayed and filtered to match, so a part-way Mix doesn’t comb-filter.",
  ],
  pages: [
    {
      title: "Field",
      body: [
        "Conduit splits both the track and the Key into 24 bands, each about as wide as the ear hears one pitch region. In each band the Key’s level, raised or lowered by Sensitivity and tilted by Key Tilt, then smoothed by Attack and Release, becomes a pressure from 0 to 1, half at about −30 dBFS. Outside Focus Low to Focus High the pressure fades away at 12 dB per octave. Spread shares each band’s pressure with its neighbours, and Stereo Link (on the Parting page) decides whether left and right are judged together or apart.",
        "Force acts where there is pressure. Negative Force (Repel) cuts the track, by up to Carve Floor at −100% and full pressure. Positive Force (Attract) lifts it, by up to Magnet Ceil. TRIGGER SOURCE picks the Key: Sidechain, Self (the track’s own input, for a single track) or Peer 1 to 4. The picture draws the focus band and Key Tilt faint, and the gain Conduit is putting on each band lit, with handles for Focus Low and Focus High. Delta Listen plays only the difference Conduit makes.",
      ],
      sections: ["Field"],
    },
    {
      title: "Parting",
      body: [
        "Parting moves the track out of the Key’s way in the stereo field instead of, or as well as, cutting it. Like Force it acts only where the Key presses, and only above Part Floor. PARTING MODE: Center Out turns the clashing middle of the track out to the sides, so it is heard wide; what leaves the middle also leaves the mono sum, so played in mono the parted bands drop, by about 20 dB at full parting; Key Pan does that when the Key is central and pushes the track away from the Key’s side when the Key is panned; Mid Only cuts the clashing middle by up to 80%; Side Only lifts the sides. In Mid Only and Side Only, Force works on the middle or the sides alone.",
        "Part Width sets how far out the parted sound goes. Part Slope tilts the parting toward the low bands (below 50%) or the high ones (above). The picture draws the parting set across the spectrum, and the parting applied right now, with a handle for Part Floor sideways and Parting up and down. With Force above 0, Magnet Harm lifts the track’s own partials where the Key’s are strong, and Magnet Glue narrows the track toward the centre there.",
      ],
      sections: ["Parting"],
    },
    {
      title: "Sub Phase",
      body: [
        "Below Sub Split, a Linkwitz–Riley crossover takes the track’s sub apart from the rest. With Mono Sub Shield on, the sub is mono. Conduit compares the sub’s phase with the Key’s and turns the sub by that much times Sub Lock: at 100% it lands at 0°, in phase with the Key, so a kick and a bass add up. Phase Trim adds a turn of your own, and Sub Polarity flips it. Turning the phase changes no frequency’s level.",
        "Servo Speed is how long the measurement takes to settle. Coherence is how alike the two must be before Conduit updates its reading; between kick hits it holds the last one, so the sub doesn’t drift. Sub Duck turns the sub down, by up to 24 dB, while the Key’s low end plays, recovering over Sub Release; Sub Gain sets its level. The phase radar on the stage shows the phase before and after, and the coherence.",
      ],
      sections: ["Sub Phase"],
    },
    {
      title: "STN & Glue",
      body: [
        "STN splits the track, frequency by frequency, into Sines (steady tones), Transients and Noise, which always add up to the whole. The weights decide how much of each the field may touch: at the defaults it works on the tonal body and the noise and leaves most of the drum hits alone. The trims change each part’s level by up to ±12 dB, whether the field is working or not. STN Focus sets how clearly tonal or sudden a sound must be to count as a sine or a transient; higher is stricter.",
        "After the field, Trans Punch raises or lowers the attacks by up to 9 dB, Body Glue compresses what is left gently, and Drive saturates the whole, oversampled at Quality, with Drive Tone tilting what goes in brighter or darker.",
      ],
      sections: ["STN & Glue"],
    },
    {
      title: "Peer Bus",
      body: [
        "The Peer bus lets Conduits on different tracks hear each other without sidechain routing. There are four buses, Peer 1 to 4, shared by every Conduit running in the same host process. A Conduit whose Send Bus is a peer puts its input on that bus, before it changes anything, labelled with its Track Role. Any other Conduit whose Trigger is that peer then uses it as its Key, and several can follow one bus. A sender that stops sending goes idle after half a second. Hosts that run each plug-in in a separate process can’t share the bus; use the sidechain there.",
        "On the stage’s Peer Field Bus panel, each row is a bus, with its sender’s role and level, or Idle. KEY makes this Conduit follow that bus, and SEND makes it send there (click again to stop). THRU sets this Conduit’s Mix to 0%, so a sender passes its own track through untouched, and back to 100%. The page draws the track, the Key and their collision in each of the 24 bands. While an audition scene plays, Conduit neither sends nor reads the bus.",
      ],
      sections: ["Peer Bus"],
    },
    {
      title: "Master",
      body: [
        "Auto Makeup matches the processed sound’s level to the dry sound’s, smoothly, by up to about 6 dB either way. Mix then blends it with the dry sound. The post chain follows: POST FILTER (Lowpass, Bandpass, Highpass or Notch), the Tilt EQ pivoting at 1 kHz, Width and Output.",
        "Monitor Key adds the Key to the output, after Output. Then the 4× True-Peak Limiter holds the peaks, between samples too, at Ceiling; the latency is the same with it on or off. QUALITY oversamples the drive 1×, 2× or 4×; at 1× Fast the spectral analysis is also shorter, which lowers the latency. ON RENDER sets the step a bounce or export plays at when your host renders offline: As live, or a step above the one you play at. Your session keeps it, presets and A/B leave it as it is, and a host that renders in real time plays the live step. Drag WAV renders at it too.",
      ],
      sections: ["Master"],
    },
    {
      title: "Motion",
      body: [
        "Six modulators, Mod 1 to Mod 6, each with its own page. Each has a shape (Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift or ADSR), a mode (Sync, Retrig, 1-Shot, Free or Free R), a length or rate, Feel, Speed, Phase, Swing and Depth. Retrig, 1-Shot and Free R restart on a MIDI note sent to Conduit. Follow makes a modulator play another’s shape at a ratio. Mod 1 and Mod 2 are on in a new instance; the rest are off. Motion scales what every modulator sends.",
        "The matrix holds thirty-two routes. Its sources are the six modulators; Key Env, the Key’s level; Collision, the strongest pressure in any band; Phase Err, the sub’s phase against the Key before it is turned (±1 at ±180°); Centroid, the track’s brightness; Flux, how fast its spectrum changes; Wheel (CC1), Pressure and Note (0 at C3, ±1 three octaves away); and the eight macros. Its destinations are Conduit’s continuous values. In a new instance the macros are Force, Part, SubLock, Focus, Punch, Glue, Filter and Space.",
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
    force:
      "Where the Key presses: negative carves the track down (Repel), positive lifts it (Attract). Field X adds to it.",
    parting:
      "How much of the clashing sound goes out of the Key’s way in the stereo field, in the way Part Mode sets. Field Y adds to it.",
    partWidth: "How far out to the sides the parted sound goes.",
    sensitivity:
      "Raises or lowers the Key’s level before Conduit judges it: raise it for a quiet Key.",
    attackMs: "How fast the pressure rises when the Key gets louder.",
    releaseMs: "How fast the pressure falls when the Key gets quieter.",
    spread:
      "Shares each band’s pressure with its neighbours, for a smoother, broader response.",
    mix: "The blend of the dry sound and Conduit’s, after Auto Makeup. THRU on the Peer panel sets it to 0% or 100%.",
    focusLowHz:
      "Below this the Key’s pressure fades away (12 dB per octave), so the field leaves the low end alone.",
    focusHighHz:
      "Above this the Key’s pressure fades away (12 dB per octave). It stays at least half an octave above Focus Low.",
    keyTilt:
      "Tilts how the Key is heard around 1 kHz: positive makes its highs count for more, negative its lows.",
    triggerSource:
      "The Key: the sidechain input, the track itself (Self) or one of the four Peer buses.",
    partMode:
      "Center Out turns the clashing middle out to the sides; Key Pan pushes away from a panned Key; Mid Only cuts the middle; Side Only lifts the sides.",
    magnetHarm:
      "With Force above 0, lifts the track’s own partials where the Key’s are strong.",
    magnetGlue:
      "With Force above 0, narrows the track toward the centre where it meets the Key.",
    deltaListen:
      "Plays only what Conduit changes: the processed sound minus the dry, scaled by Mix.",
    subLock:
      "How much of the measured phase difference between the sub and the Key the servo turns away. 100% lands at 0°.",
    subFreq:
      "The crossover below which the sub is locked, made mono and ducked.",
    subPhaseDeg: "A turn of the sub’s phase of your own, added to the servo’s.",
    subPolarity: "Flips the sub’s polarity.",
    subDuck:
      "Turns the sub down while the Key’s low end plays, by up to 24 dB.",
    subDuckRelMs: "How fast the sub comes back up after Sub Duck.",
    subShield: "Makes the sub, below Sub Split, mono.",
    subGain: "The sub’s level.",
    stnFocus:
      "How clearly tonal or sudden a sound must be to count as a sine or a transient; higher is stricter, and more counts as noise.",
    sineWeight: "How much the field may change the track’s steady tones.",
    transWeight: "How much the field may change the track’s transients.",
    noiseWeight: "How much the field may change the track’s noise.",
    transPunch:
      "Raises (positive) or softens (negative) the attacks, by up to 9 dB.",
    bodyGlue:
      "Gently compresses the sound under the attacks, restoring about half of what it takes.",
    drive: "Saturates the processed sound, oversampled at Quality.",
    driveTone:
      "Tilts what goes into the drive brighter (above 50%) or darker, and back the other way after it.",
    perfX: "The field display’s sideways position: adds up to ±45% to Force.",
    perfY: "The field display’s height: adds up to ±45% to Parting.",
    peerRole:
      "The label this Conduit shows on the Peer bus when it sends: Bass, Pad, Synth, Lead, Vocal, Drums, Kick or Bus.",
    peerSendBus:
      "Puts this track’s input on one of the four Peer buses, for other Conduits to use as their Key.",
    duckFloorDb:
      "The deepest cut Repel makes, at −100% Force and full pressure.",
    attractCeilDb: "The most Attract lifts, at +100% Force and full pressure.",
    stereoLink:
      "At 100% the Key’s left and right are judged together; at 0% each side of the track answers its own side of the Key.",
    motion: "Scales what all six modulators send.",
    filterMode:
      "The post filter’s type: low-pass, band-pass, high-pass or notch.",
    filterHz: "The post filter’s frequency.",
    filterRes: "The post filter’s resonance.",
    toneTilt:
      "Tilts the output around 1 kHz: positive is brighter, negative darker.",
    width:
      "The output’s stereo width: 0% is mono, 100% as it is, 200% twice the side.",
    limit:
      "A 4× oversampled true-peak limiter with look-ahead, holding the output at Ceiling.",
    ceiling: "The highest true peak the limiter lets out.",
    outputGain:
      "The level after the post chain, before Monitor Key and the limiter.",
    partFreqHz: "Parting works only above this, so the low end stays centred.",
    partSlope:
      "Tilts the parting toward the low bands (below 50%) or the high ones (above).",
    phaseSpeed: "How long the phase measurement takes to settle.",
    phaseConf:
      "How alike the sub and the Key must be before the servo updates its reading; between hits it holds the last one.",
    sineGain: "The level of the track’s steady tones, by up to ±12 dB.",
    transGain: "The level of the track’s transients, by up to ±12 dB.",
    noiseGain: "The level of the track’s noise, by up to ±12 dB.",
    autoGain:
      "How far Conduit brings the processed sound back to the dry sound’s level, by up to about 6 dB either way.",
    quality:
      "Oversamples the drive 1×, 2× or 4×. 1x Fast also shortens the spectral analysis, so it has the lowest latency.",
    auditionScene:
      "A built-in pair played as the track and the Key at the host’s tempo; the host’s input is added to the track. Drag WAV renders it; with Off, it renders Kick + Sub.",
    monitorTrigger:
      "Adds the Key to the output, after Output and before the limiter, so you can hear the two together.",
    "mod{n}On": "Turns the modulator on. Off, it sends nothing.",
    "mod{n}Mode":
      "Sync follows the host’s position; Retrig restarts on each MIDI note; 1-Shot plays once from the note; Free and Free R run in Hz, Free R restarting on each note.",
    "mod{n}Rate":
      "The modulator’s length, from 32 bars to 1/32, in every mode but Free and Free R.",
    "mod{n}Feel":
      "Plays the length straight, dotted (×1.5) or as a triplet (×2/3).",
    "mod{n}Speed":
      "Reads the cycle faster or slower, in musical steps from ÷4 to ×4.",
    "mod{n}Swing":
      "Delays every second sixteenth, in Sync and Retrig: 50% is straight, 75% the most.",
    "mod{n}Phase": "Where the modulator’s cycle starts.",
    "mod{n}Depth":
      "How far the modulator moves what it is routed to; negative turns it upside down.",
    "mod{n}Shape":
      "The modulator’s wave. Custom plays the drawn curve, Drift is a smooth random walk, and ADSR a rise, fall, plateau and release.",
    "mod{n}Hz": "The modulator’s rate in the Free modes.",
    "mod{n}Sustain":
      "In 1-Shot mode, where the shape holds while the note is held.",
    "mod{n}Loop":
      "In 1-Shot mode, repeats the shape up to the sustain point while the note is held.",
    "mod{n}Follow":
      "Own, or another modulator whose shape this one plays at Ratio.",
    "mod{n}Ratio": "How fast a follower runs against its leader.",
  },
};

export default manual;
