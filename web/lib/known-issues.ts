import type { Product } from "./catalog.ts";
import { PRODUCTS, STUDIO } from "./catalog.ts";
import type { JsonReader } from "./releases.ts";
import { api, readJson } from "./releases.ts";

// Open GitHub issues with this label are the known issues on the plug-in pages. An issue whose title
// names a plug-in is that plug-in's; one that names none is every plug-in's.
export const KNOWN_ISSUE_LABEL = "known issue";

export const KNOWN_ISSUES_URL = `${STUDIO.repository}/issues?q=${encodeURIComponent(
  `is:issue is:open label:"${KNOWN_ISSUE_LABEL}"`
)}`;

export interface KnownIssue {
  title: string;
  url: string;
}

interface IssueRow {
  title?: unknown;
  html_url?: unknown;
  pull_request?: unknown;
}

const isIssue = (
  row: unknown
): row is IssueRow & { title: string; html_url: string } =>
  typeof row === "object" &&
  row !== null &&
  typeof (row as IssueRow).title === "string" &&
  typeof (row as IssueRow).html_url === "string" &&
  (row as IssueRow).pull_request === undefined;

export const knownIssuesOf = (
  product: Pick<Product, "name">,
  rows: unknown
): KnownIssue[] => {
  if (!Array.isArray(rows)) {
    throw new TypeError("GitHub returned no issue list");
  }
  return rows
    .filter(isIssue)
    .filter(
      ({ title }) =>
        title.includes(product.name) ||
        !PRODUCTS.some((other) => title.includes(other.name))
    )
    .map(({ title, html_url }) => ({ title, url: html_url }));
};

// null when GitHub can't be read: the page then links the list instead of claiming there is none.
export const readKnownIssues = async (
  product: Pick<Product, "name">,
  read: JsonReader = readJson
): Promise<KnownIssue[] | null> => {
  try {
    const rows = await read(
      `${api}/issues?state=open&per_page=100&labels=${encodeURIComponent(KNOWN_ISSUE_LABEL)}`
    );
    return knownIssuesOf(product, rows);
  } catch (error) {
    console.error(error);
    return null;
  }
};
