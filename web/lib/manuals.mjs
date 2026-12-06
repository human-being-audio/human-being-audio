import bench from "../../products/bench/docs/parameters.json" with { type: "json" };
import conduit from "../../products/conduit/docs/parameters.json" with { type: "json" };
import continuum from "../../products/continuum/docs/parameters.json" with { type: "json" };
import cutline from "../../products/cutline/docs/parameters.json" with { type: "json" };
import datum from "../../products/datum/docs/parameters.json" with { type: "json" };
import diptych from "../../products/diptych/docs/parameters.json" with { type: "json" };
import ligature from "../../products/ligature/docs/parameters.json" with { type: "json" };
import lineage from "../../products/lineage/docs/parameters.json" with { type: "json" };
import livecutRedux from "../../products/livecut-redux/docs/parameters.json" with { type: "json" };
import poleField from "../../products/pole-field/docs/parameters.json" with { type: "json" };
import prismVein from "../../products/prism-vein/docs/parameters.json" with { type: "json" };
import strikeBody from "../../products/strike-body/docs/parameters.json" with { type: "json" };
import torusGlide from "../../products/torus-glide/docs/parameters.json" with { type: "json" };
import tractForm from "../../products/tract-form/docs/parameters.json" with { type: "json" };
import valence from "../../products/valence/docs/parameters.json" with { type: "json" };
import datumManual from "./manuals/datum.mjs";
import tractFormManual from "./manuals/tract-form.mjs";
import { pluginPath } from "./structuredData.mjs";

// Each product's parameter reference, generated from its parameter table by the product's own core test
// (products/<slug>/docs/parameters.json; python3 factory/manuals/parameters.py writes it).
export const PARAMETER_REFERENCES = {
  bench,
  conduit,
  continuum,
  cutline,
  datum,
  diptych,
  ligature,
  lineage,
  "livecut-redux": livecutRedux,
  "pole-field": poleField,
  "prism-vein": prismVein,
  "strike-body": strikeBody,
  "torus-glide": torusGlide,
  "tract-form": tractForm,
  valence,
};

// The products whose manual text is written: a quick start, each page explained and every parameter described.
// The others show the shared sections and the generated reference.
export const MANUALS = {
  datum: datumManual,
  "tract-form": tractFormManual,
};

export const manualPath = (slug) => `${pluginPath(slug)}/manual`;

// A digit run in a parameter's id stands for any of a numbered family ("mod3Rate" is "mod{n}Rate"), so a
// manual describes the six modulators' fields once.
export const familyKey = (id) => id.replace(/\d+/, "{n}");

export function describe(manual, id) {
  return manual?.parameters?.[id] ?? manual?.parameters?.[familyKey(id)];
}

// The reference's parameters grouped by the page or section the editor shows them on, in the table's order.
export function referenceSections(reference) {
  const sections = new Map();
  for (const parameter of reference.parameters) {
    if (!sections.has(parameter.section)) sections.set(parameter.section, []);
    sections.get(parameter.section).push(parameter);
  }
  return [...sections].map(([name, parameters]) => ({ name, parameters }));
}

// The range column: a continuous value's ends as the plug-in shows them, or a list's choices.
export function rangeText(parameter) {
  if (parameter.kind === "continuous") return `${parameter.min} to ${parameter.max}`;
  return parameter.choices.join(" · ");
}

// An id safe for a fragment: "Mod 1" is #ref-mod-1.
export const anchor = (text) =>
  text
    .toLowerCase()
    .normalize("NFKD")
    .replace(/[^a-z0-9]+/g, "-")
    .replace(/^-|-$/g, "");
