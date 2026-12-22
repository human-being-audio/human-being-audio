import { isProductSlug } from "./catalog.ts";
import type { ProductSlug } from "./catalog.ts";

export const stems = [
  ["kick", "Kick"],
  ["snare", "Snare"],
  ["tops", "Tops"],
  ["sub", "Sub"],
  ["reese", "Reese"],
  ["keys", "Keys"],
  ["return", "Tape"],
  ["fx", "Room + lifts"],
] as const;

export const locations = [
  [1, "DJ intro"],
  [17, "Hook"],
  [25, "Build A"],
  [33, "Drop A"],
  [49, "Switch"],
  [65, "Break"],
  [81, "Build B"],
  [89, "Drop B"],
  [105, "Turn"],
  [113, "Outro"],
] as const;

export interface Chapter {
  id: string;
  slug: string;
  title: string;
  topic: string;
  intro: string;
  seoDescription: string;
  visual: string;
  question: string;
  clue: string;
  options: [string, string, string];
  pair: [number, number];
  products: ProductSlug[];
  steps: [string, string][];
  challenge: string;
  reference: [string, string];
  finding: string;
  source: [string, number, string];
  meaning: string;
  spec: string;
}

export const course: Chapter[] = [
  {
    id: "05",
    slug: "drums",
    title: "Can you hear 15 ms?",
    topic: "Drums",
    intro:
      "Start a drum and bass track with five lanes and no samples. Make the hats drag while the snare stays nailed to the grid.",
    seoDescription:
      "Ableton Live DnB drum timing guide: hear a 15 ms hi-hat and ghost-note shift in a level-matched blind test, build a 5-lane synthesized kit, and read the DSP.",
    visual: "Kick, backbeat and tops turn on separate dials.",
    question: "Which hit moved?",
    clue: "Tap on beats two and four. Follow the quiet click just before beat three. Does the gap close? Now play the same comparison with the bass in. That’s the reference you lose when you solo the kit.",
    options: ["Straight sixteenths", "Late hats and ghosts", "Whole kit late"],
    pair: [0, 1],
    products: ["kick-stencil", "strike-body"],
    steps: [
      [
        "Start at the drop",
        "Open a blank Live Set in Arrangement. Use 4/4, 171.43 BPM and a fixed 1/16 grid. Loop bars 33–34. Put Kick Stencil on a MIDI track. Load Neuro Core 52, set Tune to 49 Hz and Length to 124 ms. Place MIDI note 36 on steps 1 and 11 of the first bar at velocities 125 and 116. Count the first square as 1.",
      ],
      [
        "Give the snare a job",
        "On a new track load Strike Body, Neuro Crack 185Hz. Put note 38 on steps 5 and 13 at 123 and 117. Duplicate the bar. Add a quieter kick on step 8 of bar two, velocity 89. If the second snare feels late, mute that extra kick before moving the snare.",
      ],
      [
        "Write two hat voices",
        "Use separate Strike Body tracks. Razor Neuro Hat plays steps 1, 3, 4, 6, 8, 9, 11, 12, 14, 15 and 16. Accent 3, 11 and 15 around velocity 105. Keep the even steps at 43–68. Open Trash Hat takes step 7. Put Side Stick Click on a fifth lane at 8, 10 and 16. In bar two move the open hats to 3 and 15 and the sticks to 4 and 12.",
      ],
      [
        "Delay the weak strokes",
        "Save the straight version. Turn the grid off in the MIDI editor and move the even-numbered hats and stick clicks right by about one sixth of a square. At this tempo a sixteenth is 87.5 ms. The reference shifts those hits by 15 ms, or 720 samples at 48 kHz. Keep every kick and snare in place.",
      ],
      [
        "Make the wrong move on purpose",
        "Return to the straight version. Set Track Delay to +30 ms on all five drum tracks. Compare with the bass you’ll write next, or use the player above. The space inside the kit stays intact while the bass gets a head start. Reset the delays and carry the late hats into chapter 06.",
      ],
    ],
    challenge:
      "Make eight bars. Change one kick in bar four and remove a hit just before bar eight rolls over. Mute the tops. If you can still point to the end of the phrase, the kick and snare are doing the arranging.",
    reference: ["Editing MIDI notes", "editing-midi"],
    finding:
      "The blind pair compares straight timing with delayed weak strokes. The third take slides the whole straight kit by 30 ms. In isolation you can hear the jump when switching, but the internal rhythm stays the same.",
    source: [
      "products/kick-stencil/engine/src/engine.cpp",
      369,
      "lengthSec = kick::hitLengthSec",
    ],
    meaning:
      "The time you place the kick and the time its body occupies are separate decisions. Kick Stencil calculates the hit length from Length and the active modifiers when it starts the voice. A longer kick can hide the next bass attack even with identical MIDI timing.",
    spec: "Render two identical downbeats at 48 kHz with humanisation off. Change only Length from 124 to 200 ms. Report the first active sample and the energy from 125 to 200 ms. Does the tail change without moving the attack?",
  },
  {
    id: "06",
    slug: "bass",
    title: "Who owns the low end?",
    topic: "Bass",
    intro:
      "Write two bass lines that disagree for a moment. Keep the rub in the middle of the sound and get it out of the sub.",
    seoDescription:
      "Ableton Live DnB bass layering guide: separate a Reese bass from a sub with high-pass cuts, test mono fold-down blind, and inspect the Subprint C++ code.",
    visual: "The straight spine carries the sub. The ribbons follow Subprint.",
    question: "Can mono fool you?",
    clue: "Listen to the second kick in the first bar. The two bass notes above it are a semitone apart. Fold both versions down to mono. Does the weight still wobble? A signal can sit dead centre and still fight another note.",
    options: ["Both full range", "Reese above 125 Hz", "Reese above 360 Hz"],
    pair: [0, 1],
    products: ["subprint", "tract-form"],
    steps: [
      [
        "Write the floor",
        "Keep the drum loop at bar 33. The recording used Warm Analog Sub in an earlier Tract Form. In the current version, load Black Satin, raise Sub on Fseq and set Amp Release on Play to 48 ms. Use MIDI numbers to avoid octave labels. Start F (29) on step 1 for just under two beats, then G (31) on 11 for just under one beat.",
      ],
      [
        "Let the upper voice disagree",
        "Add Subprint, Bristol Chest Roller. Set Detune to 28 cents, Filter 1 to 490 Hz and Release to 66 ms. Use 43% resonance, 76% Drive, 94% Width and 57% Sub Level. Play F (29) on steps 1 and 8, A♭ (32) on 11 and G (31) on 15. Give the four notes roughly 6, 2, 3 and 1 sixteenths. Leave a sliver of space at each end. Listen to G against A♭ on step 11.",
      ],
      [
        "Get the kick back",
        "Draw a volume dip on the sub at each kick. Start 3 ms ahead, reach about −28 dB relative to the sustained level at the hit, stay low for 34 ms and recover by 133 ms. Start with a shallower 7 dB dip on Subprint. If the kick feels detached, shorten the recovery before adding level.",
      ],
      [
        "Find the lowest useful cut",
        "Group the bass tracks. On Subprint alone use two 12 dB/octave low cuts in EQ Eight at 125 Hz as a starting point. Try bypass, then 360 Hz. The reference bounce uses a 24 dB/octave Butterworth filter. Match by ear as the two curves differ around the cutoff.",
      ],
      [
        "Test a different root",
        "Put Utility on the group. Switch Mono on and check the short G at the end. Switch it off, transpose both clips up three semitones and repeat. If the growl disappears, pull the cut down. If the long note beats against the sub, raise it a little or rewrite the interval.",
      ],
    ],
    challenge:
      "Bounce the bass group over eight bars. Make a second pass with the same notes in both voices. Level-match them. Pick the bar where removing the dissonance costs the most motion and keep the clash there alone.",
    reference: ["Utility and EQ Eight", "live-audio-effect-reference"],
    finding:
      "In this passage the 125 Hz cut reduces the Reese’s level below 90 Hz by about 24 dB. Summing the bass pair to mono changes that low band by less than 0.01 dB even with the cut bypassed. The competing pitches survive mono.",
    source: [
      "products/subprint/engine/src/engine.cpp",
      2441,
      "std::clamp(eff(ParamId::subLevel), 0.0, 1.0)",
    ],
    meaning:
      "Subprint has its own sub control. This line reads its effective level after modulation and keeps the value between zero and one. Lowering that control removes one source of bass. The high-pass filter also catches lows from the rest of the patch.",
    spec: "Render the same notes with Subprint Sub Level at zero and with the external high-pass. Keep a third pass unchanged. Measure RMS below 90 Hz and from 150 to 350 Hz for all three. Which move takes away less body for the same reduction down low?",
  },
  {
    id: "07",
    slug: "throws",
    title: "Write the reply on tape",
    topic: "Hook",
    intro:
      "Give three notes a second voice. Catch the last one on a return, print it, then turn a piece of the echo backwards.",
    seoDescription:
      "Ableton Live dub delay throws and reversed tape echoes with Sendust: automate return feeds, print stereo replies, take a blind test, and read the tape DSP.",
    visual: "Pink marks the dry phrase. Four heads carry the repeats.",
    question: "Where does the reply begin?",
    clue: "Sing the three dry notes. Switch from sending every note to sending the ending. Follow the empty beat before the next stab. Can you hear where the tape stops following the player and starts answering?",
    options: ["No tape", "Send every stab", "Last note + reverse"],
    pair: [1, 2],
    products: ["sendust", "hba-2x9", "lumenverb"],
    steps: [
      [
        "Leave room in the hook",
        "At bar 33 add HBA-2X9 with Comb Resin Pluck. Turn its delay and reverb mix down to zero. Put MIDI notes 77, 72 and 68 on steps 7, 10 and 14 at velocities 113, 101 and 101. Use lengths of 0.35, 0.22 and 0.49 beats. Set amp decay to 0.36 s and release to 0.14 s. In bar 34 answer with 67 on step 5 and 65 on step 8, for 0.32 and 0.55 beats.",
      ],
      [
        "Choose the first reflection",
        "Put Sendust on Return A with Spring Dub Chamber. Use 100% wet, Feedback 52%, Spring 24%, Tempo Sync on, a dotted quarter division and the Dotted head pattern. At 171.43 BPM a dotted quarter lasts 525 ms. Head one reads three quarters of that interval, so the first repeat arrives around 394 ms later. Listen for it just over a beat away.",
      ],
      [
        "Automate the feed",
        "Send the hook to A throughout one pass. Then draw the send up on just the last note for 0.72 beats, about 252 ms, and back down to silence. Let the return ring. Cutting the return fader instead will chop off the tail you want to keep.",
      ],
      [
        "Print an answer",
        "Create an audio track. In Audio From choose the Sendust return, then Post FX. Set Monitor to Off, leave its sends down, arm it and record two passes into Arrangement. Use the second pass so the first repeat has a history. Mute the live return and balance the recording against the dry hook.",
      ],
      [
        "Change the direction",
        "Copy a short piece of a printed repeat to a new audio lane. With Warp off, reverse the copy and transpose it down 12 semitones for half speed. Fade both ends. Place it on beat four every other bar. For a separate room, send selected snares and an HBA-2X9 Velvet Analog Pad to Lumenverb on Return B, Breathing Vault, 100% wet, 3.25 s decay.",
      ],
    ],
    challenge:
      "Make the same two-bar answer twice. Keep the first bounce intact and cut the second to silence one sixteenth before the next dry note. At low volume, can you sing the downbeat without the drums?",
    reference: ["Recording between tracks", "routing-and-i-o"],
    finding:
      "The blind pair compares a continuous send with selected throws plus a reversed print. Two things changed. Mute the reverse lane in Live to decide how much the send automation did on its own.",
    source: [
      "products/sendust/core/include/rm/tape.h",
      85,
      "{0.750, 1.500, 2.250, 3.000}",
    ],
    meaning:
      "These four numbers are distances between the write point and each tape head, expressed as multiples of the base delay. The division sets one clock. The head pattern decides where each echo lands against it.",
    spec: "Feed a single click into the wet return with feedback, wow and flutter off. Measure the first head at two tempos. Does doubling the tempo halve the arrival time? Check the first pulse against 393.75 ms at the session tempo.",
  },
  {
    id: "08",
    slug: "master",
    title: "Can you beat bypass?",
    topic: "Arrangement",
    intro:
      "Turn the loop into 128 bars, give the second drop a reason to exist and put the master on trial at equal loudness.",
    seoDescription:
      "Ableton Live DnB arrangement and mastering guide: turn an 8-bar loop into 128 bars, judge multiband clipping at −16 LUFS blind, and inspect Peak Mantle DSP.",
    visual: "Each column is a bar. The playhead crosses the second drop.",
    question: "Which snare survives?",
    clue: "Start at bar 85. Listen through the last four bars of the build, then hold your attention on the first snare after the drop. Does it jump out of the bass, or does the whole mix step back? Decide before you look at the settings.",
    options: ["Bypass", "Pushed chain", "Final pass"],
    pair: [0, 2],
    products: ["peak-mantle", "subprint", "lumenverb"],
    steps: [
      [
        "Block out 128 bars",
        "Use the ten locators below. Duplicate your eight bars across Drop A at 33–48. Make the switch at 49 by changing the bass rhythm. At 65 remove the backbeat and Reese. Leave the HBA-2X9 pad and the ends of the hook so the listener can still count.",
      ],
      [
        "Give the return a cost",
        "Bring the full hat pattern back at 81. Reverse a printed snare and slow it to quarter speed. Fade it in towards bar 89. Stop the lift on the downbeat. Change the Subprint movement for Drop B. Check both drops starting four bars early. If B needs more impact, try muting the last kick of the build.",
      ],
      [
        "Work backwards to the intro",
        "Start with drums a DJ can cue. Hint at the hook by 17 and tighten the gaps at 25. Use 105–112 to answer the second drop. Strip the outro at 113. Listen from bar 1 without touching the mouse and mark the first place you can predict the next eight bars.",
      ],
      [
        "Print three passes",
        "Save the premaster. Put Peak Mantle on Main with Streaming Glue. Our premaster peaks near −5.85 dBFS. Start with less input gain if yours is hotter. Bounce bypass, an exaggerated pass and a restrained pass with identical start and end points and normalisation off. Leave monitoring low while changing gain.",
      ],
      [
        "Take loudness out of the vote",
        "Align the prints on separate audio tracks in a clean Set. Match integrated loudness over bars 85–92 with clip gain. Use the same eight bars for each reading. Here they play at −16 LUFS. Switch without restarting. Check kick attack, the hat after it and how quickly the room rises again.",
      ],
    ],
    challenge:
      "Export the whole track and a version with four fewer bars before Drop B. Play both from the breakdown. Keep the longer build only if you can name what changes in those four bars.",
    reference: ["Arrangement and locators", "arrangement-view"],
    finding:
      "The blind pair is bypass against the final pass. The latter uses +8.5 dB input, +2.2 dB clip drive and 20% OTT depth. The pushed pass uses +18 dB, +12 dB and 75%. Both ceilings are −1.2 dB. The three excerpts are level-matched independently of the full master.",
    source: [
      "products/peak-mantle/engine/src/engine.cpp",
      322,
      "clipCfg.driveDb = evalParam(ParamId::clipDrive)",
    ],
    meaning:
      "This value drives the clipper inside the chain. Input gain acts earlier. An extra decibel there changes what reaches the multiband dynamics as well. Turning the final level down cannot reconstruct the original snare attack.",
    spec: "Bounce two passes. Move 3 dB from the input into clip drive on the second. Match their loudness, align their latency and compare the first 20 ms of the snare with the next 100 ms. Does the attack-to-body ratio stay the same?",
  },
];

// The course as the site shows it: whole, or not at all while it uses a plug-in the site doesn't
// list, since its chapters build one track and its Set needs every one of them.
export const LISTED_COURSE: readonly Chapter[] = course.every(({ products }) =>
  products.every((slug) => isProductSlug(slug))
)
  ? course
  : [];
