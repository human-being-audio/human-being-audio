import type { Takes, lessons } from "./lessons.ts";

type Source = readonly [
  file: string,
  line: number,
  fragment: string,
  label: string,
];

export type GuideSlug = (typeof lessons)[number]["slug"];

export interface Practice {
  title: string;
  brief: string;
  listen: string;
  settings: Takes;
  target: 0 | 1 | 2;
  reasons: Takes;
  caption: string;
  principle: string;
  moves: Takes;
  midi: string;
  manual: string;
  controls: string;
  trace: string;
  challenge: string;
  sources: readonly [Source, Source];
}

export const practice = {
  "pole-field": {
    target: 2,
    title: "Put the sweep behind the snare",
    brief:
      "The bass and snare keep asking for attention at the same instant. Find the take where the filter reaches the right side of the cube an eighth note after each snare.",
    listen:
      "Tap on two and four. Does the vowel turn before your tap, with it, or just after it?",
    settings: ["270° · On the snare", "0° · Before", "180° · After"],
    reasons: [
      "The sweep arrives on the backbeat. This glues the two sounds together. Switch away if you want to hear two separate accents.",
      "The sweep leads by 175 ms. It pulls you towards the snare, a useful way to build urgency going into a drop.",
      "The sweep answers the snare 175 ms later. The drum gets a clear accent and the bass fills the space that follows.",
    ],
    caption:
      "One bar. The lines mark snares on two and four. Each curve shows Mod 1. Its high points send Morph X to the right.",
    principle:
      "Rate determines how often a gesture repeats. Phase determines where in the gesture playback begins. A half-note cycle lasts two beats. A quarter turn of that cycle moves the accent by half a beat while the groove stays locked.",
    moves: [
      "Loop the MIDI note through Subprint’s Velvet Analog Reese. Add Pole Field’s Ocean Phase Halo. Centre X, set Y, Z, Spread and Transform to zero, and turn Mix and Motion all the way up.",
      "Turn off Mods 2–4. Route Mod 1 to Morph X at +100% in Matrix. On Mod 1, choose Sine, Sync, 1/2 and full Depth. Compare Phase at 270°, 0° and 180° over the drums.",
      "Now keep 180° but change Length to 1 bar. Count how often the vowel turns. Retune Phase to answer just the second snare, then bring the rest of your track back.",
    ],
    midi: "Held bass note for Subprint",
    manual: "page-motion-modulators",
    controls: "Motion and sync",
    trace:
      "The host tells the plug-in how many beats have elapsed. The engine divides by the cycle length, adds the phase offset in turns, and keeps the fractional part. Adding a positive offset advances the wave. That’s why turning Phase up can make the accent happen earlier.",
    challenge:
      "Ask an agent to start playback halfway through bar three and compare it with playing from bar one. At the same song position, a synced sine should point the same way. Check the modulation value itself so the filter’s settling time doesn’t confuse the result.",
    sources: [
      [
        "modules/dsp/include/hba/dsp/lane_math.h",
        260,
        "phaseDegrees / 360.0",
        "Beat position to phase",
      ],
      [
        "modules/dsp/tests/CurveTests.cpp",
        85,
        "lanePhase(1.0, 4.0, 90.0)",
        "Phase arithmetic test",
      ],
    ],
  },
  "tract-form": {
    target: 2,
    title: "Make a pocket for the kick",
    brief:
      "The kick needs a clean start. A big gap makes the bass feel late. Find the smallest delay here that lets the kick speak first. The kick pattern, pitches and note endings stay put.",
    listen:
      "Follow the first kick, then the quick pair in bar two. Listen for the space before the low note grows.",
    settings: ["Together · 0 ms", "1/8 later · 175 ms", "1/16 later · 87.5 ms"],
    reasons: [
      "Both attacks land together. That can give you a single heavy hit. If the kick seems to shrink on certain notes, try separating the attacks before boosting the drum.",
      "The bass waits an eighth note. The bounce is pronounced, but the short notes between closely spaced kicks barely get going.",
      "One sixteenth leaves a moment for the kick and keeps more of each bass note. Try this spacing first, then listen for the shortest note in bar two.",
    ],
    caption:
      "Bar one. The lines are kicks on steps 1 and 11. Each block spans a held MIDI note. Its right edge stays fixed as the start moves.",
    principle:
      "At this tempo a beat lasts 350 ms. Starting a note one sixteenth later costs 87.5 ms of sustain when you keep the end fixed. Moving the whole note also moves its tail, which can put the clash right back under the next kick.",
    moves: [
      "Drop the bass MIDI and backing on separate tracks at bar one. Load Black Satin. On Play, set Amp Release to 40 ms. Play the notes in Mono.",
      "Duplicate the clip. On a sixteenth-note grid, drag only the left edges of the bass notes one division to the right. Keep the ends fixed. Compare both clips in mono at the same volume.",
      "In bar two the kicks on steps 8 and 11 are close together. Try delaying only the first note of the bar. If the next attack still blurs, shorten the preceding note or its release. Change one at a time.",
    ],
    midi: "Bass line starting on the kicks",
    manual: "page-play",
    controls: "Play, voicing and AMP",
    trace:
      "A MIDI note ending tells the synth to let go. The level then falls over the release stage. If another key is still held, Tract Form can return to that pitch. With Legato, overlapping notes can share a single attack. A line of touching blocks can sound quite different from separated notes.",
    challenge:
      "Ask an agent for two renders of the same phrase with the sustain pedal up. Overlap the notes in one and separate them in the other. Lengthen Attack to 100 ms to make a restart obvious. Compare Legato with Mono and listen at the second note.",
    sources: [
      [
        "products/tract-form/engine/src/engine.cpp",
        410,
        "vMode == VoiceMode::legato",
        "Legato skips a new attack when notes overlap",
      ],
      [
        "products/tract-form/tests/engine/TruthTests.cpp",
        679,
        "Mono and legato restore the previous held member",
        "Returning to the held note",
      ],
    ],
  },
  cutline: {
    target: 2,
    title: "Leave the downbeat open",
    brief:
      "The fill sounds exciting on its own but the next section arrives weakly. Find the version that keeps the regular kick and leaves the last two sixteenth notes free of new hits.",
    listen:
      "Count bar four into one. Listen first to the low drum, then to the little taps just before the loop restarts.",
    settings: ["Full kit", "Kick kept", "Kick kept · Gap"],
    reasons: [
      "The kick joins the roll on steps 9, 11, 12, 14 and 16. The last of those hits competes with the kick that starts the next phrase.",
      "Only the regular kick on 11 remains. The upper roll stays busy to the very end. Listen for the snare on 16.",
      "The kick stays on 11 and the upper roll finishes on 14. The final eighth note has no new hits. The ringing sound belongs to earlier drums.",
    ],
    caption:
      "Last two beats of bar four, steps 9–16. Read down each grid for kick, snare, hats and ghosts. The empty space on the right leads into beat one.",
    principle:
      "Cutline makes a separate decision for each lane. One written fill hit replaces that lane’s ordinary pattern across the fill window. An empty fill lane lets the ordinary pattern through. This gives you a way to change the top of a beat and keep the weight underneath.",
    moves: [
      "Load Darkstep. Set up the main groove above. Under Fill, choose 2 beats every 4 bars, leave Fill now off and clear the saved fill in Draw the fill. Keep Density full.",
      "Leave the kick row empty. Place snares on 10, 13, 14 and 16, hats on 9, 11, 13 and 15, and quiet ghosts on 9, 12 and 15. Put one kick on 16. Notice what happens to the kick on 11. Erase 16 again.",
      "Remove the snare on 16 and both taps on 15. Record the transition twice, once with the gap and once without. Start playback a bar early so you judge the return in time.",
    ],
    midi: "Drum reference for the piano roll · General MIDI, channel 10",
    manual: "page-fill",
    controls: "Fill and lane replacement",
    trace:
      "First Cutline decides whether this bar gets a fill. It then checks which lanes have anything written in the fill window. For those lanes it reads every step in that window from the fill, including rests. This is why writing one kick can remove a different kick.",
    challenge:
      "Ask an agent to test a two-beat fill with one written snare and an empty kick row. Expect the original kick, the new snare and no old snare inside the window. Lower Density and verify the written fill still plays. Compare the next bar with a regular bar.",
    sources: [
      [
        "products/cutline/engine/src/resolve.cpp",
        122,
        "laneFilled && step >= fillFrom",
        "Choosing the lane",
      ],
      [
        "products/cutline/tests/engine/ResolveTests.cpp",
        96,
        "replaces only the lanes",
        "Lane and Density test",
      ],
    ],
  },
  lumenverb: {
    target: 1,
    title: "Keep the space, rescue the attack",
    brief:
      "The keys sit too far back. Find the take where the chord starts clearly and a long room still hangs behind it. We matched the playback loudness of the three recordings.",
    listen:
      "Listen to the front of the first chord, then the gap after the final snare. Which take keeps both details?",
    settings: ["4.6 s · Mix 78%", "4.6 s · Mix 32%", "0.5 s · Mix 78%"],
    reasons: [
      "The long room is prominent right from the attack. It fills the space beautifully, but the keys sound farther away.",
      "The dry chord comes forward. The room is about 8 dB quieter over the final beat and still lasts across it. Only Mix changed from the louder long room.",
      "The room is still prominent at the start. It dies away much sooner. This clears the gap but does less to bring the first instant of the chord forward.",
    ],
    caption:
      "Final bar. Each column measures the solo recording over one sixteenth note on the same −110 to 0 dBFS scale. The last four columns cover the final beat.",
    principle:
      "A sound can be too wet at the start and still have the right ending. Mix changes the balance between the direct sound and the room. Decay changes how quickly energy leaves the long reverb. Judge those at two different points in the phrase.",
    moves: [
      "Put the chord MIDI on HBA-2X9 with Sine Fold Keys. Turn off its delay and reverb. Insert Lumenverb, load Breathing Vault and set Motion to zero with Freeze off. The listening takes also send a rim snare through the room.",
      "Start at 4.6 seconds and 78% Mix. Drop Mix to 32%. Match playback loudness with Output and keep the limiter out of gain reduction. Compare the attacks. Then restore 78% and shorten Decay to 0.5 seconds.",
      "Make the long, quiet version your verse sound. Raise Mix on the last chord only. If the next phrase feels blurred, shorten Decay on a duplicate and compare both transitions with the bass playing.",
    ],
    midi: "HBA-2X9 chords only",
    manual: "page-space",
    controls: "Space and the two chambers",
    trace:
      "Lumenverb blends a short chamber with a longer network of delays. Decay shapes the network. The chamber can still ring after a short Decay setting. At the output, two separate gains balance the dry sound and that combined room, then Output scales both together.",
    challenge:
      "Ask an agent to isolate the long chamber, feed it one short hit and compare the level lost over half a second. At a 1.5-second decay, expect roughly 20 dB of loss per half second. Repeat at two sample rates. Restore the chamber blend before judging the preset.",
    sources: [
      [
        "products/lumenverb/engine/src/engine.cpp",
        1007,
        "d.smDryG * dryL + d.smWetG * wetL",
        "Direct and wet signals",
      ],
      [
        "products/lumenverb/tests/engine/TruthTests.cpp",
        102,
        "FDN RT60 decay",
        "Decay measurement test",
      ],
    ],
  },
} as const satisfies Record<GuideSlug, Practice>;
