import { parseArgs } from "node:util";

import { PRODUCTS, STUDIO } from "../lib/catalog.ts";
import { BUNDLE, checkoutHref, isOffered, nameOf } from "../lib/store.ts";
import type { StoreItem } from "../lib/store.ts";
import { pluginPath } from "../lib/structured-data.ts";
import { CREATOR_PREFIX, mediumOf, SOURCES, trackedLink } from "../lib/utm.ts";

// node scripts/tracked-links.ts [--source youtube | --creator <name>] [--campaign <name>]
//   [--content <name>] [--checkout]
// Prints the tracked link to the bundle and every plugin's page for each channel in lib/utm.ts,
// or for one. The campaign is what the link promotes (the plugin's slug or "bundle") unless
// --campaign names one, such as launch-nitride or newsletter-2027-01. --checkout prints links
// straight to the paid items' checkouts instead, for a "Buy now" in an email.
const { values } = parseArgs({
  options: {
    campaign: { type: "string" },
    checkout: { type: "boolean" },
    content: { type: "string" },
    creator: { type: "string" },
    source: { type: "string" },
  },
});

const channels = (): string[] => {
  if (values.creator !== undefined) {
    return [`${CREATOR_PREFIX}${values.creator}`];
  }
  return values.source === undefined ? Object.keys(SOURCES) : [values.source];
};
const sources = channels();

const items: { key: StoreItem; name: string; path: string }[] = [
  ...(isOffered(BUNDLE)
    ? [{ key: BUNDLE, name: nameOf(BUNDLE), path: "/#buy" }]
    : []),
  ...PRODUCTS.filter(
    (product) => values.checkout !== true || product.tier === "paid"
  ).map((product) => ({
    key: product.slug,
    name: product.name,
    path: pluginPath(product.slug),
  })),
];
const width = Math.max(...items.map(({ name }) => name.length));

const sections = sources.map((source) => {
  const lines = items.map(({ key, name, path }) => {
    const url = trackedLink(
      {
        campaign: values.campaign ?? key,
        content: values.content,
        path: values.checkout === true ? checkoutHref(key) : path,
        source,
      },
      STUDIO.website
    );
    return `${name.padEnd(width)}  ${url}`;
  });
  return [`## ${source} (${mediumOf(source) ?? ""})`, ...lines].join("\n");
});
console.log(sections.join("\n\n"));
