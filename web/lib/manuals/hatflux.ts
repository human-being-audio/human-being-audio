import type { ProductManual } from "../manuals.ts";
import { MPE_PLAY, ON_RENDER } from "./kit.ts";

const manual: ProductManual = {
  intro: [
    "Hatflux puts a moving metal surface under your fingers. Strike it, move the contact point and stop the vibration with pressure. Four lanes carry a groove underneath.",
  ],
  quickStart: [
    "Turn LOCK off on the micro-groove strip and load MPE Palm Catch.",
    "Trigger 42 and 46 in turn, then 51 for a longer ring. Shorten the plate decay to fit the space between hits.",
    "Enable MPE beside PLAY and in the host. Hold 51 and squeeze halfway through the tail.",
  ],
  examples: [
    {
      title: "Leave a hole for the backbeat",
      preset: "MPE Palm Catch",
      setup: "Loop a kick and snare. Play a ride on 51 just before the snare.",
      steps: [
        "Bend the ride up two semitones and increase pressure as the snare hits. Relax without retriggering.",
        "Strike again with slide low and then high to move the strike toward the rim.",
        "Add 46 with another finger and keep it ringing while you catch the ride.",
      ],
      listen:
        "The ride should stay quiet after you relax. If both tails vanish, check that the hits occupy separate member channels.",
      controls: ["plateStrike", "plateDecay", "clutchOpen"],
    },
    {
      title: "Make a top loop turn around",
      preset: "MPE Skipping Wire",
      setup:
        "Turn LOCK off on the micro-groove strip before you load the preset, then start the transport on bar one.",
      steps: [
        "Count how often the shaker comes back against the hat. Set both lane lengths equal for comparison, then shorten the shaker by one step.",
        "Alternate 56 and 61 over the backbeat and slide down on the second strike.",
        "Play 70 in the gap and slide up to thicken that throw. Reduce swing if the next hat feels late.",
      ],
      listen:
        "The shaker accent should keep moving across the bar while your backbeat stays put.",
      controls: ["grooveShkLen", "grooveHatLen", "grooveSwing"],
    },
  ],
  layout: [
    "The plate is a playing surface. The sound pages separate metal, bronze and shaker grains. The sequencer holds a separate rhythm for each lane.",
  ],
  pages: [
    {
      title: "Build the strike",
      body: [
        "Bring the metallic bank down before tuning the bronze plate. Add stick for the first few milliseconds and bring the bank back until the hit reads through the drums. Use pedal CC 4 to move the clutch.",
      ],
      sections: [
        "Metallic Matrix",
        "Bronze Plate & Clutch",
        "Stick, Air & Filter",
        "Envelopes & Choke",
      ],
    },
    {
      title: "Place the shaker",
      body: [
        "Keep one lane straight as a reference. Nudge a single shaker stroke late before swinging the pattern. A ratchet splits the step into several hits.",
      ],
      sections: ["Granular Shaker", "Micro-Groove Sequencer", "Motion"],
    },
    {
      title: "Play over the loop",
      body: [
        "Channel 1 starts the loop. Member hits can choke one another without stopping sequenced notes. Both paths meet at the same room and output, so check their combined level.",
        MPE_PLAY,
        ON_RENDER,
      ],
      sections: ["Voicing & Kit Map", "Drive, Room & Output", "Setup"],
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
