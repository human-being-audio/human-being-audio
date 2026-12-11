import type { Product } from "./catalog.ts";
import { ARCHIVE, STUDIO } from "./catalog.ts";
import type { JsonReader } from "./releases.ts";
import { api, readJson } from "./releases.ts";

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
  rows: readonly unknown[]
): KnownIssue[] =>
  rows
    .filter(isIssue)
    .filter(({ title }) => {
      const mentioned = names.filter(({ pattern }) => pattern.test(title));
      return (
        mentioned.length === 0 ||
        mentioned.some(({ name }) => name === product.name)
      );
    })
    .map(({ title, html_url }) => ({ title, url: html_url }));

// null when GitHub can't be read: the page then links the list instead of claiming there is none.
export const readKnownIssues = async (
  product: Pick<Product, "name">,
  read: JsonReader = readJson
): Promise<KnownIssue[] | null> => {
  try {
    const issues: KnownIssue[] = [];
    for (let page = 1; ; page += 1) {
      // oxlint-disable-next-line no-await-in-loop -- only a full page needs another request
      const rows = await read(
        `${api}/issues?state=open&per_page=100&labels=${encodeURIComponent(KNOWN_ISSUE_LABEL)}&page=${page}`
      );
      if (!Array.isArray(rows)) {
        throw new TypeError("GitHub returned no issue list");
      }
      issues.push(...knownIssuesOf(product, rows));
      if (rows.length < 100) {
        return issues;
      }
    }
  } catch (error) {
    console.error(error);
    return null;
  }
};
