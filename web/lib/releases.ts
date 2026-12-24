import history from "../../factory/release/installer-history.json" with { type: "json" };
import { STUDIO } from "./catalog.ts";
import type { Platform, ProductSlug } from "./catalog.ts";

export interface ReleaseDownload {
  os: Platform;
  file: string;
  url?: string;
  bytes: number;
  sha256: string;
  store?: boolean;
}

// A release of a product the site lists, or of an experiment or an archived product (slug: string).
export interface Release<Slug extends string = ProductSlug> {
  product: Slug;
  version: string;
  date: string;
  firstDate: string;
  url: string;
  downloads: ReleaseDownload[];
  aax?: boolean;
}

export type ProductRelease = Release;

export interface ReleaseCatalog<Slug extends string = ProductSlug> {
  releases: Release<Slug>[];
  errors: Map<Slug, Error>;
}

export interface PageReleases<
  Slug extends string = ProductSlug,
> extends ReleaseCatalog<Slug> {
  unavailable: boolean;
}

const prefix = `${STUDIO.repository}/releases/`;
export const api = `https://api.github.com/repos/${new URL(STUDIO.repository).pathname.slice(1)}`;
export const RELEASE_TAG = /^(?<slug>[\w-]+)\/v(?<version>\d+\.\d+\.\d+)$/u;

// The order a release lists its downloads in.
export const RELEASE_PLATFORMS: readonly Platform[] = [
  "macos",
  "windows",
  "linux",
];

const SUFFIX: Record<Platform, string> = {
  linux: `-${STUDIO.platforms.linux.runner}-${STUDIO.platforms.linux.architectures.join("-")}.tar.gz`,
  macos: ".pkg",
  windows: "-windows-x64.exe",
};

// The product and version a studio release's tag names; undefined for any other tag.
export const releaseOfTag = (
  tag: string
): { slug: string; version: string } | undefined => {
  const groups = RELEASE_TAG.exec(tag)?.groups;
  return groups?.slug === undefined || groups.version === undefined
    ? undefined
    : { slug: groups.slug, version: groups.version };
};

export const isNewerVersion = (version: string, than: string): boolean =>
  version.localeCompare(than, "en", { numeric: true }) > 0;

const previousNames = new Map<
  string,
  { name: string; since?: string; through: string }
>(Object.entries(history));

// The installer a release must hold for `os`, named after its product and version. A retired
// product's free release holds its final release's record, whose installers keep the names it gave
// them, whatever studio.json's platforms name a new installer today.
export const installerFile = (
  name: string,
  version: string,
  os: Platform,
  recorded?: string
): string => {
  const prior = previousNames.get(name);
  const publishedName =
    prior &&
    !isNewerVersion(version, prior.through) &&
    (prior.since === undefined || !isNewerVersion(prior.since, version))
      ? prior.name
      : name;
  const stem = `${publishedName.replaceAll(" ", "-")}-${version}`;
  return recorded?.startsWith(stem) === true
    ? recorded
    : `${stem}${SUFFIX[os]}`;
};

export const releasePage = (tag: string): string => `${prefix}tag/${tag}`;

// GitHub gives a file's URL with the tag's slash as %2F.
export const isDownloadOf = (url: string, tag: string, name: string): boolean =>
  decodeURI(url).replaceAll("%2F", "/") === `${prefix}download/${tag}/${name}`;

// A published release can't take new files, so a retired product's free installers are a
// release of their own, archive/<finalRelease>, tagged on main (factory/release/archive.py
// free).
export const freeReleaseTag = (finalRelease: string): string =>
  `archive/${finalRelease}`;
