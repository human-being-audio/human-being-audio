import {
  EXPERIMENTS,
  isProductSlug,
  PRODUCT_SLUGS,
  PRODUCTS_BY_SLUG,
  STUDIO,
} from "./catalog.ts";
import type { ArchivedProduct, Platform, ProductSlug } from "./catalog.ts";
import { isStoreDownload } from "./store.ts";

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

export type JsonReader = (url: string) => Promise<unknown>;

interface GithubAsset {
  name?: unknown;
  browser_download_url?: unknown;
  size?: unknown;
  digest?: unknown;
}

interface GithubReleaseRow {
  tag_name?: unknown;
  target_commitish?: unknown;
  published_at?: unknown;
  draft?: unknown;
  prerelease?: unknown;
  assets?: unknown;
}

interface ManifestDownload {
  file?: unknown;
  bytes?: unknown;
  sha256?: unknown;
}

interface ReleaseManifest {
  product?: unknown;
  version?: unknown;
  source?: unknown;
  downloads?: Partial<Record<Platform, ManifestDownload>>;
}

interface ReleaseEntry<Slug extends string> {
  row: GithubReleaseRow;
  slug: Slug;
  version: string;
}

// What a release's installers are named after, and which of them the store sells instead of
// the release holding them; every other installer must be on it.
interface ReleaseSubject {
  name: string;
  store: (os: Platform) => boolean;
  // A retired product's free release holds its final release's record. The installers keep the
  // names it gives them, whatever studio.json's platforms name a new installer today, and its
  // source is that release's commit, not the free release's own tag, which sits on main.
  recorded?: boolean;
}

// Whose releases readLatest resolves, and the order a page lists them in.
interface ReleaseSet<Slug extends string> {
  has: (slug: string) => slug is Slug;
  order: readonly Slug[];
  subject: (slug: Slug) => ReleaseSubject;
}

const prefix = `${STUDIO.repository}/releases/`;
export const api = `https://api.github.com/repos/${new URL(STUDIO.repository).pathname.slice(1)}`;
const SUFFIXES: readonly (readonly [Platform, string])[] = [
  ["macos", ".pkg"],
  ["windows", "-windows-x64.exe"],
  [
    "linux",
    `-${STUDIO.platforms.linux.runner}-${STUDIO.platforms.linux.architectures.join("-")}.tar.gz`,
  ],
];
const HEX40 = /^[a-f0-9]{40}$/u;
const HEX64 = /^[a-f0-9]{64}$/u;
export const RELEASE_TAG = /^(?<slug>[\w-]+)\/v(?<version>\d+\.\d+\.\d+)$/u;

export const readJson: JsonReader = async (url) => {
  const parsed = new URL(url);
  const isApi = parsed.origin === "https://api.github.com";
  const headers: Record<string, string> = {
    "User-Agent": "human-being-audio-catalogue",
  };
  const token = process.env.STUDIO_RELEASES_TOKEN;
  if (isApi && typeof token === "string" && token.length > 0) {
    headers.Authorization = `Bearer ${token}`;
  }
  const result = await fetch(url, {
    headers,
    next: { revalidate: isApi ? 60 : 86_400 },
    signal: AbortSignal.timeout(8000),
  });
  if (!result.ok) {
    throw new Error(
      `${parsed.hostname} release request returned ${result.status}`
    );
  }
  const payload: unknown = await result.json();
  return payload;
};

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null;

const getAssets = (row: GithubReleaseRow): GithubAsset[] => {
  if (!Array.isArray(row.assets)) {
    return [];
  }
  return row.assets.filter((item): item is GithubAsset => isRecord(item));
};

const assetFor = (
  row: GithubReleaseRow,
  name: string
): GithubAsset & { browser_download_url: string } => {
  const tagName = typeof row.tag_name === "string" ? row.tag_name : "";
  const asset = getAssets(row).find((value) => value.name === name);
  if (
    asset === undefined ||
    typeof asset.browser_download_url !== "string" ||
    decodeURI(asset.browser_download_url).replaceAll("%2F", "/") !==
      `${prefix}download/${tagName}/${name}`
  ) {
    throw new Error(`Missing or misdirected asset ${name} on ${tagName}`);
  }
  return { ...asset, browser_download_url: asset.browser_download_url };
};

const publishedRelease = async <Slug extends string>(
  { row, slug, version }: ReleaseEntry<Slug>,
  subject: ReleaseSubject,
  firstDate: string | undefined,
  read: JsonReader
): Promise<Release<Slug>> => {
  const tagName = typeof row.tag_name === "string" ? row.tag_name : "";
  const rawRecord = await read(
    assetFor(row, "release.json").browser_download_url
  );
  const record = isRecord(rawRecord) ? (rawRecord as ReleaseManifest) : null;
  if (
    record === null ||
    record.product !== slug ||
    record.version !== version ||
    typeof record.source !== "string" ||
    !HEX40.test(record.source) ||
    (subject.recorded !== true && record.source !== row.target_commitish)
  ) {
    throw new Error(`Release record and source disagree for ${tagName}`);
  }
  const stem = `${subject.name.replaceAll(" ", "-")}-${version}`;
  const assets = getAssets(row);
  const downloads: ReleaseDownload[] = SUFFIXES.map(([os, ext]) => {
    const info = record.downloads?.[os];
    const recorded = info?.file;
    const file =
      subject.recorded === true &&
      typeof recorded === "string" &&
      recorded.startsWith(stem)
        ? recorded
        : `${stem}${ext}`;
    if (
      info === undefined ||
      file !== info.file ||
      typeof info.bytes !== "number" ||
      !(info.bytes > 0) ||
      typeof info.sha256 !== "string" ||
      !HEX64.test(info.sha256)
    ) {
      throw new Error(`Download does not match its manifest: ${file}`);
    }
    // A paid product's installers are sold through the store, which takes them off GitHub; the
    // attested record still names their size and digest so buyers can verify them. A release
    // published before the store sold a platform, or while the store was the Polar sandbox,
    // still carries its installer: they keep a verified url, which the page links only where
    // this deployment doesn't sell the product.
    const store = subject.store(os);
    if (store && !assets.some((value) => value.name === file)) {
      return { bytes: info.bytes, file, os, sha256: info.sha256, store };
    }
    const asset = assetFor(row, file);
    if (asset.size !== info.bytes || asset.digest !== `sha256:${info.sha256}`) {
      throw new Error(`Download does not match its manifest: ${file}`);
    }
    const entry: ReleaseDownload = {
      bytes: asset.size,
      file,
      os,
      sha256: info.sha256,
      url: asset.browser_download_url,
    };
    if (store) {
      entry.store = true;
    }
    return entry;
  });
  const date =
    typeof row.published_at === "string" ? row.published_at.slice(0, 10) : "";
  return {
    date,
    downloads,
    firstDate: firstDate ?? date,
    product: slug,
    url: `${prefix}tag/${tagName}`,
    version,
  };
};

export const publishedEntries = async function* publishedEntries(
  read: JsonReader
): AsyncGenerator<ReleaseEntry<string>> {
  for (let page = 1; ; page += 1) {
    // oxlint-disable-next-line no-await-in-loop -- each page says whether there is another
    const rows = await read(`${api}/releases?per_page=100&page=${page}`);
    if (!Array.isArray(rows)) {
      throw new TypeError("Expected a GitHub release list");
    }
    for (const row of rows) {
      if (
        !isRecord(row) ||
        row.draft === true ||
        row.prerelease === true ||
        typeof row.tag_name !== "string"
      ) {
        continue;
      }
      const groups = RELEASE_TAG.exec(row.tag_name)?.groups;
      if (groups?.slug !== undefined && groups.version !== undefined) {
        yield { row, slug: groups.slug, version: groups.version };
      }
    }
    if (rows.length < 100) {
      return;
    }
  }
};

const LISTED: ReleaseSet<ProductSlug> = {
  has: isProductSlug,
  order: PRODUCT_SLUGS,
  subject: (slug) => ({
    name: PRODUCTS_BY_SLUG[slug].name,
    store: (os) => isStoreDownload(slug, os),
  }),
};

const EXPERIMENT_SLUGS = EXPERIMENTS.map(({ slug }) => slug);

// Experiments are never sold: every installer is on the release.
const EXPERIMENTAL: ReleaseSet<string> = {
  has: (slug): slug is string => EXPERIMENT_SLUGS.includes(slug),
  order: EXPERIMENT_SLUGS,
  subject: (slug) => ({
    name:
      EXPERIMENTS.find((experiment) => experiment.slug === slug)?.name ?? "",
    store: () => false,
  }),
};

const readLatest = async <Slug extends string>(
  set: ReleaseSet<Slug>,
  read: JsonReader,
  only?: Slug
): Promise<ReleaseCatalog<Slug>> => {
  const latest = new Map<Slug, ReleaseEntry<Slug>>();
  const firstDates = new Map<Slug, string>();
  for await (const { row, slug, version } of publishedEntries(read)) {
    if (!set.has(slug) || (only !== undefined && slug !== only)) {
      continue;
    }
    if (typeof row.published_at === "string" && row.published_at.length >= 10) {
      const day = row.published_at.slice(0, 10);
      const earliest = firstDates.get(slug);
      if (earliest === undefined || day < earliest) {
        firstDates.set(slug, day);
      }
    }
    const previous = latest.get(slug);
    if (
      previous === undefined ||
      version.localeCompare(previous.version, "en", { numeric: true }) > 0
    ) {
      latest.set(slug, { row, slug, version });
    }
  }
  const sorted = [...latest.values()].toSorted(
    (a, b) => set.order.indexOf(a.slug) - set.order.indexOf(b.slug)
  );
  const results = await Promise.allSettled(
    sorted.map(
      async (entry) =>
        await publishedRelease(
          entry,
          set.subject(entry.slug),
          firstDates.get(entry.slug),
          read
        )
    )
  );
  const releases: Release<Slug>[] = [];
  const errors = new Map<Slug, Error>();
  for (const [index, result] of results.entries()) {
    if (result.status === "fulfilled") {
      releases.push(result.value);
    } else {
      const entry = sorted[index];
      if (entry !== undefined) {
        const tagName =
          typeof entry.row.tag_name === "string" ? entry.row.tag_name : "";
        errors.set(
          entry.slug,
          new Error(`Unavailable release ${tagName}`, { cause: result.reason })
        );
      }
    }
  }
  return { errors, releases };
};

// The newest public release of every product the site lists; releases of anything else (an
// experiment, a product in development, an archived one) are not the catalogue's.
export const readCatalog = async (
  read: JsonReader = readJson
): Promise<ReleaseCatalog> => await readLatest(LISTED, read);

// The newest public release of every experiment, for /lab.
export const readExperiments = async (
  read: JsonReader = readJson
): Promise<ReleaseCatalog<string>> => await readLatest(EXPERIMENTAL, read);

// A published release can't take new files, so a retired product's free installers are a
// release of their own, archive/<finalRelease>, tagged on main (factory/release/archive.py
// free).
export const freeReleaseTag = (finalRelease: string): string =>
  `archive/${finalRelease}`;

// An archived product's free release, for /archive: every installer of its final version. It
// exists once the Retire workflow has run for the product.
export const readFinalRelease = async (
  { finalRelease, name, slug }: ArchivedProduct,
  read: JsonReader = readJson
): Promise<Release<string>> => {
  const version = RELEASE_TAG.exec(finalRelease)?.groups?.version;
  const tag = freeReleaseTag(finalRelease);
  const row = await read(`${api}/releases/tags/${tag}`);
  if (
    version === undefined ||
    !isRecord(row) ||
    row.tag_name !== tag ||
    row.draft === true
  ) {
    throw new Error(`No published release ${tag}`);
  }
  return await publishedRelease(
    { row, slug, version },
    { name, recorded: true, store: () => false },
    undefined,
    read
  );
};

const forPage = async <Slug extends string>(
  catalog: Promise<ReleaseCatalog<Slug>>
): Promise<PageReleases<Slug>> => {
  try {
    const { releases, errors } = await catalog;
    for (const error of errors.values()) {
      console.error(error);
    }
    return { errors, releases, unavailable: false };
  } catch (error) {
    console.error(error);
    return { errors: new Map(), releases: [], unavailable: true };
  }
};

// The catalogue as a page renders it: the releases, which products failed to resolve, and whether
// GitHub could be read at all. Failures are logged and shown on the page, never thrown, so a
// GitHub outage degrades the download buttons and nothing else.
export const readReleasesForPage = async (
  read?: JsonReader
): Promise<PageReleases> => await forPage(readCatalog(read));

export const readProductReleaseForPage = async (
  slug: ProductSlug,
  read: JsonReader = readJson
) => {
  const { releases, errors, unavailable } = await forPage(
    readLatest(LISTED, read, slug)
  );
  return {
    release: releases.at(0),
    unavailable: unavailable || errors.has(slug),
  };
};

export const readExperimentsForPage = async (
  read?: JsonReader
): Promise<PageReleases<string>> => await forPage(readExperiments(read));

// Each archived product's free release as /archive renders it: null where there is none yet or
// it could not be read, logged, and answered on the page with the final release's link.
export const readFinalReleasesForPage = async (
  products: readonly ArchivedProduct[],
  read?: JsonReader
): Promise<(Release<string> | null)[]> =>
  await Promise.all(
    products.map(async (product) => {
      try {
        return await readFinalRelease(product, read);
      } catch (error) {
        console.error(error);
        return null;
      }
    })
  );
