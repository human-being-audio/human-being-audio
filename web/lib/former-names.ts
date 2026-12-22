import table from "../../factory/release/former-names.json" with { type: "json" };

interface FormerName {
  bundle?: string;
  name: string;
  pluginCode?: string;
  slug: string;
}

const FORMER: Readonly<Record<string, readonly FormerName[]>> = table;

const CURRENT = new Map(
  Object.entries(FORMER).flatMap(([slug, records]) =>
    records.map((former): [string, string] => [former.slug, slug])
  )
);

// The slug a product has today, given any it has had: a release tag keeps the slug it was made with.
export const currentSlug = (slug: string): string => CURRENT.get(slug) ?? slug;
