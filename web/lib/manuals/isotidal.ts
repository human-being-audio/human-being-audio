import type { ProductManual } from "../manuals.ts";
import { MPE_PLAY, ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Isotidal moves the upper frequencies of a sound around a steady fundamental. Start with one long note so you can hear which part of the tone stays still.",
  ],
  quickStart: [
    "Load Tidal Glass and hold a fifth.",
    "Drag right to raise Prism, then upwards to increase Advection. Return along the same path slowly.",
    "Move one finger on an MPE keyboard and listen for the other note to stay put.",
  ],
  examples: [
    {
      title: "Open a chord into the chorus",
      preset: "Tidal Glass",
      setup:
        "Hold a two-bar chord under a dry drum loop. Leave the first bar alone.",
      steps: [
        "Raise Prism on the last two beats. Keep the root quiet enough to hear the top separate.",
        "Add Advection on the last beat and bring it down at the change.",
        "Compare low and high Viscosity with the same move. Keep the setting that lets the next chord speak cleanly.",
      ],
      listen:
        "The upper notes should spread before the change. Check in mono that the downbeat still has a clear pitch.",
      controls: ["prism", "advection", "viscosity"],
    },
    {
      title: "Give a bass line a second attack",
      preset: "Pressure Hull",
      setup:
        "Play two short roots and a held answer. Import a recording with a bright attack and a darker tail.",
      steps: [
        "Turn the imported layer down and balance the sub against the kick.",
        "Raise the import mix and scan Position from the tail back toward the attack over the long note.",
        "Widen the upper sound and check the phrase through one speaker.",
      ],
      listen:
        "A bright edge should arrive halfway through the held note without a second low thump.",
      controls: ["subLevel", "width", "position", "importMix"],
    },
  ],
  layout: [
    "The field shows the changing partials. Source sets their starting shape. Flow controls how they travel and Space places them around the centre.",
  ],
  pages: [
    {
      title: "Choose a spectrum",
      body: [
        "Import audio or a PNG image. Position picks a slice through the imported material. Compare the ends before setting up a sweep. Import Mix brings this spectrum into the oscillator sound.",
      ],
      sections: ["Source", "Flow"],
    },
    {
      title: "Separate movement and space",
      body: [
        "Set the filter and envelope against a dry beat. Add the vowel sound at the end of the phrase, then try ensemble or echo. The fundamental stays out of those two effects.",
      ],
      sections: ["Filters", "Envelopes", "Motion", "Space", "Vowel"],
    },
    {
      title: "Perform the chord",
      body: [
        "Leave enough voices for the old chord to fade as you play the next. Check the pitch bend range on the keyboard before recording.",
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
