import afterbar from "../../products/afterbar/docs/parameters.json" with { type: "json" };
import backplane from "../../products/backplane/docs/parameters.json" with { type: "json" };
import cutline from "../../products/cutline/docs/parameters.json" with { type: "json" };
import diptych from "../../products/diptych/docs/parameters.json" with { type: "json" };
import hatflux from "../../products/hatflux/docs/parameters.json" with { type: "json" };
import hba2x9 from "../../products/hba-2x9/docs/parameters.json" with { type: "json" };
import hba3x12 from "../../products/hba-3x12/docs/parameters.json" with { type: "json" };
import hbaG96 from "../../products/hba-g96/docs/parameters.json" with { type: "json" };
import hitglide from "../../products/hitglide/docs/parameters.json" with { type: "json" };
import isotidal from "../../products/isotidal/docs/parameters.json" with { type: "json" };
import kickStencil from "../../products/kick-stencil/docs/parameters.json" with { type: "json" };
import kindred from "../../products/kindred/docs/parameters.json" with { type: "json" };
import livecutRedux from "../../products/livecut-redux/docs/parameters.json" with { type: "json" };
import lumenverb from "../../products/lumenverb/docs/parameters.json" with { type: "json" };
import nitride from "../../products/nitride/docs/parameters.json" with { type: "json" };
import orbitTension from "../../products/orbit-tension/docs/parameters.json" with { type: "json" };
import peakMantle from "../../products/peak-mantle/docs/parameters.json" with { type: "json" };
import phaseWeld from "../../products/phase-weld/docs/parameters.json" with { type: "json" };
import poleField from "../../products/pole-field/docs/parameters.json" with { type: "json" };
import prismVein from "../../products/prism-vein/docs/parameters.json" with { type: "json" };
import resolvent from "../../products/resolvent/docs/parameters.json" with { type: "json" };
import sendust from "../../products/sendust/docs/parameters.json" with { type: "json" };
import strikeBody from "../../products/strike-body/docs/parameters.json" with { type: "json" };
import subprint from "../../products/subprint/docs/parameters.json" with { type: "json" };
import torusGlide from "../../products/torus-glide/docs/parameters.json" with { type: "json" };
import tractForm from "../../products/tract-form/docs/parameters.json" with { type: "json" };
import varactor from "../../products/varactor/docs/parameters.json" with { type: "json" };
import kymogram from "../../products/kymogram/docs/parameters.json" with { type: "json" };
import vitrelith from "../../products/vitrelith/docs/parameters.json" with { type: "json" };
import type { ProductSlug } from "./catalog.ts";
import type { Paragraph } from "./inline.ts";
import afterbarManual from "./manuals/afterbar.ts";
import backplaneManual from "./manuals/backplane.ts";
import cutlineManual from "./manuals/cutline.ts";
import diptychManual from "./manuals/diptych.ts";
import hatfluxManual from "./manuals/hatflux.ts";
import hba2x9Manual from "./manuals/hba-2x9.ts";
import hba3x12Manual from "./manuals/hba-3x12.ts";
import hbaG96Manual from "./manuals/hba-g96.ts";
import hitglideManual from "./manuals/hitglide.ts";
import isotidalManual from "./manuals/isotidal.ts";
import kickStencilManual from "./manuals/kick-stencil.ts";
import kindredManual from "./manuals/kindred.ts";
import livecutReduxManual from "./manuals/livecut-redux.ts";
import lumenverbManual from "./manuals/lumenverb.ts";
import nitrideManual from "./manuals/nitride.ts";
import orbitTensionManual from "./manuals/orbit-tension.ts";
import peakMantleManual from "./manuals/peak-mantle.ts";
import phaseWeldManual from "./manuals/phase-weld.ts";
import poleFieldManual from "./manuals/pole-field.ts";
import prismVeinManual from "./manuals/prism-vein.ts";
import resolventManual from "./manuals/resolvent.ts";
import sendustManual from "./manuals/sendust.ts";
import strikeBodyManual from "./manuals/strike-body.ts";
import subprintManual from "./manuals/subprint.ts";
import torusGlideManual from "./manuals/torus-glide.ts";
import tractFormManual from "./manuals/tract-form.ts";
import varactorManual from "./manuals/varactor.ts";
import kymogramManual from "./manuals/kymogram.ts";
import vitrelithManual from "./manuals/vitrelith.ts";
import { pluginPath } from "./structured-data.ts";

export interface ContinuousParameter {
  id: string;
  name: string;
  section: string;
  kind: "continuous";
  min: string;
  max: string;
  default: string;
  automatable: boolean;
  // The plug-in's own sentence for it, from its parameter table: the editor's hover text.
  description?: string;
}

export interface ChoiceParameter {
  id: string;
  name: string;
  section: string;
  kind: "choice" | "toggle";
  choices: readonly string[];
  default: string;
  automatable: boolean;
  description?: string;
}

export type ParameterSpec = ContinuousParameter | ChoiceParameter;

export interface ParameterReference {
  product: string;
  parameters: readonly ParameterSpec[];
}

export interface ManualPageSection {
  title: string;
  body: readonly string[];
  sections?: readonly string[];
}

export type TrackExample = ({ preset: string } | { start: string }) & {
  title: string;
  setup: string;
  steps: readonly string[];
  listen: string;
  controls: readonly string[];
};

export interface ProductManual {
  intro: readonly string[];
  quickStart: readonly string[];
  examples: readonly TrackExample[];
  layout: readonly string[];
  pages: readonly ManualPageSection[];
  // What the manual says of a parameter (or a numbered family) beyond the plug-in's own sentence in its
  // parameter table; for a parameter the table does not describe yet, all of it.
  parameters: Record<string, string>;
  // Who and what the plug-in is built from and under which licences. Installers carry the manual, not the
  // product's README, so these are how the people who run it learn them.
  credits?: readonly Paragraph[];
}

export interface ReferenceSectionGroup {
  name: string;
  parameters: ParameterSpec[];
}

interface RawParameterSpec {
  id: string;
  name: string;
  section: string;
  kind: string;
  unit?: string;
  min?: string;
  max?: string;
  choices?: readonly string[];
  default: string;
  automatable: boolean;
  description?: string;
}

interface RawParameterReference {
  product: string;
  parameters: readonly RawParameterSpec[];
}

const normalizeParameter = (raw: RawParameterSpec): ParameterSpec => {
  const described =
    raw.description === undefined ? {} : { description: raw.description };
  if (raw.kind === "continuous") {
    return {
      automatable: raw.automatable,
      default: raw.default,
      id: raw.id,
      kind: "continuous",
      max: raw.max ?? "",
      min: raw.min ?? "",
      name: raw.name,
      section: raw.section,
      ...described,
    };
  }
  return {
    automatable: raw.automatable,
    choices: raw.choices ?? [],
    default: raw.default,
    id: raw.id,
    kind: raw.kind === "toggle" ? "toggle" : "choice",
    name: raw.name,
    section: raw.section,
    ...described,
  };
};

const normalizeReference = (
  raw: RawParameterReference
): ParameterReference => ({
  parameters: raw.parameters.map(normalizeParameter),
  product: raw.product,
});

// Each product's parameter reference, generated from its parameter table by the product's own core test
// (products/<slug>/docs/parameters.json; python3 factory/manuals/parameters.py writes it).
export const PARAMETER_REFERENCES: Record<ProductSlug, ParameterReference> = {
  afterbar: normalizeReference(afterbar),
  lumenverb: normalizeReference(lumenverb),
  backplane: normalizeReference(backplane),
  "hba-3x12": normalizeReference(hba3x12),
  isotidal: normalizeReference(isotidal),
  varactor: normalizeReference(varactor),
  hatflux: normalizeReference(hatflux),
  kindred: normalizeReference(kindred),
  vitrelith: normalizeReference(vitrelith),
  "phase-weld": normalizeReference(phaseWeld),
  resolvent: normalizeReference(resolvent),
  "orbit-tension": normalizeReference(orbitTension),
  "peak-mantle": normalizeReference(peakMantle),
  cutline: normalizeReference(cutline),
  "kick-stencil": normalizeReference(kickStencil),
  diptych: normalizeReference(diptych),
  nitride: normalizeReference(nitride),
  subprint: normalizeReference(subprint),
  "livecut-redux": normalizeReference(livecutRedux),
  "pole-field": normalizeReference(poleField),
  "prism-vein": normalizeReference(prismVein),
  hitglide: normalizeReference(hitglide),
  sendust: normalizeReference(sendust),
  "strike-body": normalizeReference(strikeBody),
  "hba-g96": normalizeReference(hbaG96),
  "torus-glide": normalizeReference(torusGlide),
  "tract-form": normalizeReference(tractForm),
  "hba-2x9": normalizeReference(hba2x9),
  kymogram: normalizeReference(kymogram),
};

// Every plug-in's written manual: a quick start, each page explained and every parameter described.
export const MANUALS: Partial<Record<ProductSlug, ProductManual>> = {
  afterbar: afterbarManual,
  lumenverb: lumenverbManual,
  backplane: backplaneManual,
  "hba-3x12": hba3x12Manual,
  isotidal: isotidalManual,
  varactor: varactorManual,
  hatflux: hatfluxManual,
  kindred: kindredManual,
  vitrelith: vitrelithManual,
  "phase-weld": phaseWeldManual,
  resolvent: resolventManual,
  "orbit-tension": orbitTensionManual,
  "peak-mantle": peakMantleManual,
  cutline: cutlineManual,
  "kick-stencil": kickStencilManual,
  diptych: diptychManual,
  nitride: nitrideManual,
  subprint: subprintManual,
  "livecut-redux": livecutReduxManual,
  "pole-field": poleFieldManual,
  "prism-vein": prismVeinManual,
  hitglide: hitglideManual,
  sendust: sendustManual,
  "strike-body": strikeBodyManual,
  "hba-g96": hbaG96Manual,
  "torus-glide": torusGlideManual,
  "tract-form": tractFormManual,
  "hba-2x9": hba2x9Manual,
  kymogram: kymogramManual,
};

export const manualPath = (slug: string): string =>
  `${pluginPath(slug)}/manual`;

// A digit run in a parameter's id stands for any of a numbered family ("mod3Rate" is "mod{n}Rate"), so a
// manual describes the six modulators' fields once.
export const familyKey = (id: string): string => id.replace(/\d+/u, "{n}");

// What the manual says beyond the parameter's own sentence.
export const moreAbout = (
  manual: ProductManual | undefined,
  id: string
): string | undefined =>
  manual?.parameters[id] ?? manual?.parameters[familyKey(id)];

// The plug-in's sentence for a parameter, then what the manual adds.
export const describe = (
  manual: ProductManual | undefined,
  parameter: ParameterSpec
): string | undefined => {
  const parts = [parameter.description, moreAbout(manual, parameter.id)];
  const text = parts.filter((part) => part !== undefined).join(" ");
  return text === "" ? undefined : text;
};

// The reference's parameters grouped by the page or section the editor shows them on, in the table's order.
export const referenceSections = (
  reference: ParameterReference
): ReferenceSectionGroup[] => {
  const sections = new Map<string, ParameterSpec[]>();
  for (const parameter of reference.parameters) {
    const list = sections.get(parameter.section);
    if (list === undefined) {
      sections.set(parameter.section, [parameter]);
    } else {
      list.push(parameter);
    }
  }
  return [...sections].map(([name, parameters]) => ({ name, parameters }));
};

// The range column: a continuous value's ends as the plug-in shows them, or a list's choices.
export const rangeText = (parameter: ParameterSpec): string => {
  if (parameter.kind === "continuous") {
    return `${parameter.min} to ${parameter.max}`;
  }
  return parameter.choices.join(" · ");
};

// An id safe for a fragment: "Mod 1" is #ref-mod-1.
export const anchor = (text: string): string =>
  text
    .toLowerCase()
    .normalize("NFKD")
    .replaceAll(/[^a-z0-9]+/gu, "-")
    .replaceAll(/^-|-$/gu, "");
