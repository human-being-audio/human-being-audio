import type { ProductManual } from "../manuals.ts";
import { MPE_PLAY, ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "HBA-3X12 separates a note into three moving bands above two centred harmonics. Each band can trace its own rhythm while the bass holds still.",
  ],
  quickStart: [
    "Choose Night Ferry and hold a low F.",
    "Drag sideways to change Shear. Drag down to pull the bands together and back up to separate them. Watch the Timing display as you listen.",
    "Try the same note in mono. Follow the strongest change in the upper harmonics.",
  ],
  examples: [
    {
      title: "Fit a moving bass under a vocal",
      preset: "Night Ferry",
      setup: "Loop a low F under a vocal phrase. Leave a bar for the tail.",
      steps: [
        "Start with the band rates together and reduce Shear. Listen for a single pulse.",
        "Keep harmonics 3–7 slow, move 8–20 a little faster and let 21–128 flicker above them.",
        "Lower Split, then raise it until you hear the three speeds. Back off Shear if the middle disappears under the vocal.",
      ],
      listen:
        "Mute the vocal and check in mono. The first two harmonics should hold the centre through the dips above them.",
      controls: ["shear", "split", "lowRate", "midRate", "highRate"],
    },
    {
      title: "Turn a chord into a reply",
      preset: "Triptych",
      setup:
        "Play a held triad, then enable the arpeggiator and choose Pendulum.",
      steps: [
        "Fit eight steps into your phrase and count them in groups of three, three and two.",
        "Shorten Gate so the movement leaves gaps. Raise the vowel mix on the last pair.",
        "Turn the arpeggiator off. Bend the top note of the original chord into the first note of the reply.",
      ],
      listen:
        "The last pair should sound like a pickup. If it sounds like a new downbeat, shorten the final vowel swell.",
      controls: ["arpRate", "arpLength", "arpGate", "vowelMix"],
    },
  ],
  layout: [
    "The ribbons show the three bands. Use the oscillator controls to set their weight and timing, then shape the combined note with the filters and envelopes.",
  ],
  pages: [
    {
      title: "Read the bands",
      body: [
        "Start with one oscillator and follow the Timing display. A dip shows you where a pair loses power. Add the other oscillator gently and check whether that dip still falls where you want it.",
      ],
      sections: ["Oscillators", "Filters", "Envelopes"],
    },
    {
      title: "Give the phrase a shape",
      body: [
        "Set the gate against the dry sound before adding space. A vowel return can carry through a rest, so listen for that tail before extending the gate.",
      ],
      sections: ["Arpeggiator", "Motion", "Vowel", "Space"],
    },
    {
      title: "Play independent lines",
      body: [
        "Try an octave with a still lower note. Move the upper note slowly while you keep the bass finger down.",
        MPE_PLAY,
        ON_RENDER,
      ],
      sections: ["Voicing", "Setup"],
    },
    {
      title: "Motion lanes",
      body: [
        "Start with a flat lane. Raise one point on the last beat and send the lane to a single control in the matrix. Turn the depth down until the change feels like a player leaning into the next bar.",
      ],
      sections: ["Mod 1", "Mod 2", "Mod 3", "Mod 4"],
    },
  ],
  parameters: {},
};
export default manual;
