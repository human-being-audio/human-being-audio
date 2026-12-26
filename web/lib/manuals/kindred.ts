import type { ProductManual } from "../manuals.ts";

const manual: ProductManual = {
  intro: [
    "Kindred builds nine playable pads from your sample folders. Each factory kit is a recipe. The recordings come from you, so two players can start from the same kit and hear different drums.",
  ],
  quickStart: [
    "Choose a folder with a few drum hits and wait for the map to populate. Pin a sound to hear its eight nearest neighbours.",
    "Load Dusty Bap. Play 36 for kick, 38 for snare and 42 and 46 for the two hats. Drag a file onto an unlocked pad to replace it.",
    "Lock the kick before changing kits. Save the kit and keep the source files with your project.",
  ],
  examples: [
    {
      title: "Cut a bass answer into a break",
      preset: "Pressure Breaks",
      setup:
        "At 172 BPM load a bass note on Flex 1 and a short break on Flex 2. Leave space after the second snare.",
      steps: [
        "Trim the snare start until the attack speaks on the grid. Leave room on the kick fader for the bass.",
        "Enable MPE on Sample and in Live. Play 37 into the gap, bend it down, then play 40 on another channel and slide to change the grain length.",
        "Repeat with a straight bass note. Move its tuning until it lands with the kick.",
      ],
      listen:
        "The roll should change length without pitching the snare. If the low end swells on the next downbeat, shorten the bass.",
      controls: ["pad7Tune", "pad1Level", "pad2Start"],
    },
    {
      title: "Stretch a chord over the hats",
      preset: "Glass Current",
      setup: "Put a sustained tone, a piano and a harp on Flex 1, 2 and 3.",
      steps: [
        "Hold 37 and 40 on separate fingers. Scrub the sustained sound while sliding the piano in the other direction.",
        "Play 41 just before beat four and lift quickly. Listen again with a slow lift.",
        "Tune the piano into the chord and shorten its release until the harp is clear.",
      ],
      listen:
        "Solo the piano, then restore all three pads. Its pitch should stay steady while the sustained sound moves.",
      controls: ["pad7Engine", "pad8Tune", "pad8Release"],
    },
  ],
  layout: [
    "The map compares sounds. Select a pad to edit its sample and playback engine. Pattern supplies a groove while you audition changes.",
  ],
  pages: [
    {
      title: "Choose the source",
      body: [
        "A clip dragged from Live can point to the entire original recording. Save the Set, select the edited region in Arrangement and consolidate it before dragging to preserve the trim. A saved kit remembers its files. Missing audio leaves a silent pad.",
      ],
      sections: ["Kick", "Snare", "Clap", "Closed hat", "Open hat", "Tom"],
    },
    {
      title: "Play the Flex pads",
      body: [
        "The MPE switch beside Load sample applies to the kit. Channels 2–16 carry individual pads with a default bend range of ±48 semitones. Channel 1 affects the whole kit. A new strike takes over the same pad, so spread overlapping notes across pads.",
      ],
      sections: ["Flex 1", "Flex 2", "Flex 3"],
    },
    {
      title: "Print the part",
      body: [
        "Use the pattern for auditioning. Play the part from MIDI for an offline bounce, which skips the pattern and pad previews. Check the loudest overlap before export. The pad sum has no limiter.",
        "The beat you drag out as MIDI or WAV holds what plays: muted pads, and pads left out by a solo, are not in it, and its steps fall where Swing puts them.",
        "Output on a pad's Sample tab sends that pad to Main or to one of nine more stereo outputs, so you can mix it on its own channel in your DAW. A pad whose output is switched off in the DAW plays on Main, and so does every pad in the standalone app. Exported WAVs are always mixed through Main.",
      ],
      sections: ["Pattern", "Kit", "Output"],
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
