import path from "node:path";

import audioManifest from "../app/audioManifest.json" with { type: "json" };
import type { ProductSlug } from "./catalog.ts";
import { FAMILIES, PRODUCTS, PRODUCTS_BY_SLUG, STUDIO } from "./catalog.ts";
import { spell } from "./install-notes.ts";
import { FOUNDER, INTRO_PRICE } from "./legal.ts";
import { PRODUCT_MEDIA } from "./media.ts";
import { PRODUCT_IMAGES } from "./product-images.ts";
import type { Release } from "./releases.ts";
import {
  ALL_FORMATS,
  formatNames,
  PLATFORM_NAMES,
  REQUIREMENTS,
  SYSTEM_NAMES,
} from "./requirements.ts";
import { formatPrice, PAID_SLUGS, PLUGIN_PRICE } from "./store.ts";

export interface PressShot {
  src: string;
  width: number;
  height: number;
  label: string;
  alt: string;
}

// The pictures a plug-in's own page shows, at full size: its demo's gallery, or the interface
// screenshot of a plug-in without a demo. A plug-in with neither has nothing to offer the press.
export const pressShots = (slug: ProductSlug): PressShot[] => {
  const gallery = PRODUCT_MEDIA[slug]?.gallery;
  if (gallery !== undefined && gallery.length > 0) {
    return gallery.map(({ alt, height, label, src, width }) => ({
      alt,
      height,
      label,
      src,
      width,
    }));
  }
  const image = PRODUCT_IMAGES[slug];
  return image === undefined
    ? []
    : [
        {
          alt: PRODUCTS_BY_SLUG[slug].alt,
          height: image.height,
          label: "Interface",
          src: image.src,
          width: image.width,
        },
      ];
};

// Each screenshot as a PNG for editors whose systems take no WebP: app/press/[slug]/[shot] converts
// the page's own picture on request, so the two never differ.
export const pngPath = (slug: ProductSlug, shot: PressShot): string =>
  `/press/${slug}/${path.posix.basename(shot.src, path.posix.extname(shot.src))}.png`;

export const shotForPng = (
  slug: ProductSlug,
  file: string
): PressShot | undefined =>
  pressShots(slug).find((shot) => pngPath(slug, shot).endsWith(`/${file}`));

export interface AudioDemo {
  title: string;
  src: string;
}

// factory/showcase/build_showcase.py writes the clips, and tests/contracts.test.ts holds them to
// its shape.
const DEMOS: Partial<Record<string, readonly AudioDemo[]>> = audioManifest;

export const audioDemos = (slug: ProductSlug): AudioDemo[] =>
  DEMOS[slug]?.map(({ src, title }) => ({ src, title })) ?? [];

// The kit's facts are as of its newest release: a date that moves only when something ships.
export const factsAsOf = (
  releases: readonly Pick<Release, "date">[]
): string | undefined =>
  releases
    .map(({ date }) => date)
    .filter((date) => date.length > 0)
    .toSorted()
    .at(-1);

const list = (items: readonly string[]): string =>
  new Intl.ListFormat("en-GB").format(items);

const formatsOn = (format: string): string[] =>
  REQUIREMENTS.filter(({ platform }) =>
    STUDIO.platforms[platform].formats.includes(format)
  ).map(({ platform }) => PLATFORM_NAMES[platform]);

// What every plug-in comes as: the formats every system builds, then each one only some do.
export const formatsLine = (): string => {
  const everywhere = ALL_FORMATS.filter(
    (format) => formatsOn(format).length === SYSTEM_NAMES.length
  );
  const parts =
    everywhere.length > 0
      ? [{ formats: everywhere, on: [...SYSTEM_NAMES] }]
      : [];
  for (const format of ALL_FORMATS) {
    if (!everywhere.includes(format)) {
      parts.push({ formats: [format], on: formatsOn(format) });
    }
  }
  return parts
    .map(
      ({ formats, on }) =>
        `${list(formats.map((format) => formatNames([format])))} on ${list(on)}`
    )
    .join("; ");
};

// The licence each plug-in's source is under, in studio.json's words, with the plug-ins under it.
export const licences = (): { licence: string; names: string[] }[] => {
  const byLicence = new Map<string, string[]>();
  for (const { license, name } of PRODUCTS) {
    byLicence.set(license, [...(byLicence.get(license) ?? []), name]);
  }
  return [...byLicence].map(([licence, names]) => ({ licence, names }));
};

// The person the press writes to and who answers for every release.
export { FOUNDER } from "./legal.ts";

// The FTC's own pages on disclosing a free product in a review (16 CFR Part 255).
export const FTC_ENDORSEMENT_GUIDES =
  "https://www.ftc.gov/business-guidance/resources/ftcs-endorsement-guides";
export const FTC_INFLUENCERS =
  "https://www.ftc.gov/business-guidance/resources/disclosures-101-social-media-influencers";

const LICENCE_NAMES: Record<string, string> = {
  "AGPL-3.0-or-later": "the GNU AGPL (version 3 or later)",
  "GPL-3.0-or-later": "the GNU GPL (version 3 or later)",
  "PolyForm-Noncommercial-1.0.0": "the PolyForm Noncommercial License 1.0.0",
};

// Which plug-ins each licence covers, as a sentence: the largest group as "the other N".
export const licenceSentence = (): string => {
  const groups = licences().toSorted((a, b) => a.names.length - b.names.length);
  return list(
    groups.map(({ licence, names }, index) => {
      const who =
        index === groups.length - 1 && index > 0
          ? `the other ${names.length}`
          : list(names);
      return `${who} under ${LICENCE_NAMES[licence] ?? licence}`;
    })
  );
};

const count = (n: number, one: string, many: string): string =>
  `${spell(n)} ${n === 1 ? one : many}`;

// The press kit's paragraph on the studio, AI and public source first, every number from the catalogue.
export const studioDescription = (): string[] => {
  const free = PRODUCTS.filter((product) => product.tier === "free");
  const families = FAMILIES.map(({ id }) =>
    PRODUCTS.filter((product) => product.family === id)
  );
  const [instruments = [], effects = [], midi = []] = families;
  return [
    `${STUDIO.publisher}’s plugins are written with AI coding agents, then measured, listened to and tested by people. Their full source is public: ${licenceSentence()}.`,
    `The studio makes ${count(PRODUCTS.length, "plugin", "plugins")} for ${list(SYSTEM_NAMES)}: ${list([count(instruments.length, "instrument", "instruments"), count(effects.length, "effect", "effects"), count(midi.length, "MIDI plugin", "MIDI plugins")])}, made for bass music, breaks and sound design.`,
    PAID_SLUGS.length > 0
      ? `${list(free.map(({ name }) => name))} are free. The others are ${formatPrice(PLUGIN_PRICE)} each, and ${INTRO_PRICE}`
      : `All of them are free: ${list(free.map(({ name }) => name))}.`,
    `${FOUNDER}, a software engineer who used to produce electronic music as Human Being, founded the studio and is responsible for every release.`,
  ];
};
