import { isProductSlug } from "./catalog.ts";
import type { ProductSlug } from "./catalog.ts";
import { PAID_PRODUCTS_LISTED } from "./listing.ts";

export interface PickerEntry {
  readonly slug: ProductSlug;
  readonly why: string;
}

export interface PickerGroup {
  readonly id: string;
  readonly title: string;
  readonly summary: string;
  // What replaces the summary while the site lists only the free plug-ins.
  readonly summaryWhileFree?: string;
  readonly picks: readonly PickerEntry[];
}

// Plain-English starting points for newcomers choosing among the studio's plug-ins.
// web/tests/presets.test.ts verifies that every plug-in the site lists appears here.
export const PICKER_GUIDE: readonly PickerGroup[] = [
  {
    id: "bass",
    picks: [
      {
        slug: "afterbar",
        why: "Free experimental composer. Tap a rhythm and ask for three bass lines under a recording of your chords.",
      },
      {
        slug: "tract-form",
        why: "Heavy, moving neuro basslines with a rock-solid sub that translates cleanly on club systems.",
      },
      {
        slug: "subprint",
        why: "Wide, detuned Reese basses that layer and stack cleanly without smearing the low end.",
      },
      {
        slug: "hba-2x9",
        why: "Versatile polyphonic synth covering deep subs, acid lines, chords, leads and pads in one instrument.",
      },
    ],
    summary: "Weighty low end, moving Reese lines and polyphonic synth bass.",
    summaryWhileFree: "Bass lines written under your own chords.",
    title: "For bass",
  },
  {
    id: "drums",
    picks: [
      {
        slug: "hatflux",
        why: "Strike a virtual bronze plate and catch its ring with finger pressure.",
      },
      {
        slug: "kindred",
        why: "Find related sounds in your folders and turn them into a nine-pad kit.",
      },
      {
        slug: "kick-stencil",
        why: "Free kick synth from tight 808s to club thump, phase-aligned to sit cleanly with your bass.",
      },
      {
        slug: "strike-body",
        why: "Snares, claps, rims, toms and metallic hits synthesized from scratch with zero sample hunting.",
      },
      {
        slug: "cutline",
        why: "Eight-lane drum sequencer for programming breaks, fills and live beat variations.",
      },
      {
        slug: "livecut-redux",
        why: "Free beat slicer: drop it on any drum loop to stutter, roll, ratchet and re-edit breaks live.",
      },
      {
        slug: "kymogram",
        why: "Sampler that chops breaks, stabs and vocals across the keys through a gritty vintage converter and a morphing z-plane filter.",
      },
    ],
    summary:
      "Kick and snare design, pattern sequencing and live break slicing.",
    summaryWhileFree: "Kick design and live break slicing.",
    title: "For drums & rhythm",
  },
  {
    id: "chords",
    picks: [
      {
        slug: "torus-glide",
        why: "Endless rising or falling pitch illusions and smooth polyphonic chord bends.",
      },
      {
        slug: "hba-2x9",
        why: "Go-to polyphonic synth for stacked supersaws, lush pads, keys and stabs.",
      },
      {
        slug: "hba-g96",
        why: "Playable 2D Voronoi granular synth that turns any recording or soundscape into liquid pads, keys and clouds.",
      },
      {
        slug: "nitride",
        why: "Crystalline wavetable and thru-zero linear FM poly synth with ten nonlinear filters and Hadamard space for keys, pads, bells and modern bass.",
      },
      {
        slug: "hba-3x12",
        why: "Pull three bands of harmonics apart and hear them meet at the bar line.",
      },
      {
        slug: "isotidal",
        why: "Move the overtones of a chord while its fundamental stays centred.",
      },
      {
        slug: "varactor",
        why: "Run a repeating melody against a second loop of changing knob positions.",
      },
      {
        slug: "vitrelith",
        why: "Physical-modeling, VPM and formant-exciter poly synth coupling dispersive waveguides and 16-mode Chladni plates for elastic percussion, techno stabs, neuro bass, crystalline keys and bowed pads.",
      },
    ],
    summary:
      "Chord bends, endless pitch illusions, and polyphonic pads and keys.",
    title: "For chords & harmony",
  },
  {
    id: "sound-design",
    picks: [
      {
        slug: "pole-field",
        why: "Free morphing vowel and resonant filter for turning static audio into talking, twisting textures.",
      },
      {
        slug: "diptych",
        why: "Dual multi-mode filter in series, parallel, stereo or mid/side for sweeps, motion and tone shaping.",
      },
      {
        slug: "prism-vein",
        why: "Turns drums, noise or vocals into tuned chords, ringing combs and frozen harmonic drones.",
      },
      {
        slug: "resolvent",
        why: "Glides the notes inside a chord, a vocal or a mix into the harmony you choose, with echoes that resolve into it.",
      },
      {
        slug: "orbit-tension",
        why: "Four cross-coupled modulation, nonlinear resonance and space engines controlled live from a spring-morphing arena.",
      },
    ],
    summary:
      "Talking filters, harmonic resonators and spectral transformations.",
    summaryWhileFree: "A filter that morphs between vowels.",
    title: "For sound design & colour",
  },
  {
    id: "mixing",
    picks: [
      {
        slug: "backplane",
        why: "Splits any sound into transient, tonal and noise layers with drawable saturation and multiband control.",
      },
      {
        slug: "phase-weld",
        why: "Carves space automatically between competing tracks — kick vs bass, vocals vs synths — across a mix.",
      },
      {
        slug: "lumenverb",
        why: "Playable reverb for tight rooms, sweeping reverse swells and lush, sub-safe shimmer tails.",
      },
      {
        slug: "sendust",
        why: "Physical WDF magnetic tape saturator and 4-head dub echo with Mono Sub Anchor and Kronecker feedback.",
      },
      {
        slug: "peak-mantle",
        why: "Mastering and bus loudness chain combining dispersive peak reduction, phase-coherent OTT, Bark masking clipping and 4× safety limiting.",
      },
      {
        slug: "hitglide",
        why: "Closed-loop ballistic rhythm-to-pitch continuum that fuses live drum hits or internal percussion across 30 Hz into Beat-1-locked bass and synth drops.",
      },
    ],
    summary:
      "Multiband shaping, automatic track separation and playable reverb.",
    summaryWhileFree: "Tape saturation and dub echo.",
    title: "For mixing & space",
  },
];

// The guide as the home page shows it: only the plug-ins the site lists, and only the groups left
// with a pick.
export const LISTED_GUIDE: readonly PickerGroup[] = PICKER_GUIDE.map(
  (group) => ({
    ...group,
    summary:
      (PAID_PRODUCTS_LISTED ? undefined : group.summaryWhileFree) ??
      group.summary,
    picks: group.picks.filter(({ slug }) => isProductSlug(slug)),
  })
).filter(({ picks }) => picks.length > 0);
