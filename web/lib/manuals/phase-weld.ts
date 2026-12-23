// Phase Weld's manual: its pages and every parameter, as products/phase-weld's code makes them
// (core/include/cd, engine/src/engine.cpp, engine/include/cd/field_bus.h, ui/src, plugin/src).
import type { ProductManual } from "../manuals.ts";
import { ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Phase Weld is a mixing effect that lets two sounds share the same space without ducking one under the other. It goes on the track that should make room, and listens to a second sound, the Key: from its sidechain, from another Phase Weld over the Peer bus, or from the track itself. Where the Key is loud, band by band, Phase Weld carves the track down, turns the clashing middle out to the sides, or lifts the track in sympathy. Bands where the Key is quiet pass through unchanged.",
    "Below a crossover it does one more thing: it measures how far the track’s sub is out of phase with the Key’s low end, a kick say, and turns the sub into line, so the two add up instead of cancelling. Transient punch, glue, drive, a filter, tilt EQ, width and a true-peak limiter finish the sound.",
  ],
  quickStart: [
    "Insert Phase Weld on the track that should make room, a pad or bass say. No second sound to hand? Pick a scene from DEMO on the stage’s top strip (Kick + Sub, Vocal + Pad, Snare + Synth or Break + Reese): it plays both the track and the Key at the host’s tempo, and Hear adds the Key to the output.",
    "Give it a Key. With KEY on Sidechain, turn on Phase Weld’s sidechain input in your host (it is off by default) and send the vocal, snare or kick to it. Or put Phase Weld on that track too, click SEND on P1 in the stage’s Peer Field Bus panel and THRU so it passes the track through untouched, then click KEY on P1 in the first Phase Weld.",
    "Click the preset name to open the 100 factory presets. Try Kick & Bass, Voice & Keys, Snare & Synth or Break & Reese. Each group has 16 presets. Put Phase Weld on the second track and feed the first to its Key. Changing presets keeps that routing.",
    "Try Vacuum Bell on bass. Raise Peal to let the high notes ring out while the kick dips the sub. On a pad, load Midnight Switchboard and turn Dial to hear the filter pulse in eighth notes. The seventh macro sweeps the filter and the eighth changes the stereo field.",
    "Watch the stage: the track (Main), the Key and the Field, what Phase Weld is doing to each band. Drag on it to move Field X and Y: sideways pushes Force toward carving (left) or lifting (right), and up adds Parting. Double-click to centre it.",
    "Open the Field page from its station, and set Focus Low and Focus High around the band where the two clash. Toggle Delta to hear only what Phase Weld changes.",
    "On a kick and bass, open Sub Phase and raise Sub Lock: the phase radar turns toward 0° as the sub falls into line with the kick.",
    "Click DRAG WAV to render two bars of the demo scene through your settings; when it reads Drag WAV · 2 bars, drag it onto a track.",
  ],
  examples: [
    {
      title: "Find out why the second kick loses weight",
      preset: "0-Deg Kick-Sub Lock",
      setup:
        "Let two identical kicks land over one sustained bass note. Insert Phase Weld on the bass and feed the kick to its sidechain. Keep the kick audible through its own track. Leave Hear off so you hear it only once.",
      steps: [
        "On Sub Phase, keep Sub Split at 115 Hz. Zero Sub Gain, Sub Duck, Phase Trim and Sub Lock. Turn Auto Makeup down to 0% so the plug-in won’t compensate for the level change as you compare the hits.",
        "Raise Sub Lock to 100%. Watch the before and after needles as each kick lands. The aim is a similar combined weight on both hits. Check the bus peak too, since adding the waves together can cost headroom.",
        "Move the second kick over a different bass note. Watch Coherence. Below its threshold the previous correction holds. Try a slower Servo Speed of 55 ms if the reading jumps around during the kick’s pitch sweep.",
        "Compare that result with Sub Lock off and Sub Duck at 10%, Sub Release at 65 ms. This makes a dip of up to 2.4 dB even when the pitches drift apart.",
      ],
      listen:
        "Check the attack and the sustained note separately. If the kick lands cleanly but the dip lasts into the next sixteenth, shorten Sub Release to 35 ms. Keep the version that survives the pitch change.",
      controls: [
        "subLock",
        "phaseConf",
        "phaseSpeed",
        "subDuck",
        "subDuckRelMs",
      ],
    },
    {
      title: "Clear one vocal through two competing parts",
      preset: "Lead Vocal Corridor",
      setup:
        "A short vocal hook disappears under a wide pad and a narrow synth riff. In a host that runs the three Phase Welds in the same process, use one Peer bus to send the same dry vocal to both instruments.",
      steps: [
        "Insert Phase Weld on the vocal before its delay, with Demo off. Pick an idle bus, say P1. Click SEND there and set THRU so Mix reads 0%. The delay throws stay out of the key signal.",
        "Load the starting preset on both instruments and click KEY on P1 in each. Play one line followed by a gap. Both Key meters should follow the words and fall during the delay tail.",
        "On the pad, set Force to −20%, Parting to 55% and Part Floor to 900 Hz. Leave Center Out selected. The upper chord moves aside while its lower notes stay near the centre.",
        "On the riff, remove the Collision → Parting route, then set Parting to 0%. Keep Force at −62% and narrow Focus Low and High to 1.2 and 4 kHz. This cuts a pocket around the consonants.",
      ],
      listen:
        "Fold the chorus to mono. If the pad goes hollow, halve Parting and move its Force toward −35%. If the riff stays dull between words, shorten its Release from 105 to 65 ms.",
      controls: [
        "peerSendBus",
        "triggerSource",
        "parting",
        "partFreqHz",
        "force",
      ],
    },
  ],
  layout: [
    "The window is the studio’s: the top bar, the stage, the deck of pages and the macro bar. The stage’s top strip holds KEY (the Trigger source), DEMO (the audition scene), Hear (Monitor Key), Delta and the source strip: Mod 1 to 6, Key Env, Collision, Phase Err, Centroid, Flux and the matrix. The large field display draws, across the spectrum, the track, the Key and the Field, with the focus band and the Sub Split and Part Floor marked; drag on it for Field X and Y, and DRAG WAV sits at its top right. On its right are the 0° sub phase radar, which opens the Sub Phase page, and the Peer Field Bus panel. Along the bottom are the stations, Field, Parting, Sub Phase, STN & Glue, Peer Bus, Master and Motion.",
    "While the track plays and no Key is coming in, the field display offers quick fixes: Use This Track (Self); Link P1 to P4, naming a Phase Weld already sending; or Send Key → P1, which makes this track a sender; and Play 2-Track Demo. On a sender with its Mix at 0%, Resume FX puts the Mix back to 100%.",
    "Phase Weld opens at 1280 × 800, or smaller where the screen needs it (80 % on a 1366 × 768 laptop); the size at the top bar’s right end opens a menu from 70 % to 200 %, and the session keeps the size. Its latency is the same whatever it is doing, and the dry sound is delayed and filtered to match, so a part-way Mix doesn’t comb-filter.",
  ],
  pages: [
    {
      title: "Field",
      body: [
        "Phase Weld splits both the track and the Key into 24 bands, each about as wide as the ear hears one pitch region. In each band the Key’s level, raised or lowered by Sensitivity and tilted by Key Tilt, then smoothed by Attack and Release, becomes a pressure from 0 to 1, half at about −30 dBFS. Outside Focus Low to Focus High the pressure fades away at 12 dB per octave. Spread shares each band’s pressure with its neighbours, and Stereo Link (on the Parting page) decides whether left and right are judged together or apart.",
        "Force acts where there is pressure. Negative Force (Repel) cuts the track, by up to Carve Floor at −100% and full pressure. Positive Force (Attract) lifts it, by up to Magnet Ceil. TRIGGER SOURCE picks the Key: Sidechain, Self (the track’s own input, for a single track) or Peer 1 to 4. The picture draws the focus band and Key Tilt faint, and the gain Phase Weld is putting on each band lit, with handles for Focus Low and Focus High. Delta Listen plays only the difference Phase Weld makes.",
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
        "Below Sub Split, a Linkwitz–Riley crossover takes the track’s sub apart from the rest. With Mono Sub Shield on, the sub is mono. Phase Weld compares the sub’s phase with the Key’s and turns the sub by that much times Sub Lock: at 100% it lands in phase with the Key, so a kick and a bass add up. A kick usually falls in pitch as it plays, so Phase Weld also learns what that kick leaves over and turns ahead by it, within the first few hits. The closer the two are in pitch, the more there is to line up. Phase Trim adds a turn of your own, and Sub Polarity flips it. Turning the phase changes no frequency’s level.",
        "Servo Speed is how long the measurement takes to settle. Coherence is how alike the two must be before Phase Weld updates its reading; between kick hits it holds the last one, so the sub doesn’t drift. Sub Duck turns the sub down, by up to 24 dB, while the Key’s low end plays, recovering over Sub Release; Sub Gain sets its level. The phase radar on the stage shows the phase before and after, and the coherence.",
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
        "The Peer bus lets Phase Welds on different tracks hear each other without sidechain routing. There are four buses, Peer 1 to 4, shared by every Phase Weld running in the same host process. A Phase Weld whose Send Bus is a peer puts its input on that bus, before it changes anything, labelled with its Track Role. Any other Phase Weld whose Trigger is that peer then uses it as its Key, and several can follow one bus. A sender that stops sending goes idle after half a second. Hosts that run each plug-in in a separate process can’t share the bus; use the sidechain there.",
        "On the stage’s Peer Field Bus panel, each row is a bus, with its sender’s role and level, or Idle. KEY makes this Phase Weld follow that bus, and SEND makes it send there (click again to stop). THRU sets this Phase Weld’s Mix to 0%, so a sender passes its own track through untouched, and back to 100%. The page draws the track, the Key and their collision in each of the 24 bands. While an audition scene plays, Phase Weld neither sends nor reads the bus.",
      ],
      sections: ["Peer Bus"],
    },
    {
      title: "Master",
      body: [
        "Auto Makeup matches the processed sound’s level to the dry sound’s, smoothly, by up to about 6 dB either way. Mix then blends it with the dry sound. The post chain follows: POST FILTER (Lowpass, Bandpass, Highpass or Notch), the Tilt EQ pivoting at 1 kHz, Width and Output.",
        `Monitor Key adds the Key to the output, after Output. Then the 4× True-Peak Limiter holds the peaks, between samples too, at Ceiling; the latency is the same with it on or off. QUALITY oversamples the drive 1×, 2× or 4×; at 1× Fast the spectral analysis is also shorter, which lowers the latency. ${ON_RENDER} Drag WAV renders at it too.`,
      ],
      sections: ["Master"],
    },
    {
      title: "Motion",
      body: [
        "Six modulators, Mod 1 to Mod 6, each with its own page. Each has a shape (Sine, Triangle, Ramp Up, Ramp Down, Square, Steps, Custom, Drift or ADSR), a mode (Sync, Retrig, 1-Shot, Free or Free R), a length or rate, Feel, Speed, Phase, Swing and Depth. Retrig, 1-Shot and Free R restart on a MIDI note sent to Phase Weld. Follow makes a modulator play another’s shape at a ratio. Mod 1 and Mod 2 are on in a new instance; the rest are off. Motion scales what every modulator sends.",
        "The matrix holds thirty-two routes. Its sources are the six modulators; Key Env, the Key’s level; Collision, the strongest pressure in any band; Phase Err, the sub’s phase against the Key before it is turned (±1 at ±180°); Centroid, the track’s brightness; Flux, how fast its spectrum changes; Wheel (CC1), Pressure and Note (0 at C3, ±1 three octaves away); and the eight macros. Its destinations are Phase Weld’s continuous values. In a new instance the macros are Force, Part, SubLock, Focus, Punch, Glue, Filter and Space.",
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
      "The first eight host parameters, so a controller’s first bank holds them.",
    force: "Negative is Repel, positive Attract. Field X adds to it.",
    parting: "Part Mode sets how. Field Y adds to it.",
    mix: "THRU on the Peer panel sets it to 0% or 100%.",
    focusHighHz: "It stays at least half an octave above Focus Low.",
    triggerSource:
      "Self is the track’s own input, for a single track; Peer 1 to 4 hear another Phase Weld’s Send Bus.",
    partMode:
      "Mid Only cuts the middle by up to 80%. In Mid Only and Side Only, Force works on the middle or the sides alone.",
    deltaListen: "Auto Makeup is left out of it.",
    stnFocus: "Stricter leaves more of the sound counted as noise.",
    peerSendBus: "While an audition scene plays, nothing is sent.",
    limit:
      "Its detector is 4× oversampled, so it catches peaks between samples; the latency is the same on or off.",
    sineGain: "It acts whether the field is working or not.",
    transGain: "It acts whether the field is working or not.",
    noiseGain: "It acts whether the field is working or not.",
    autoGain:
      "It moves smoothly, over about a fifth of a second, and Delta leaves it out.",
    auditionScene: "Drag WAV renders it; with Off, it renders Kick + Sub.",
    "mod{n}Mode":
      "Sync follows the host’s position; Retrig restarts on each MIDI note; 1-Shot plays once from the note; Free and Free R run in Hz, Free R restarting on each note.",
    "mod{n}Shape":
      "Custom plays the drawn curve, Drift is a smooth random walk, and ADSR a rise, fall, plateau and release.",
  },
};

export default manual;
