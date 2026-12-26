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

// What was written of a product under a former name, with the name it has today. A text that has today's name
// already, such as one about the change, is left as it is.
export const underCurrentName = (
  slug: string,
  name: string,
  text: string
): string => {
  if (text.includes(name)) {
    return text;
  }
  let said = text;
  for (const former of FORMER[slug] ?? []) {
    said = said.replaceAll(
      new RegExp(`(?<![\\w-])${RegExp.escape(former.name)}(?![\\w-])`, "gu"),
      () => name
    );
  }
  return said;
};
