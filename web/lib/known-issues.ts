import type { Product } from "./catalog.ts";
import { ARCHIVE, STUDIO } from "./catalog.ts";

// Open GitHub issues with this label are the known issues on the plug-in pages. An issue whose title
// names a plug-in is that plug-in's; one that names none is every plug-in's.
export const KNOWN_ISSUE_LABEL = "known issue";

export const KNOWN_ISSUES_URL = `${STUDIO.repository}/issues?q=${encodeURIComponent(
  `is:issue is:open label:"${KNOWN_ISSUE_LABEL}"`
)}`;

const names = [
  ...Object.values(STUDIO.products).map(({ name }) => name),
  ...ARCHIVE.flatMap(({ name, companions }) => [name, ...companions]),
].map((name) => ({
  name,
  pattern: new RegExp(`\\b${RegExp.escape(name)}\\b`, "u"),
}));

export interface KnownIssue {
  title: string;
  url: string;
}

export const knownIssuesOf = (
  product: Pick<Product, "name">,
  issues: readonly KnownIssue[]
): KnownIssue[] =>
  issues.filter(({ title }) => {
    const mentioned = names.filter(({ pattern }) => pattern.test(title));
    return (
      mentioned.length === 0 ||
      mentioned.some(({ name }) => name === product.name)
    );
  });
