import type { ProductManual } from "../manuals.ts";
import { MPE_PLAY, ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Varactor folds an oscillator into brighter shapes, then lets a light-sensitive gate round off each note. A second rhythm can change the sound underneath a repeating pitch sequence.",
  ],
  quickStart: [
    "Choose Berlin Warehouse 16, start the host clock and hold a key. The pattern plays for as long as you hold it.",
    "Reduce the lock depth to hear the repeating pitches alone. Bring the depth back while the sequence runs.",
    "Let go to stop the pattern. Load Vactrol Bongo Poly and set Seq Mode to Off to play it from the keyboard.",
  ],
  examples: [
    {
      title: "Move an accent through sixteen notes",
      preset: "Berlin Warehouse 16",
      setup:
        "Loop sixteen bars against a straight kick and hold one key throughout. Keep the first downbeat easy to recognise.",
      steps: [
        "Set pitch and lock lengths to 16 and listen for the brightest step.",
        "Change the lock length to 15. Follow the accent across the next four bars.",
        "Reduce lock depth until the accent slips behind the kick and bring it back a little.",
      ],
      listen:
        "The sound pattern gains one step each bar. The original pairing returns after 240 steps, or fifteen bars of sixteen.",
      controls: ["seqPitchLen", "seqLockLen", "seqLockDepth"],
    },
    {
      title: "Play a double hit with one envelope",
      preset: "Vactrol Bongo Poly",
      setup:
        "Set Seq Mode to Off. Play two close notes followed by a long rest. Repeat at the same velocity.",
      steps: [
        "Start with little fold. Increase gate decay until the second strike arrives while the lamp is still lit.",
        "Play the notes further apart and compare the second attack. Restore the short gap.",
        "Increase Fold until the pair cuts through a bass line. Ease off the strike if both notes sound equally hard.",
      ],
      listen:
        "The second note should pick up energy left by the first. Compare with a short decay at the same output level.",
      controls: ["lpgStrike", "lpgDecay", "foldAmount", "lpgMode"],
    },
  ],
  layout: [
    "The waveform shows where the fold turns back. Follow the light in the gate to see how much of one strike remains when the next arrives.",
  ],
  pages: [
    {
      title: "Shape the edge",
      body: [
        "Start with a smooth oscillator. Raise Fold slowly and move symmetry to push one side of the wave harder than the other. Compare models at matched volume.",
      ],
      sections: ["Complex Oscillator", "Wavefolder"],
    },
    {
      title: "Time the gate",
      body: [
        "Use the low-pass gate to link brightness and level. Keep the acid filter open while setting the decay, then add resonance in the gaps. Listen to a whole lock cycle before printing.",
      ],
      sections: [
        "Vactrol LPG",
        "Acid Filter",
        "Envelopes",
        "Sequencer & Arp",
        "Motion",
      ],
    },
    {
      title: "Check the sound in context",
      body: [
        "Compare a chord with a single line before raising the output. Let the room tail clear before judging the dry gate.",
        MPE_PLAY,
        ON_RENDER,
      ],
      sections: ["Voicing", "Setup", "Space & Output"],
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
