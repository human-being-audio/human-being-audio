import type { ProductManual } from "../manuals.ts";
import { MPE_PLAY, ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Tract Form is a twelve-voice synthesizer. Each voice has eight pitched formants and eight noise sources. A formant is a peak in the spectrum. Move the peaks while holding a low note and you can hear a vowel change without moving the note.",
    "In version 4 the factory bank and engine have changed. Earlier sessions carry over width, motion, sub level and available amp envelope settings. Render any parts that need their original sound before you update.",
  ],
  quickStart: [
    "Load Mouthprint and hold MIDI note 41. Move Giant to lower the voice and Smile to pull the vowel forward.",
    "Click the preset name to open the library. Search for a genre like jungle or dreamwave, or try 166 to find sounds written for that tempo. Your project sets the tempo.",
    "For a riff, hold a single note on Jungle Telegraph. For an arpeggio, hold F, A♭, C and E♭ on Prism Runner. Open Pattern to edit the notes.",
    "For a choir, load Snow Choir and play a chord. Use the ribbon to change the size of the throat while the chord rings.",
  ],
  examples: [
    {
      title: "Leave a hole for the snare",
      preset: "Jungle Telegraph",
      setup:
        "Set the tempo to 166 BPM. Loop a bar of drums with snares on beats two and four. Hold MIDI 41 through the bar.",
      steps: [
        "Open Pattern. At the sixteenth-note rate, steps 5 and 13 fall on the two snares before swing.",
        "Pull the velocity of those steps down to zero. If the previous note still masks a snare, shorten Gate.",
        "Add a pickup on step 12. Raise its pitch by seven semitones and keep its velocity below the first note.",
      ],
      listen:
        "Compare the first snare with the second. Keep the pickup quiet enough that you still hear both attacks.",
      controls: [
        "patternRate",
        "step5Velocity",
        "step13Velocity",
        "patternGate",
        "step12Pitch",
      ],
    },
    {
      title: "Make a chord follow a sung phrase",
      preset: "Ventriloquist",
      setup:
        "Send a vocal loop to the instrument’s sidechain. In Live 12, expand the VST3 device and choose the vocal track under Audio From.",
      steps: [
        "Set Fseq to one bar. Start the transport and hold a chord. Raise Follow until the voice starts opening and closing the sound.",
        "After a complete bar with signal, click Capture last cycle. If Follow has modulation routes, Capture + unlink Follow removes them in the same undo step.",
        "Mute the vocal. Shorten a consonant by drawing a narrower peak in Breath and open Jaw on a long vowel. Save the patch to keep the curves.",
      ],
      listen:
        "Transpose the chord. The notes move together while the breaths and accents stay in time. The capture stores four curves, so fast syllables can lose detail.",
      controls: ["follow", "seqLength", "sequence", "jaw", "breath"],
    },
  ],
  layout: [
    "The ribbon shows the shape of the formants through a phrase. Its front edge follows the playing voice. It shows the synthesis model before the effects.",
    "Select a station below the ribbon to open its controls. Eight macros run along the bottom. Touch plays the selected note or chord from the stage. Hold keeps it sounding.",
    "Use WAV to render a part for dragging into your host. Capture live articulation first, or turn Follow down to zero and remove its active modulation routes.",
  ],
  pages: [
    {
      title: "Fseq",
      body: [
        "Draw Jaw, Tongue, Breath and Level over a cycle. Sync follows the transport, Retrig starts the phrase on a note and Once holds the last point. Depth blends the phrase with the static mouth position.",
        "Follow takes articulation from the sidechain. At full Follow, silent input gives silence. A jump in the transport discards an incomplete cycle.",
      ],
      sections: ["Fseq"],
    },
    {
      title: "Mouth and Pairs",
      body: [
        "Move sideways on Mouth to change Tongue and vertically to open Jaw. Drag directly on the ribbon to change Throat and Focus.",
        "Select a pair to set the peak’s centre, bandwidth, skirt and the levels of voice and noise. Drag horizontally in the constellation to change which noise sources feed each peak. Drag vertically to set FM Index.",
      ],
      sections: ["Voice", "Operators"],
    },
    {
      title: "Filters and Shaper",
      body: [
        "Choose the filter routing before tuning the cutoffs. Split sends pitched energy to Filter 1 and noise to Filter 2. For a softer attack, lower the cutoff on the noise path first. Drag up on the shaper curve to push the drive.",
      ],
      sections: ["Filters"],
    },
    {
      title: "Play",
      body: [
        "Choose Poly for chords. Mono restarts the envelope on each note. Legato ties overlapping notes. The amp envelope sets how quickly a note arrives and how long it rings after release.",
        MPE_PLAY,
        "Load Mouthprint and switch to Poly. Hold the root steady, bring vibrato into a higher note with pressure, then slide to change its vowel.",
        ON_RENDER,
      ],
      sections: ["Voicing", "Envelopes", "Setup"],
    },
    {
      title: "Space",
      body: [
        "Chorus widens the voice, the phaser moves notches through it and the echo sends the phrase back in time. Turn down feedback if a new consonant lands over an old one.",
      ],
      sections: ["Space"],
    },
    {
      title: "Pattern",
      body: [
        "Sequence transposes each step from the most recent held key. Up, Down and Pendulum choose from a held chord and add the step’s pitch offset. Off returns the notes to your keyboard.",
        "Draw up to 16 pitches within two octaves of the input. Use the lower lane for velocity. Zero makes a rest. Select a step with the arrows for precise edits. Gate sets the sounding portion of each step. Swing delays every other step.",
      ],
      sections: ["Pattern"],
    },
    {
      title: "Motion",
      body: [
        "The four Motion lanes run independently of the notes in Pattern and the mouth in Fseq. Route a slow lane to Throat in Matrix. Add the wheel as the Via source to bring that movement in during a held note.",
      ],
      sections: ["Motion", "Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {},
};

export default manual;
