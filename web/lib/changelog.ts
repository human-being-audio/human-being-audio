import type { ProductSlug } from "./catalog.ts";
import { STUDIO } from "./catalog.ts";
import { pluginPath } from "./structured-data.ts";
import { compareVersionsDesc, versionAnchor } from "./versions.ts";

export interface ReleaseNoteEntry {
  readonly version: string;
  readonly title: string;
  readonly subtitle: string | undefined;
  readonly body: string;
  readonly sourceUrl: string;
}

// Same filename pattern factory/quality/repo_rules.py enforces for publishable release notes, so
// auxiliary documents (such as 0.5.0-memory.json) are skipped automatically.
export const RELEASE_NOTE_FILE =
  /^(?<version>\d+\.\d+\.\d+(?:-(?:alpha|beta|rc)\.\d+)?)\.md$/u;

// The notes of versions people can download. Notes are merged before their release is published, so
// one newer than `published` waits, unless `history` has it: a published pre-release. Without a
// published release nothing says which notes are early, and all of them stay.
export const releasedNotes = <Note extends { readonly version: string }>(
  notes: readonly Note[],
  published: string | undefined,
  history: Pick<ReadonlySet<string>, "has">
): Note[] =>
  notes.filter(
    ({ version }) =>
      published === undefined ||
      history.has(version) ||
      compareVersionsDesc(version, published) >= 0
  );

const LEADING_HEADING = /^#{1,2}\s+(?<heading>[^\r\n]+)(?:\r?\n|$)/u;
const SUBTITLE_SPLIT = /\s+[—–-]\s+/u;
const SIBLING_NOTE =
  /^(?:\.\/)?(?<version>\d+\.\d+\.\d+(?:-(?:alpha|beta|rc)\.\d+)?)\.md(?:#(?<fragment>.+))?$/u;
const EXTERNAL_URL = /^(?:https?:|mailto:)/iu;
export const changelogPath = (slug: string): string =>
  `${pluginPath(slug)}/changelog`;

// GitHub-compatible heading slug (drops apostrophes before hyphenating) so internal links like
// `#whats-not-final` inside release notes match headings such as `## What's not final`.
export const headingSlug = (text: string): string =>
  text
    .toLowerCase()
    .normalize("NFKD")
    .replaceAll(/['’`]/gu, "")
    .replaceAll(/[^a-z0-9]+/gu, "-")
    .replaceAll(/^-|-$/gu, "");

export const scopedHeadingId = (version: string, text: string): string =>
  `${versionAnchor(version)}--${headingSlug(text)}`;

// Rewrites links inside a release note so sibling notes jump to their section on this page,
// in-page fragments stay scoped to their release, and repo-relative paths resolve on GitHub.
export const rewriteReleaseHref = (
  href: string,
  slug: ProductSlug,
  version: string,
  knownVersions: ReadonlySet<string>
): string => {
  if (href.length === 0 || EXTERNAL_URL.test(href)) {
    return href;
  }
  if (href.startsWith("#")) {
    return `#${versionAnchor(version)}--${headingSlug(href.slice(1))}`;
  }
  const sibling = SIBLING_NOTE.exec(href)?.groups;
  if (sibling?.version !== undefined && knownVersions.has(sibling.version)) {
    return sibling.fragment !== undefined && sibling.fragment.length > 0
      ? `#${versionAnchor(sibling.version)}--${headingSlug(sibling.fragment)}`
      : `#${versionAnchor(sibling.version)}`;
  }
  const base = `${STUDIO.repository}/blob/main/products/${slug}/docs/releases/`;
  try {
    return new URL(href, base).href;
  } catch {
    return href;
  }
};

export const parseReleaseNote = (
  slug: ProductSlug,
  version: string,
  raw: string,
  fallbackName: string
): ReleaseNoteEntry => {
  const trimmed = raw.trim();
  const match = LEADING_HEADING.exec(trimmed);
  const heading = match?.groups?.heading?.trim();
  const title = heading ?? `${fallbackName} ${version}`;
  const body = match === null ? trimmed : trimmed.slice(match[0].length).trim();
  const subtitleParts = heading?.split(SUBTITLE_SPLIT);
  const subtitle =
    subtitleParts !== undefined && subtitleParts.length > 1
      ? subtitleParts.slice(1).join(" — ").trim()
      : undefined;
  return {
    body,
    sourceUrl: `${STUDIO.repository}/blob/main/products/${slug}/docs/releases/${version}.md`,
    subtitle:
      subtitle !== undefined && subtitle.length > 0 ? subtitle : undefined,
    title,
    version,
  };
};
