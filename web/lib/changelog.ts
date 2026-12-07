import type { ProductSlug } from "./catalog.ts";
import { STUDIO } from "./catalog.ts";
import { pluginPath } from "./structured-data.ts";

export interface ReleaseNoteEntry {
  readonly version: string;
  readonly title: string;
  readonly subtitle: string | undefined;
  readonly body: string;
  readonly sourceUrl: string;
}

interface ParsedSemver {
  readonly major: number;
  readonly minor: number;
  readonly patch: number;
  readonly prerelease: readonly string[];
}

// Same filename pattern factory/quality/repo_rules.py enforces for publishable release notes, so
// auxiliary documents (such as 0.5.0-memory.json) are skipped automatically.
export const RELEASE_NOTE_FILE =
  /^(?<version>\d+\.\d+\.\d+(?:-(?:alpha|beta|rc)\.\d+)?)\.md$/u;

const SEMVER_PATTERN =
  /^(?<major>\d+)\.(?<minor>\d+)\.(?<patch>\d+)(?:-(?<pre>[0-9A-Za-z.-]+))?$/u;

const LEADING_HEADING = /^#{1,2}\s+(?<heading>[^\r\n]+)(?:\r?\n|$)/u;
const SUBTITLE_SPLIT = /\s+[—–-]\s+/u;
const SIBLING_NOTE =
  /^(?:\.\/)?(?<version>\d+\.\d+\.\d+(?:-(?:alpha|beta|rc)\.\d+)?)\.md(?:#(?<fragment>.+))?$/u;
const EXTERNAL_URL = /^(?:https?:|mailto:)/iu;
const DIGITS_ONLY = /^\d+$/u;

export const changelogPath = (slug: string): string =>
  `${pluginPath(slug)}/changelog`;

export const versionAnchor = (version: string): string => `v-${version}`;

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

const parseSemver = (version: string): ParsedSemver | null => {
  const groups = SEMVER_PATTERN.exec(version)?.groups;
  if (
    groups?.major === undefined ||
    groups.minor === undefined ||
    groups.patch === undefined
  ) {
    return null;
  }
  return {
    major: Number(groups.major),
    minor: Number(groups.minor),
    patch: Number(groups.patch),
    prerelease: groups.pre === undefined ? [] : groups.pre.split("."),
  };
};

const comparePrereleaseSegment = (left: string, right: string): number => {
  const leftNum = DIGITS_ONLY.test(left);
  const rightNum = DIGITS_ONLY.test(right);
  if (leftNum && rightNum) {
    return Number(right) - Number(left);
  }
  if (leftNum !== rightNum) {
    // SemVer 2.0.0: numeric identifiers have lower precedence than non-numeric ones.
    return leftNum ? 1 : -1;
  }
  return right.localeCompare(left, "en");
};

const comparePrereleaseDesc = (
  left: readonly string[],
  right: readonly string[]
): number => {
  if (left.length === 0 && right.length === 0) {
    return 0;
  }
  // SemVer 2.0.0: a normal release sorts newer than any prerelease of the same version.
  if (left.length === 0) {
    return -1;
  }
  if (right.length === 0) {
    return 1;
  }
  const shared = Math.min(left.length, right.length);
  for (let index = 0; index < shared; index += 1) {
    const diff = comparePrereleaseSegment(left[index], right[index]);
    if (diff !== 0) {
      return diff;
    }
  }
  return right.length - left.length;
};

export const compareVersionsDesc = (left: string, right: string): number => {
  const parsedLeft = parseSemver(left);
  const parsedRight = parseSemver(right);
  if (parsedLeft === null || parsedRight === null) {
    return right.localeCompare(left, "en");
  }
  if (parsedLeft.major !== parsedRight.major) {
    return parsedRight.major - parsedLeft.major;
  }
  if (parsedLeft.minor !== parsedRight.minor) {
    return parsedRight.minor - parsedLeft.minor;
  }
  if (parsedLeft.patch !== parsedRight.patch) {
    return parsedRight.patch - parsedLeft.patch;
  }
  return comparePrereleaseDesc(parsedLeft.prerelease, parsedRight.prerelease);
};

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

export type InstalledVersion =
  | { readonly kind: "current"; readonly installed: string }
  | {
      readonly kind: "behind";
      readonly installed: string;
      readonly latest: string;
    };

const INSTALLED_FRAGMENT = /^#?(?<version>\d+\.\d+\.\d+)$/u;

// What a plug-in's "What's new" link (changelog#<installed version>) says about the installed
// copy: compared only with the newest published release, never with a note merged ahead of its
// release. With no published release (unreleased, or the release data unreadable), a version this
// page doesn't list, or one newer than the published release, it says nothing.
export const installedVersion = (
  fragment: string,
  versions: readonly string[],
  published: string | undefined
): InstalledVersion | null => {
  const installed = INSTALLED_FRAGMENT.exec(fragment)?.groups?.version;
  if (
    installed === undefined ||
    published === undefined ||
    !(versions.includes(installed) || installed === published)
  ) {
    return null;
  }
  if (installed === published) {
    return { installed, kind: "current" };
  }
  return compareVersionsDesc(installed, published) > 0
    ? { installed, kind: "behind", latest: published }
    : null;
};
