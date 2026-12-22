import type { Product, ProductSlug } from "./catalog.ts";
import { isComposer, PRODUCTS_BY_SLUG, STUDIO } from "./catalog.ts";
import {
  collectionPath,
  isCollectionStocked,
  shelfCollectionSlug,
  shelfLabelOf,
} from "./collections.ts";
import type { InlineLink, Paragraph } from "./inline.ts";
import type { InstallNote } from "./install-notes.ts";
import { installNotes } from "./install-notes.ts";
import { COPYRIGHT, STEINBERG_TRADEMARKS } from "./legal.ts";
import {
  anchor,
  describe,
  manualPath,
  MANUALS,
  PARAMETER_REFERENCES,
  rangeText,
  referenceSections,
} from "./manuals.ts";
import type { TrackExample } from "./manuals.ts";
import type { KitSection } from "./manuals/kit.ts";
import { kitSections, quickStartFor } from "./manuals/kit.ts";
import { FACTORY_PRESETS } from "./presets.ts";
import { requirementsFor } from "./requirements.ts";
import { pluginPath } from "./structured-data.ts";

// A plug-in's manual as one document holding every word of it. The website's page renders it
// (app/plugins/[slug]/manual) and so does the copy every installer carries, so a player has it offline
// (lib/manual-html.ts, written at release by scripts/manual.ts); one document keeps the two saying the same.

// An installer's copy, for the version that installer holds. `newest` marks a copy written from newer sources
// than that version's, as a bundle writes for a release made before installers carried the manual: such a
// copy must not claim to be that version's manual.
export interface PackagedCopy {
  version: string;
  newest: boolean;
}

export interface ManualPage {
  id: string;
  title: string;
  body: readonly string[];
  references: readonly InlineLink[];
}

interface ManualExample extends Omit<TrackExample, "controls"> {
  preset: string;
  id: string;
  controls: readonly InlineLink[];
}

export interface ManualParameter {
  id: string;
  name: string;
  automatable: boolean;
  range: string;
  default: string;
  description: string | undefined;
}

export interface ManualReferenceSection {
  id: string;
  name: string;
  count: string;
  caption: string;
  parameters: readonly ManualParameter[];
}

export interface ManualRequirement {
  system: string;
  details: readonly string[];
}

export interface ManualDocument {
  slug: ProductSlug;
  name: string;
  hue: number;
  title: string;
  description: string;
  crumbs: readonly InlineLink[];
  here: string;
  // Only in an installer's copy: its window title, the version it came with and where the newest copy is,
  // and where the installers put it.
  packaged:
    | { title: string; edition: Paragraph; installed: Paragraph }
    | undefined;
  intro: readonly string[];
  learn: InlineLink | undefined;
  note: string | undefined;
  contents: readonly InlineLink[];
  quickStart: { id: string; title: string; steps: readonly string[] };
  examples:
    | {
        id: string;
        title: string;
        listen: string;
        controls: string;
        tracks: readonly ManualExample[];
      }
    | undefined;
  pages:
    | {
        id: string;
        title: string;
        layout: readonly string[];
        pages: readonly ManualPage[];
      }
    | undefined;
  shared: readonly KitSection[];
  reference: {
    id: string;
    title: string;
    intro: string;
    columns: readonly [string, string, string, ...string[]];
    // Whether the product's manual describes its parameters, which adds the last column.
    described: boolean;
    noAutomation: { text: string; title: string };
    sections: readonly ManualReferenceSection[];
  };
  install: {
    id: string;
    title: string;
    requirementsTitle: string;
    requirements: readonly ManualRequirement[];
    notes: readonly InstallNote[];
    closing: readonly Paragraph[];
  };
  credits:
    | { id: string; title: string; body: readonly Paragraph[] }
    | undefined;
}

const INSTALLED_NOTES = new Set<InstallNote["id"]>([
  "macos",
  "windows",
  "linux",
]);

const packagedParts = (
  name: string,
  slug: ProductSlug,
  { newest, version }: PackagedCopy
): NonNullable<ManualDocument["packaged"]> => {
  const home = STUDIO.website.replace(/^https?:\/\//u, "");
  const latest = {
    href: `${STUDIO.website}${manualPath(slug)}`,
    text: `${home}${manualPath(slug)}`,
  };
  return {
    edition: newest
      ? [
          `This copy describes ${name} as it stood when this installer was built, so it may differ from ${name} ${version}, the version the installer holds. The newest is at `,
          latest,
          ".",
        ]
      : [
          `This copy came with ${name} ${version}. The newest is at `,
          latest,
          ".",
        ],
    installed: [
      "Each installer puts this manual, the licence, LICENSE, and the licences of the software it is built on, THIRD-PARTY-NOTICES.txt, in ",
      { code: `/Library/Application Support/${STUDIO.publisher}/${name}` },
      " on macOS and ",
      { code: `Program Files\\${STUDIO.publisher}\\${name}` },
      ` on Windows, and the Ubuntu archive has them in its ${name} folder.`,
    ],
    title: newest
      ? `${name} manual · ${STUDIO.publisher}`
      : `${name} ${version} manual · ${STUDIO.publisher}`,
  };
};

const startingPoint = (slug: ProductSlug, example: TrackExample): string => {
  if ("start" in example) {
    return `Starting point · ${example.start}`;
  }
  const bank = FACTORY_PRESETS[slug].categories.find(({ presets }) =>
    presets.includes(example.preset)
  );
  if (!bank) {
    throw new Error(`Unknown ${slug} factory preset "${example.preset}"`);
  }
  const path =
    bank.category === example.preset
      ? example.preset
      : `${bank.category} / ${example.preset}`;
  return `Factory preset · ${path}`;
};

const trackExample = (
  slug: ProductSlug,
  example: TrackExample
): ManualExample => {
  const controls = example.controls.map((id) => {
    const parameter = PARAMETER_REFERENCES[slug].parameters.find(
      (item) => item.id === id
    );
    if (!parameter) {
      throw new Error(`Unknown ${slug} control "${id}"`);
    }
    return { href: `#param-${id}`, text: parameter.name };
  });
  return {
    ...example,
    controls,
    id: `track-${anchor(example.title)}`,
    preset: startingPoint(slug, example),
  };
};

const licenseLine = (name: string, license: string): string =>
  license.startsWith("GPL-")
    ? `${name} is free software under ${license}. Its source is at `
    : `${name} is source-available under ${license}; official builds also cover commercial audio production under the terms of sale. Its source is at `;

const manualDescription = (
  slug: ProductSlug,
  name: string,
  kind: string,
  exampleCount: number
): string => {
  const kindLower = /^[A-Z][a-z]/u.test(kind)
    ? `${kind[0].toLowerCase()}${kind.slice(1)}`
    : kind;
  const paramCount = PARAMETER_REFERENCES[slug].parameters.length;
  const candidates = isComposer(slug)
    ? [
        `${name} manual (${kindLower}): quick start, audio-to-MIDI workflow, arrangement pages, install notes and system requirements.`,
        `${name} manual: quick start, audio-to-MIDI workflow, arrangement pages, install notes and system requirements.`,
      ]
    : [
        `${name} (${kindLower}) manual: ${exampleCount > 0 ? `${exampleCount} track examples, ` : ""}editor page guides, ${paramCount} parameter ranges and defaults, and install notes.`,
        `${name} manual (${kindLower}): track examples, editor pages, ${paramCount} parameter ranges and defaults, and install notes.`,
        `${name} manual: track examples, editor pages, ${paramCount} parameter ranges and defaults, and install notes.`,
      ];
  return (
    candidates.find((candidate) => candidate.length <= 160) ??
    candidates.at(-1) ??
    `${name} manual.`
  );
};

const buildReferenceSection = (
  slug: ProductSlug,
  name: string,
  manual: (typeof MANUALS)[ProductSlug]
): ManualDocument["reference"] => ({
  columns: [
    "Parameter",
    "Range",
    "Default",
    ...(manual === undefined ? [] : ["What it does"]),
  ],
  described: manual !== undefined,
  id: "reference",
  intro: isComposer(slug)
    ? "Your host can automate the preview level. Notes, parts and take selections live in the project."
    : `Every parameter ${name} offers your host, in the order the host lists them, grouped by the page that shows it. Ranges and defaults read as the plug-in writes them. This list is generated from the plug-in’s parameter table, and a test fails if they differ.`,
  noAutomation: {
    text: "no automation",
    title: "Not offered to host automation",
  },
  sections: referenceSections(PARAMETER_REFERENCES[slug]).map((section) => ({
    caption: `${name} parameters on ${section.name}`,
    count: `${section.parameters.length} ${section.parameters.length === 1 ? "parameter" : "parameters"}`,
    id: `ref-${anchor(section.name)}`,
    name: section.name,
    parameters: section.parameters.map((parameter) => ({
      automatable: parameter.automatable,
      default: parameter.default,
      description: describe(manual, parameter),
      id: `param-${parameter.id}`,
      name: parameter.name,
      range: rangeText(parameter),
    })),
  })),
  title: "Parameter reference",
});

const manualClosingParagraph = (product: Product): Paragraph => {
  const shelfSlug = shelfCollectionSlug(product.shelf);
  return [
    "The installers for every system, with their checksums, are on ",
    { href: `${pluginPath(product.slug)}#get`, text: `${product.name}’s page` },
    ". Need install or DAW troubleshooting? See ",
    {
      href: "/support#troubleshooting",
      text: "Support & troubleshooting",
    },
    ...(isCollectionStocked(shelfSlug)
      ? [
          ", or browse ",
          {
            href: collectionPath(shelfSlug),
            text: shelfLabelOf(product.shelf),
          },
        ]
      : []),
    ...(product.tier === "free"
      ? [", ", { href: "/plugins/free", text: "free plugins" }]
      : []),
    " and ",
    { href: "/plugins", text: "all plugins" },
    ".",
  ];
};

// `copy` makes the copy an installer carries.
export const manualDocument = (
  slug: ProductSlug,
  copy?: PackagedCopy
): ManualDocument => {
  const product = PRODUCTS_BY_SLUG[slug];
  const { name } = product;
  const manual = MANUALS[slug];
  const shared = kitSections(product);
  // An installer's copy links the source of the version it installs, which its release tagged.
  const source =
    copy === undefined
      ? `${STUDIO.repository}/tree/main/products/${slug}`
      : `${STUDIO.repository}/tree/${slug}/v${copy.version}/products/${slug}`;
  const pages =
    manual === undefined
      ? undefined
      : {
          id: "pages",
          layout: manual.layout,
          pages: manual.pages.map((page) => ({
            body: page.body,
            id: `page-${anchor(page.title)}`,
            references: (page.sections ?? []).map((section) => ({
              href: `#ref-${anchor(section)}`,
              text: `${section} parameters ↓`,
            })),
            title: page.title,
          })),
          title: "The pages",
        };
  const quickStart = {
    id: "quick-start",
    steps: manual?.quickStart ?? quickStartFor(product),
    title: "Quick start",
  };
  const examples =
    manual === undefined
      ? undefined
      : {
          controls: "Control reference",
          id: "examples",
          listen: "Mix check",
          title: "Track examples",
          tracks: manual.examples.map((example) => trackExample(slug, example)),
        };
  const reference = buildReferenceSection(slug, name, manual);
  const install = {
    closing: [
      [
        licenseLine(name, product.license),
        { href: source, text: source.replace(/^https:\/\//u, "") },
        ".",
      ],
      [
        `Copyright ${COPYRIGHT}${manual?.credits === undefined ? "" : " and the authors its credits name"}. ${STEINBERG_TRADEMARKS.VST}`,
      ],
      manualClosingParagraph(product),
    ],
    id: "install",
    notes: installNotes(product).filter(({ id }) => INSTALLED_NOTES.has(id)),
    requirements: requirementsFor(product).map(({ system, details }) => ({
      details,
      system,
    })),
    requirementsTitle: "System requirements",
    title: "Install",
  };
  const credits =
    manual?.credits === undefined
      ? undefined
      : { body: manual.credits, id: "credits", title: "Credits" };
  const description = manualDescription(
    slug,
    name,
    product.kind,
    examples?.tracks.length ?? 0
  );
  return {
    contents: [
      quickStart,
      ...(examples === undefined ? [] : [examples]),
      ...(pages === undefined ? [] : [pages]),
      ...shared,
      reference,
      install,
      ...(credits === undefined ? [] : [credits]),
    ].map(({ id, title }) => ({ href: `#${id}`, text: title })),
    credits,
    crumbs: [
      { href: "/plugins", text: "Plugins" },
      { href: pluginPath(slug), text: name },
    ],
    description,
    examples,
    here: "Manual",
    hue: product.hue,
    install,
    intro: manual?.intro ?? [product.tagline],
    learn:
      product.learnHref === undefined
        ? undefined
        : { href: product.learnHref, text: "Interactive field guide →" },
    name,
    note:
      manual === undefined
        ? `The guide to ${name}’s own pages is still being written. The quick start, the studio’s shared controls and the parameter reference below are complete, and the reference is generated from the plug-in’s code.`
        : undefined,
    packaged: copy === undefined ? undefined : packagedParts(name, slug, copy),
    pages,
    quickStart,
    reference,
    shared,
    slug,
    title: `${name} manual`,
  };
};
