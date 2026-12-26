import { isProductSlug } from "./catalog.ts";
import type { ProductSlug } from "./catalog.ts";
import { spell } from "./install-notes.ts";

export type Takes = readonly [string, string, string];
interface Lesson {
  slug: ProductSlug;
  title: string;
  intro: string;
  seoDescription: string;
  topic: string;
  backing: string;
  mixCue: string;
  visual: string;
  setup: string;
  listen: string;
  takes: Takes;
  clues: Takes;
  question: string;
  answer: string;
  steps: Takes;
  studio: string;
  catch: string;
  screenshot: number;
  line: number;
  code: string;
  translation: string;
  prompt: string;
  verify: string;
}

export const lessons = [
  {
    slug: "pole-field",
    backing: "Cutline drums",
    mixCue:
      "Switch between A and C. Which part of the sweep sounds like an answer to the snare?",
    visual:
      "The bars run from low tones on the left to high tones on the right. Taller bars mean louder tones.",
    setup:
      "Subprint plays one low G with the Velvet Analog Reese preset. In Pole Field, Mix is at 100%, Spread and Transform at zero. A and B hold Morph X at opposite ends. C uses a one-bar sine wave on Mod 1 to move X between them.",
    title: "Make one note talk",
    topic: "Filter movement",
    intro:
      "Give a held bass note a question and an answer without playing a second pitch.",
    seoDescription:
      "Learn Z-plane and vowel filter modulation on a held bass note using Pole Field. Interactive audio A/B takes, studio steps, and C++ DSP smoothing walkthrough.",
    listen:
      "Sing a steady note and change “oo” to “ah”. Your mouth changes which parts of the sound stand out. A filter can do something similar. The higher tones in this bass note are called harmonics. Listen for the filter picking out different ones.",
    takes: ["Hold left", "Hold right", "Sweep"],
    clues: [
      "Hum along with the low note. Keep humming when you switch to B.",
      "The pitch stays put. Listen to the change in the grain above it.",
      "Listen for a vowel opening and closing once a bar. Follow it with your mouth.",
    ],
    question: "What would you draw in the track to get that talking sound?",
    answer:
      "One long note and a moving filter. Try humming with C again. If you can stay on one pitch while the vowel changes, you’ve separated the pitch from the tone colour.",
    studio: "Give the last bar a voice",
    steps: [
      "Loop four bars of a buzzy bass. A Reese works well because its slightly detuned waves give the filter plenty to shape. Put Pole Field after it.",
      "Load Ocean Phase Halo. On Morph, set Motion to 0% to stop the preset moving. Keep Phase Razor selected. Set Y and Z to 0%, then drag the puck left and right.",
      "Hold the left position for three bars. In bar four, record a rise and fall on Morph X. Bring the drums back. Can you time the sweep to answer the snare?",
    ],
    catch:
      "If the vowel is hard to hear, try a brighter source. A pure sine gives a filter very little to pick out.",
    screenshot: 0,
    line: 524,
    code: "const double sX = morphX.step(target(ParamId::morphX), controlCoef);",
    translation:
      "When you jump from left to right, the filter travels there in tiny steps. This is called smoothing. It helps prevent a click when a control changes suddenly. The movement you recorded still sets the rhythm.",
    prompt:
      "Where does Morph X get smoothed? Trace it from the host to the filter. Show how you would test a sudden jump without changing Y or Z.",
    verify:
      "Hold one note and jump between the two positions. Check for clicks at the jump, then compare the settled sound at each end.",
  },
  {
    slug: "tract-form",
    backing: "Cutline drums and HBA-2X9 chords",
    mixCue:
      "Switch from A to B. Can you pick out the short bass notes between the chords?",
    visual:
      "Silver traces the low tones. Teal traces the higher tones that give the bass its voice.",
    setup:
      "This recording uses the earlier Tract Form engine. Listen to the difference between the sub alone and the sound with upper harmonics. The steps below use the current instrument.",
    title: "Keep the low note steady",
    topic: "Bass layers",
    intro:
      "Write a bass line you can follow on small speakers and still feel through a subwoofer.",
    seoDescription:
      "Build formant bass lines that translate from phone speakers to subwoofers with Tract Form. Interactive audio takes, MIDI study, and C++ synth engine code.",
    listen:
      "A bass part can do two jobs. The sub gives it weight. The higher tones tell you which notes are playing, even when a speaker struggles to reproduce the lowest one. Listen to the same rhythm three ways.",
    takes: ["Sub alone", "Add body", "Move the vowel"],
    clues: [
      "Follow the gaps between notes. On a phone this may be very quiet. Keep the volume where it is.",
      "Follow the buzz that outlines the rhythm. Listen for two short notes near the end.",
      "The upper tone opens and closes. Hum the lower part through the change.",
    ],
    question:
      "If the bass vanishes on a phone, which part would you change first?",
    answer:
      "Try the body first. Turning up a frequency the speaker can’t reproduce can eat into the room you have left before clipping. A little more upper tone can make the rhythm clear at the same listening level.",
    studio: "Make a bass line travel",
    steps: [
      "Load Mouthprint and hold a low G. Pull Fseq Depth down to hear the starting vowel.",
      "On Fseq, move Sub down and back up. Notice the change in the lowest tone while the vowel is still clear.",
      "On Mouth, move Tongue and Jaw on the long note. Bring Fseq Depth back up and listen to the difference between the long and short notes.",
    ],
    catch:
      "If the kick loses its edge, shorten the bass note before the kick. That gives the drum a clean start without changing the tone of the whole phrase.",
    screenshot: 0,
    line: 1054,
    code: "subMix += sub * sm.subLevel * .62 * gain;",
    translation:
      "The synth gives the sub its own level control. The same note envelope controls the sub and the pitched formants.",
    prompt:
      "Where does the sub join the voice? Trace both paths from the oscillator to the stereo output.",
    verify:
      "Use the same MIDI notes twice. Drop Sub Anchor to zero on the second pass and compare the lowest peak in each spectrum.",
  },
  {
    slug: "cutline",
    backing: "Tract Form bass and HBA-2X9 chords",
    mixCue:
      "Compare B and C. Listen for the drums taking over the gap at the end of the phrase.",
    visual:
      "Read down the rows for kick, snare, hi-hat and ghost notes. Brighter pads play louder.",
    setup:
      "The recording uses two bars of Darkstep drums. We vary the quiet hits in the second bar. In C we also give the kick, ghost and hat lanes their own fills. Start with the snare alone in the exercise so you can hear what one lane contributes.",
    title: "Write a fill that lands",
    topic: "Drum phrasing",
    intro:
      "Make four bars feel like a phrase. Keep a beat the listener can follow while the last two beats change.",
    seoDescription:
      "Program drum and bass grooves, ghost notes, and fourth-bar fills in Cutline. Interactive beat takes, step-sequencer workflow, and C++ fill logic explained.",
    listen:
      "Count “one, two, three, four” with the loop. The strong snare on two and four is the backbeat. A ghost note is a quieter hit between accents. A fill changes the pattern briefly to lead you back to one.",
    takes: ["Core beat", "Ghost notes", "Fourth-bar fill"],
    clues: [
      "Tap with the loud snare on two and four. Keep tapping as you switch.",
      "Pick out the quiet taps and extra hats. The strong beats still land in the same place.",
      "Watch the fourth bar. The last eight steps change, then the first kick comes back.",
    ],
    question:
      "How much of the loop did you need to change to signal the restart?",
    answer:
      "Half of the last bar. That’s two beats, or eight steps on this sixteen-step grid. Keeping the rest familiar makes a small change sound like a clear cue.",
    studio: "Lead into the downbeat",
    steps: [
      "Load Darkstep. In Pattern, press Clear and choose 1 bar. In Core, put kicks on steps 1 and 11, snares on 5 and 13, and hats on 3, 7, 11 and 15.",
      "Loop four bars in your music software. Add Ghost hits on 8 and 10 in Groove. Drag each hit down to soften it. Add a few hats in Detail. Move Density from zero to full.",
      "Open Fill. Choose Draw the fill, then Clear to erase the saved fill. Set Length to 2 beats and Every to 4 bars. Add snares on 11, 13, 14 and 16. Try removing 16. Does the next kick land harder?",
    ],
    catch:
      "If the fill feels rushed, leave the kick lane blank in the fill. An untouched lane keeps its regular pattern, so the kick can carry the pulse.",
    screenshot: 0,
    line: 608,
    code: "const bool fill = fillActiveFor(pat, bar, part.pass, b.fillNow, everyBars, scaledEnd, b.beatsPerMs);",
    translation:
      "Cutline asks “is this a fill bar?” The answer is a yes or no, called a bool. The sequencer uses it to pick the hits for this bar. That’s why you can change how often the fill plays without redrawing a single note.",
    prompt:
      "How does Cutline decide when a fill plays? Show a test for eight bars with Every set to four and Fill now off. Check the untouched kick lane too.",
    verify:
      "Count from bar one. Expect fills on four and eight, the regular pattern on five, and the same kick timing throughout.",
  },
  {
    slug: "lumenverb",
    backing: "Tract Form bass with a Cutline kick and hats",
    mixCue:
      "Switch between B and C. Can you hear the room behind the bass in the gap after the snare?",
    visual:
      "White bars show the original hits. Blue shows the reverb. New sounds enter on the left.",
    setup:
      "HBA-2X9 plays Sine Fold Keys alongside a Liquid Rim Snare from Strike Body. A is the original pair. For B and C both go through Breathing Vault with Motion at zero and Mix at 56%. We matched playback loudness across the three takes.",
    title: "Make room for a chord",
    topic: "Reverb decay",
    intro:
      "Choose how long a room should ring by listening to the start of the next chord.",
    seoDescription:
      "Dial in velvet noise reverb decay and mix around chord changes with Lumenverb. Level-matched A/B listening takes, studio steps, and C++ FDN code explained.",
    listen:
      "Play a short chord and lift your hand. The reverb that hangs in the air is the tail. Mix sets how much reverb you hear. Decay controls how long it takes to fade. Compare the dry sound, with no reverb, to two different tails.",
    takes: ["Dry", "0.5 seconds", "4.6 seconds"],
    clues: [
      "Listen for the third chord, then the snare. Use the silence that follows as a landmark.",
      "Listen for a soft halo after the keys stop. The next chord still has a clear edge.",
      "The room keeps ringing into the next chord. Listen for both harmonies at once.",
    ],
    question:
      "Which tail would you pick for a busy verse and which for a breakdown?",
    answer:
      "Try B when the chords change quickly and C when you want them to blend. Swap them once. If you can still hear each new attack, the longer room may work even in the verse.",
    studio: "Fit the room to the rhythm",
    steps: [
      "Put Lumenverb on a track playing short chords. Load Breathing Vault, turn Motion down to zero and leave Freeze off. In Output, set Mix to 56%.",
      "In Space, set Decay to 0.5 seconds, then try 4.6 seconds without touching Mix. Stop on one chord and listen to the tail. Restart the loop and focus on the first instant of the next chord.",
      "Bring back the rest of the track. Shorten Decay until each new chord reads clearly. For a transition, let the final chord ring across the gap before the drums return.",
    ],
    catch:
      "If the tail is the right length but masks the keys from the start, bring Mix down. You can keep the long fade and make it quieter.",
    screenshot: 2,
    line: 610,
    code: "fdnShelfCoefs[line] = JotShelfCoefs::make(delaySec, smDecay * 0.001, smDecayTilt, false, sr);",
    translation:
      "The room sends sound around a loop. A filter takes a little away each time. A longer Decay lets more sound survive each trip. Look for 0.001 in the code. It converts the control’s milliseconds into the seconds the filter needs.",
    prompt:
      "Where do milliseconds become seconds in the reverb loop? Compare two renders of one short hit at the same Mix with Freeze off. Change only Decay.",
    verify:
      "Listen after the hit and compare the level a second later. The long setting should still ring. Decay describes a gradual fade. The tail can still be audible after that time.",
  },
] as const satisfies readonly Lesson[];

// The lessons the site shows: those on a plug-in it lists.
export const LISTED_LESSONS: readonly (typeof lessons)[number][] =
  lessons.filter(({ slug }) => isProductSlug(slug));

// How /learn counts its field guides: "four short studies".
export const studiesOf = (count: number): string =>
  `${spell(count)} short ${count === 1 ? "study" : "studies"}`;

// What /learn holds, with the Blind Corner chapters (`chapters` of them) or without any.
export const guidesDescription = (
  lessonCount: number,
  chapters: number
): string =>
  chapters > 0
    ? `Build a drum and bass track in Ableton Live, test your ears and explore the code behind ${spell(lessonCount + chapters)} playable lessons.`
    : `Hear a sound, try it in a mix and explore the code behind it in ${studiesOf(lessonCount)}.`;
