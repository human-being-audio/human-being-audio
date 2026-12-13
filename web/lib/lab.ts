import type { ProductMediaEntry } from "./media.ts";

export const LAB_NOTES: Readonly<Record<string, string>> = {
  afterbar:
    "Transcribe audio into editable MIDI with a large language model. Type a brief, try three bass lines over the same recording and keep your favourite bars.",
};

const base = "/media/afterbar/afterbar-demo";
const shots = [
  [
    "Start with a phrase",
    "Choose audio, MIDI or a file, then set the number of bars to record.",
  ],
  [
    "Live capture",
    "The stereo waveform fills the four-bar recording in time with the host.",
  ],
  [
    "Identify parts",
    "Afterbar suggests a chord part and a drum kit from one stereo recording.",
  ],
  [
    "One key bass",
    "The Lift bass take follows the stereo piano above the typed brief.",
  ],
  [
    "Pick bars",
    "Two bars of Close lead into one bar of Lift and one of Twist.",
  ],
  ["Sound map", "Four quiet sixteenths in the last bar of the drum recording."],
  [
    "Kit map",
    "The drum notes mapped to their destinations in Addictive Drums 2.",
  ],
  [
    "Night Relay",
    "Electric piano, bass, break and lead playing together with the edited bass take selected.",
  ],
] as const;

export const LAB_MEDIA: Readonly<Record<string, ProductMediaEntry>> = {
  afterbar: {
    video: {
      title: "Afterbar · Product Sessions",
      badge: "Watch Afterbar",
      seconds: 58,
      width: 1920,
      height: 1080,
      poster: `${base}-poster.webp`,
      posterAlt:
        "Afterbar with the four-part arrangement beside the words Audio to MIDI and Write a brief.",
      captions: `${base}.vtt`,
      editorHost: "Ableton Live 12",
      sources: [
        { src: `${base}.webm`, type: 'video/webm; codecs="vp9, opus"' },
        {
          src: `${base}.mp4`,
          type: 'video/mp4; codecs="avc1.640029, mp4a.40.2"',
        },
      ],
      caption:
        "Hear a synth phrase become MIDI, then watch a one-key bass rhythm take its pitches from a stereo piano. Recorded in Afterbar and Ableton Live 12. Model wait times cut.",
    },
    gallery: shots.map(([label, alt], index) => {
      const small = index === 1 || index === 7;
      return {
        label,
        alt,
        src: `/media/afterbar/gallery/${String(index + 1).padStart(2, "0")}.webp`,
        width: small ? 1788 : 2384,
        height: small ? 1230 : 1640,
      };
    }),
  },
};
