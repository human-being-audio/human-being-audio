import table from "../../factory/release/former-names.json" with { type: "json" };

interface FormerName {
  bundle?: string;
  name: string;
  pluginCode?: string;
  slug: string;
}

// Every slug a product had before its present one, by that present slug. Older plug-ins link their
// manuals by the slug they shipped with, and older release tags are named by it.
const FORMER: Readonly<Record<string, readonly FormerName[]>> = table;

export const formerSlugs = (slug: string): string[] =>
  Object.hasOwn(FORMER, slug)
    ? (FORMER[slug] ?? []).map((former) => former.slug)
    : [];

const CURRENT = new Map(
  Object.keys(FORMER).flatMap((slug) =>
    formerSlugs(slug).map((former): [string, string] => [former, slug])
  )
);

// The slug a product has today, given any it has had.
export const currentSlug = (slug: string): string => CURRENT.get(slug) ?? slug;
