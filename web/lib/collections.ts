import type {
  Product,
  ProductFamily,
  ProductSlug,
  ShelfId,
} from "./catalog.ts";
import {
  ARCHIVE,
  EXPERIMENTS,
  isProductSlug,
  PRODUCTS,
  PRODUCTS_BY_SLUG,
  RELEASED_PRODUCTS,
  SHELVES,
} from "./catalog.ts";
import { LISTED_GUIDE } from "./guide.ts";
import { PAID_PRODUCTS_LISTED } from "./listing.ts";

export type CollectionKind = "tier" | "family" | "shelf";

export type CollectionSlug =
  | "free"
  | "instruments"
  | "effects"
  | "midi"
  | Exclude<ShelfId, "midi">;

export interface CollectionDefinition {
  readonly description: string;
  readonly eyebrow: string;
  readonly intro: string;
  readonly kind: CollectionKind;
  readonly match: (product: Product) => boolean;
  readonly name: string;
  readonly shortLabel: string;
  readonly slug: CollectionSlug;
  readonly title: string;
  // What replaces this copy while the site lists only the free plug-ins.
  readonly whileFree?: Pick<
    CollectionDefinition,
    "description" | "intro" | "name" | "title"
  >;
}

export interface StockedCollection extends CollectionDefinition {
  readonly products: readonly Product[];
}

export const ALL_COLLECTIONS: readonly CollectionDefinition[] = [
  {
    description:
      "Download free, source-available VST3, Audio Unit, CLAP & standalone audio plugins for macOS, Windows & Linux — no account, no DRM, no trial limits.",
    eyebrow: "Free plugins",
    intro:
      "Every free plugin installs on macOS, Windows and Ubuntu Linux in VST3, Audio Unit, CLAP and standalone formats — public source code, zero accounts, zero DRM.",
    kind: "tier",
    match: (product) => product.tier === "free",
    name: "Free audio plugins",
    shortLabel: "Free",
    slug: "free",
    title: "Free VST3, AU & CLAP audio plugins",
  },
  {
    description:
      "Synthesizers, bass instruments, drum synths and samplers in VST3, Audio Unit, CLAP & standalone formats for macOS, Windows & Linux.",
    eyebrow: "Instruments",
    intro:
      "Playable synthesizers, bass instruments, synthesized drums and sample instruments with MPE support, native macOS/Windows/Linux builds and public source.",
    kind: "family",
    match: (product) => product.family === "instrument",
    name: "Instrument plugins",
    shortLabel: "Instruments",
    slug: "instruments",
    title: "Synthesizer & drum instrument plugins",
    whileFree: {
      description:
        "Kick Stencil: a free kick drum synthesizer with sidechain alignment in VST3, Audio Unit, CLAP & standalone for macOS, Windows & Linux.",
      intro:
        "A kick synthesizer that draws the hit as it sounds and lines it up with your bass — free, with public source and native macOS, Windows and Linux builds.",
      name: "Instrument plugins",
      title: "Free kick synth plugin (VST3, AU & CLAP)",
    },
  },
  {
    description:
      "Morphing filters, tape echo, reverb, break slicers, multiband shaping and mastering effects in VST3, AU, CLAP & standalone for macOS, Windows & Linux.",
    eyebrow: "Effects",
    intro:
      "Audio effects built around tactile visual controls — from Z-plane morphing filters and WDF tape echo to live break slicing, reverb and mastering tools.",
    kind: "family",
    match: (product) => product.family === "effect",
    name: "Effect plugins",
    shortLabel: "Effects",
    slug: "effects",
    title: "Audio effect plugins (VST3, AU & CLAP)",
    whileFree: {
      description:
        "Free morphing filter, tape echo and break slicer plugins in VST3, Audio Unit, CLAP & standalone for macOS, Windows & Linux.",
      intro:
        "Audio effects built around tactile visual controls: a Z-plane morphing filter, a physically modelled tape echo and a live break slicer.",
      name: "Effect plugins",
      title: "Free audio effect plugins",
    },
  },
  {
    description:
      "MIDI effect plugins for drum sequencing and audio-to-MIDI composition in VST3, Audio Unit, CLAP & standalone for macOS, Windows & Linux.",
    eyebrow: "MIDI",
    intro:
      "Sequencing and MIDI composition plugins that output clean MIDI to your DAW instruments and hardware — in Audio Unit, VST3, CLAP and standalone.",
    kind: "family",
    match: (product) => product.family === "midi",
    name: "Sequencing & MIDI plugins",
    shortLabel: "MIDI",
    slug: "midi",
    title: "MIDI sequencer & composer plugins",
    whileFree: {
      description:
        "Afterbar: free audio-to-MIDI transcription and composition in VST3, Audio Unit, CLAP & standalone for macOS, Windows & Linux.",
      intro:
        "Turn a recording into editable MIDI, then ask for the next part. The notes play your own instruments.",
      name: "MIDI plugins",
      title: "Free audio-to-MIDI composer plugin",
    },
  },
  {
    description:
      "Polyphonic, wavetable, granular, additive, spectral and physical-modeling synth plugins in VST3, Audio Unit, CLAP & standalone for macOS, Windows & Linux.",
    eyebrow: "Shelf · Instruments",
    intro:
      "Polyphonic synthesizers spanning virtual-analog, wavetable, FM, Voronoi granular, additive, spectral, wavefolding and physical-modeling engines with per-note MPE.",
    kind: "shelf",
    match: (product) => product.shelf === "synths",
    name: "Synthesizer plugins",
    shortLabel: "Synths",
    slug: "synths",
    title: "Synthesizer plugins (VST3, AU & CLAP)",
  },
  {
    description:
      "Source-available neurofunk, formant and Reese bass synthesizer plugins in VST3, Audio Unit, CLAP & standalone formats for macOS, Windows & Linux.",
    eyebrow: "Shelf · Instruments",
    intro:
      "Dedicated bass synthesizers engineered to hold a mono-safe sub underneath moving vocal formants, wide Reese layers and club-ready distortion.",
    kind: "shelf",
    match: (product) => product.shelf === "bass",
    name: "Bass synth plugins",
    shortLabel: "Bass",
    slug: "bass",
    title: "Neuro & Reese bass synth plugins",
  },
  {
    description:
      "Synthesized kick, snare, cymbal and sample-map drum plugins in VST3, Audio Unit, CLAP & standalone formats for macOS, Windows & Linux.",
    eyebrow: "Shelf · Instruments",
    intro:
      "Synthesized kicks, modal snares, bronze hi-hat/cymbal plates and local-folder sample-map drum kits built for transient precision and live MPE playability.",
    kind: "shelf",
    match: (product) => product.shelf === "drums",
    name: "Drum & percussion plugins",
    shortLabel: "Drums",
    slug: "drums",
    title: "Drum, kick & percussion synth plugins",
    whileFree: {
      description:
        "Kick Stencil: a free kick drum synthesizer with transient import and sidechain alignment in VST3, Audio Unit, CLAP & standalone for macOS, Windows & Linux.",
      intro:
        "Kicks synthesized from scratch, from tight 808s to club thump, and lined up against your sub.",
      name: "Kick drum plugins",
      title: "Free kick drum synth plugin",
    },
  },
  {
    description:
      "Morphing vowel Z-plane filters, dual modulation filters and chord resonators in VST3, Audio Unit, CLAP & standalone formats for macOS, Windows & Linux.",
    eyebrow: "Shelf · Effects",
    intro:
      "Filters and tuned resonators that turn static bass notes, drums or pads into talking vowels, animated dual-filter sweeps and ringing chords.",
    kind: "shelf",
    match: (product) => product.shelf === "filters",
    name: "Filter & resonator plugins",
    shortLabel: "Filters & resonators",
    slug: "filters",
    title: "Morphing filter & resonator plugins",
    whileFree: {
      description:
        "Pole Field: a free morphing filter that makes any sound talk, in VST3, Audio Unit, CLAP & standalone for macOS, Windows & Linux.",
      intro:
        "A 14-pole morphing filter that turns static bass notes, drums or pads into talking vowels and moving sweeps.",
      name: "Filter plugins",
      title: "Free morphing filter plugin",
    },
  },
  {
    description:
      "Physical tape echo, playable shimmer reverb and nonlinear space effect plugins in VST3, Audio Unit, CLAP & standalone formats for macOS, Windows & Linux.",
    eyebrow: "Shelf · Effects",
    intro:
      "Time and space effects grounded in physical models — WDF magnetic tape saturation, four-head dub echo, velvet shimmer reverb and spring-morphing space.",
    kind: "shelf",
    match: (product) => product.shelf === "space",
    name: "Reverb, echo & space plugins",
    shortLabel: "Reverb, echo & space",
    slug: "space",
    title: "Reverb, tape echo & space FX plugins",
    whileFree: {
      description:
        "Sendust: a free physically modelled tape echo and tape saturator in VST3, Audio Unit, CLAP & standalone for macOS, Windows & Linux.",
      intro:
        "A tape machine modelled from its magnetic head up: saturation, wow and flutter, and a four-head dub echo.",
      name: "Echo & space plugins",
      title: "Free tape echo plugin",
    },
  },
  {
    description:
      "Harmonic pitch-gliding echoes and multiband transient/tonal/noise shaping plugins in VST3, Audio Unit, CLAP & standalone for macOS, Windows & Linux.",
    eyebrow: "Shelf · Effects",
    intro:
      "Spectral and multiband processors for separating transient, tonal and noise layers or gliding chords and echoes cleanly into a chosen scale.",
    kind: "shelf",
    match: (product) => product.shelf === "spectral",
    name: "Spectral & multiband plugins",
    shortLabel: "Spectral & multiband",
    slug: "spectral",
    title: "Spectral & multiband FX plugins",
  },
  {
    description:
      "Mastering loudness chains, dispersive limiters and phase-locked track separation plugins in VST3, Audio Unit, CLAP & standalone for macOS, Windows & Linux.",
    eyebrow: "Shelf · Effects",
    intro:
      "Mix bus and mastering processors for phase-aligned sub carving, dispersive peak control, Bark masking clipping and transparent safety limiting.",
    kind: "shelf",
    match: (product) => product.shelf === "mix",
    name: "Loudness & mix plugins",
    shortLabel: "Loudness & mix",
    slug: "mix",
    title: "Mastering, limiter & mix FX plugins",
  },
  {
    description:
      "Live beat slicers and ballistic rhythm-to-pitch plugins for drum breaks, fills and club drops in VST3, AU, CLAP & standalone for macOS, Windows & Linux.",
    eyebrow: "Shelf · Effects",
    intro:
      "Rhythmic processors built for drum breaks, stutters, ratchets and tempo-locked fills — from live jungle break slicing to ballistic pitch-drop engines.",
    kind: "shelf",
    match: (product) => product.shelf === "breaks",
    name: "Break slicer & rhythm plugins",
    shortLabel: "Breaks & fills",
    slug: "breaks",
    title: "Break slicer & rhythm FX plugins",
    whileFree: {
      description:
        "Livecut Redux: a free live beat slicer for drum breaks, fills and drops in VST3, Audio Unit, CLAP & standalone for macOS, Windows & Linux.",
      intro:
        "Drop it on any drum loop to stutter, roll, ratchet and re-edit the break in time with your song.",
      name: "Break slicer plugins",
      title: "Free break slicer plugin",
    },
  },
];

// Guard at module load against any collection slug colliding with a product's slug,
// experiment slug or archived slug.
const RESERVED_SLUGS = new Set<string>([
  ...RELEASED_PRODUCTS.map(({ slug }) => slug),
  ...EXPERIMENTS.map(({ slug }) => slug),
  ...ARCHIVE.map(({ slug }) => slug),
]);
for (const collection of ALL_COLLECTIONS) {
  if (RESERVED_SLUGS.has(collection.slug)) {
    throw new Error(
      `Collection hub slug "${collection.slug}" collides with a product slug in studio.json`
    );
  }
}

// Mirror STOCKED_SHELVES ordering (newest in studio.json first) and expose only collections with
// at least one currently listed product so unstocked hubs return 404 while paid plugins are hidden.
export const STOCKED_COLLECTIONS: readonly StockedCollection[] =
  ALL_COLLECTIONS.map((collection) => ({
    ...collection,
    ...(PAID_PRODUCTS_LISTED ? undefined : collection.whileFree),
    products: PRODUCTS.filter(collection.match).toReversed(),
  })).filter(({ products }) => products.length > 0);

const STOCKED_BY_SLUG = new Map<string, StockedCollection>(
  STOCKED_COLLECTIONS.map((collection) => [collection.slug, collection])
);

const COLLECTION_BY_SLUG = new Map<string, CollectionDefinition>(
  ALL_COLLECTIONS.map((collection) => [collection.slug, collection])
);

export const collectionPath = (slug: CollectionSlug): string =>
  `/plugins/${slug}`;

export const resolveCollection = (
  slug: string
): StockedCollection | undefined => STOCKED_BY_SLUG.get(slug);

export const isCollectionStocked = (slug: CollectionSlug): boolean =>
  STOCKED_BY_SLUG.has(slug);

export const familyCollectionSlug = (family: ProductFamily): CollectionSlug => {
  if (family === "instrument") {
    return "instruments";
  }
  if (family === "effect") {
    return "effects";
  }
  return "midi";
};

export const shelfCollectionSlug = (shelf: ShelfId): CollectionSlug => shelf;

export const shelfLabelOf = (shelf: ShelfId): string =>
  SHELVES.find(({ id }) => id === shelf)?.label ??
  COLLECTION_BY_SLUG.get(shelf)?.shortLabel ??
  shelf;

export interface RelatedPlugin {
  readonly product: Product;
  readonly reason: string;
}

const familyLabel = (family: ProductFamily): string => {
  if (family === "instrument") {
    return "Instrument";
  }
  if (family === "effect") {
    return "Effect";
  }
  return "MIDI";
};

// Semantically related listed plug-ins for a product page:
// 1) sibling listed plug-ins on the same shelf, newest first;
// 2) complementary listed plug-ins sharing a LISTED_GUIDE workflow group;
// 3) same-family listed plug-ins, then remaining listed plug-ins so sparse catalogs still cross-link.
export const relatedProducts = (
  slug: ProductSlug,
  limit = 4
): RelatedPlugin[] => {
  if (!isProductSlug(slug)) {
    return [];
  }
  const current = PRODUCTS_BY_SLUG[slug];
  const shelfName = shelfLabelOf(current.shelf);
  const picked = new Set<ProductSlug>([slug]);
  const result: RelatedPlugin[] = [];
  const push = (candidate: Product, reason: string): void => {
    if (result.length >= limit || picked.has(candidate.slug)) {
      return;
    }
    picked.add(candidate.slug);
    result.push({ product: candidate, reason });
  };

  const newestFirst = PRODUCTS.toReversed();
  for (const candidate of newestFirst) {
    if (candidate.shelf === current.shelf) {
      push(candidate, shelfName);
    }
  }
  for (const group of LISTED_GUIDE) {
    if (!group.picks.some((entry) => entry.slug === slug)) {
      continue;
    }
    for (const entry of group.picks) {
      if (isProductSlug(entry.slug)) {
        push(PRODUCTS_BY_SLUG[entry.slug], group.title);
      }
    }
  }
  for (const candidate of newestFirst) {
    if (candidate.family === current.family) {
      push(candidate, familyLabel(candidate.family));
    }
  }
  for (const candidate of newestFirst) {
    push(
      candidate,
      candidate.tier === "free" ? "Free plugin" : shelfLabelOf(candidate.shelf)
    );
  }
  return result;
};
