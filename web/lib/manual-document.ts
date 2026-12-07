import type { ProductSlug } from "./catalog.ts";
import { PRODUCTS_BY_SLUG, STUDIO } from "./catalog.ts";
import type { InlineLink, Paragraph } from "./inline.ts";
import type { InstallNote } from "./install-notes.ts";
import { installNotes } from "./install-notes.ts";
import {
  anchor,
  describe,
  manualPath,
  MANUALS,
  PARAMETER_REFERENCES,
  rangeText,
  referenceSections,
} from "./manuals.ts";
import type { KitSection } from "./manuals/kit.ts";
import { kitSections, quickStartFor } from "./manuals/kit.ts";
import { REQUIREMENTS } from "./requirements.ts";
import { pluginPath } from "./structured-data.ts";

// A plug-in's manual as one document holding every word of it. The website's page renders it
// (app/plugins/[slug]/manual) and so does the copy every installer carries in place of a read-me
// (lib/manual-html.ts, written at release by scripts/manual.ts), so the two say the same.

export interface ManualPage {
  id: string;
  title: string;
  body: readonly string[];
  references: readonly InlineLink[];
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
  // An installer's copy: which version it came with, and where the newest copy is.
  edition: Paragraph | undefined;
  intro: readonly string[];
  learn: InlineLink | undefined;
  note: string | undefined;
  contents: readonly InlineLink[];
  quickStart: { id: string; title: string; steps: readonly string[] };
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
    columns: readonly string[];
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
}

const INSTALLED_NOTES = new Set<InstallNote["id"]>([
  "macos",
  "windows",
  "linux",
]);

// `version` makes the copy an installer carries.
export const manualDocument = (
  slug: ProductSlug,
  version?: string
): ManualDocument => {
  const product = PRODUCTS_BY_SLUG[slug];
  const { name } = product;
  const manual = MANUALS[slug];
  const shared = kitSections(product);
  const home = STUDIO.website.replace(/^https?:\/\//u, "");
  const source =
    version === undefined
      ? `${STUDIO.repository}/tree/main/products/${slug}`
      : `${STUDIO.repository}/tree/${slug}/v${version}/products/${slug}`;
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
  const reference = {
    columns: [
      "Parameter",
      "Range",
      "Default",
      ...(manual === undefined ? [] : ["What it does"]),
    ],
    described: manual !== undefined,
    id: "reference",
    intro: `Every parameter ${name} offers your host, in the order the host lists them, grouped by the page that shows it. Ranges and defaults read as the plug-in writes them. This list is generated from the plug-in’s parameter table, and a test fails if they differ.`,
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
        description: describe(manual, parameter.id),
        id: `param-${parameter.id}`,
        name: parameter.name,
        range: rangeText(parameter),
      })),
    })),
    title: "Parameter reference",
  };
  const install = {
    closing: [
      [
        "Every installer also puts this manual and the licence, LICENSE, in ",
        { code: `/Library/Application Support/${STUDIO.publisher}/${name}` },
        " on macOS and ",
        { code: `Program Files\\${STUDIO.publisher}\\${name}` },
        ` on Windows, and the Ubuntu archive has them in its ${name} folder.`,
      ],
      [
        `${name} is free software under ${product.license}. Its source is at `,
        { href: source, text: source.replace(/^https:\/\//u, "") },
        ".",
      ],
      [
        "The installers for every system, with their checksums, are on ",
        { href: `${pluginPath(slug)}#get`, text: `${name}’s page` },
        ".",
      ],
    ],
    id: "install",
    notes: installNotes(product).filter(({ id }) => INSTALLED_NOTES.has(id)),
    requirements: REQUIREMENTS.map(({ system, details }) => ({
      details,
      system,
    })),
    requirementsTitle: "System requirements",
    title: "Install",
  };
  return {
    contents: [
      quickStart,
      ...(pages === undefined ? [] : [pages]),
      ...shared,
      reference,
      install,
    ].map(({ id, title }) => ({ href: `#${id}`, text: title })),
    crumbs: [
      { href: "/#plugins", text: "Plugins" },
      { href: pluginPath(slug), text: name },
    ],
    description: `How to play ${name}: a quick start, every page of the editor, presets, macros, modulation, undo and A/B, and every parameter with its range and default.`,
    edition:
      version === undefined
        ? undefined
        : [
            `This copy came with ${name} ${version}. The newest is at `,
            {
              href: `${STUDIO.website}${manualPath(slug)}`,
              text: `${home}${manualPath(slug)}`,
            },
            ".",
          ],
    here: "Manual",
    hue: product.hue,
    install,
    intro: manual?.intro ?? [product.tagline],
    learn:
      product.learnHref === undefined
        ? undefined
        : { href: product.learnHref, text: "Interactive DSP Field Guide →" },
    name,
    note:
      manual === undefined
        ? `The guide to ${name}’s own pages is still being written. The quick start, the studio’s shared controls and the parameter reference below are complete, and the reference is generated from the plug-in’s code.`
        : undefined,
    pages,
    quickStart,
    reference,
    shared,
    slug,
    title: `${name} manual`,
  };
};
