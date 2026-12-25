import { Effect, Result, Schema, Stream } from "effect";

import {
  EXPERIMENTS,
  isProductSlug,
  PRODUCT_SLUGS,
  PRODUCTS_BY_SLUG,
} from "../lib/catalog.ts";
import type { ArchivedProduct, Platform, ProductSlug } from "../lib/catalog.ts";
import type { PublishedRelease } from "../lib/digest.ts";
import { currentSlug } from "../lib/former-names.ts";
import {
  freeReleaseTag,
  installerFile,
  isDownloadOf,
  isNewerVersion,
  RELEASE_PLATFORMS,
  releaseOfTag,
  releasePage,
} from "../lib/releases.ts";
import type {
  PageReleases,
  Release,
  ReleaseCatalog,
  ReleaseDownload,
} from "../lib/releases.ts";
import { isStoreDownload } from "../lib/store.ts";
import { siteConfig } from "./config.ts";
import { Github, GithubError } from "./github.ts";
import type { GithubRelease, ReleaseFiles } from "./github.ts";
import { ReleaseManifest } from "./release-manifest.ts";

export class ReleaseError extends Schema.TaggedError<
  ReleaseError,
  { readonly brand: unique symbol }
>()("ReleaseError", {
  cause: Schema.optional(Schema.Defect()),
  message: Schema.String,
}) {}

// How many releases are read at once. GitHub asks its clients for few concurrent requests, and a
// cold catalogue (24 records, each then kept a day) still reads in three rounds.
const CONCURRENCY = 8;

// What a release's installers are named after, and which of them the store sells instead of
// the release holding them; every other installer must be on it.
interface ReleaseSubject {
  name: string;
  store: (os: Platform) => boolean;
  // A retired product's free release holds its final release's record: its installers keep the
  // names it gives them, and its source is that release's commit, not the free release's own tag,
  // which sits on main.
  recorded?: boolean;
}

// Whose releases readLatest resolves, and the order a page lists them in.
interface ReleaseSet<Slug extends string> {
  has: (slug: string) => slug is Slug;
  order: readonly Slug[];
  subject: (slug: Slug) => ReleaseSubject;
}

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

const refused = (message: string) => Effect.fail(new ReleaseError({ message }));

const RecordJson = Schema.fromJsonString(ReleaseManifest);

const assetFor = (
  files: ReleaseFiles,
  tag: string,
  name: string
): Effect.Effect<ReleaseFiles["assets"][number], ReleaseError> => {
  const misdirected = new ReleaseError({
    message: `Missing or misdirected asset ${name} on ${tag}`,
  });
  const asset = files.assets.find((value) => value.name === name);
  // decodeURI throws on a URL that is not validly encoded, which is no URL of this release's.
  return Effect.try({
    catch: () => misdirected,
    try: () =>
      asset !== undefined &&
      isDownloadOf(asset.browser_download_url, tag, name),
  }).pipe(
    Effect.flatMap((directed) =>
      directed && asset !== undefined
        ? Effect.succeed(asset)
        : Effect.fail(misdirected)
    )
  );
};

const download = (
  files: ReleaseFiles,
  tag: string,
  record: ReleaseManifest,
  subject: ReleaseSubject,
  os: Platform
): Effect.Effect<ReleaseDownload, ReleaseError> => {
  const { bytes, file: named, sha256 } = record.downloads[os];
  const file = installerFile(
    subject.name,
    record.version,
    os,
    subject.recorded === true ? named : undefined
  );
  if (file !== named) {
    return refused(`Download does not match its manifest: ${file}`);
  }
  // A paid product's installers are sold through the store, which takes them off GitHub; the
  // attested record still names their size and digest so buyers can verify them. A release
  // published before the store sold a platform, or while the store was the Polar sandbox, still
  // carries its installer: they keep a verified url, which the page links only where this
  // deployment doesn't sell the product.
  const store = subject.store(os);
  if (store && !files.assets.some(({ name }) => name === file)) {
    return Effect.succeed({ bytes, file, os, sha256, store });
  }
  return assetFor(files, tag, file).pipe(
    Effect.flatMap((asset) =>
      asset.size === bytes && asset.digest === `sha256:${sha256}`
        ? Effect.succeed({
            bytes,
            file,
            os,
            sha256,
            url: asset.browser_download_url,
            ...(store ? { store } : {}),
          })
        : refused(`Download does not match its manifest: ${file}`)
    )
  );
};

// A release as a page offers it, each installer checked against the record the release holds.
const publishedRelease = Effect.fnUntraced(function* (
  release: GithubRelease,
  slug: string,
  version: string,
  subject: ReleaseSubject,
  firstDate: string | undefined
) {
  const github = yield* Github;
  const files = yield* Effect.fromResult(release.files);
  const manifest = yield* assetFor(files, release.tag, "release.json");
  const record = yield* github
    .releaseFile(manifest.browser_download_url, manifest.id)
    .pipe(Effect.flatMap(Schema.decodeUnknownEffect(RecordJson)));
  if (
    record.product !== slug ||
    record.version !== version ||
    (subject.recorded !== true && record.source !== files.target_commitish)
  ) {
    return yield* refused(
      `Release record and source disagree for ${release.tag}`
    );
  }
  const downloads = yield* Effect.forEach(RELEASE_PLATFORMS, (os) =>
    download(files, release.tag, record, subject, os)
  );
  const date = release.publishedAt?.slice(0, 10) ?? "";
  return {
    date,
    downloads,
    firstDate: firstDate ?? date,
    ...(record.formats?.includes("AAX") === true ? { aax: true } : {}),
    url: releasePage(release.tag),
    version,
  };
});

interface Latest<Slug extends string> {
  // The product's slug when it released this version, which its tag and record keep.
  readonly recordedAs: string;
  readonly release: GithubRelease;
  readonly slug: Slug;
  readonly version: string;
}

// The newest published release of each product in the set, each read on its own: one that can't
// be read is in `errors`, and the others are still offered. Only the list itself fails the read.
const readLatest = <Slug extends string>(
  set: ReleaseSet<Slug>,
  only?: Slug
): Effect.Effect<ReleaseCatalog<Slug>, GithubError, Github> =>
  Effect.gen(function* () {
    const github = yield* Github;
    const listed = yield* Stream.runCollect(github.releases);
    const latest = new Map<Slug, Latest<Slug>>();
    const firstDates = new Map<Slug, string>();
    for (const release of listed) {
      const named = releaseOfTag(release.tag);
      const slug = named === undefined ? undefined : currentSlug(named.slug);
      if (
        named === undefined ||
        slug === undefined ||
        !set.has(slug) ||
        (only !== undefined && slug !== only)
      ) {
        continue;
      }
      const { slug: recordedAs, version } = named;
      if (
        release.publishedAt !== undefined &&
        release.publishedAt.length >= 10
      ) {
        const day = release.publishedAt.slice(0, 10);
        const earliest = firstDates.get(slug);
        if (earliest === undefined || day < earliest) {
          firstDates.set(slug, day);
        }
      }
      const previous = latest.get(slug);
      if (previous === undefined || isNewerVersion(version, previous.version)) {
        latest.set(slug, { recordedAs, release, slug, version });
      }
    }
    const sorted = [...latest.values()].toSorted(
      (a, b) => set.order.indexOf(a.slug) - set.order.indexOf(b.slug)
    );
    const read = yield* Effect.forEach(
      sorted,
      ({ recordedAs, release, slug, version }) =>
        publishedRelease(
          release,
          recordedAs,
          version,
          set.subject(slug),
          firstDates.get(slug)
        ).pipe(
          Effect.map((published): Release<Slug> => ({
            ...published,
            product: slug,
          })),
          Effect.mapError(
            (cause) =>
              new ReleaseError({
                cause,
                message: `Unavailable release ${release.tag}`,
              })
          ),
          Effect.result
        ),
      { concurrency: CONCURRENCY }
    );
    const releases: Release<Slug>[] = [];
    const errors = new Map<Slug, Error>();
    for (const [index, result] of read.entries()) {
      const entry = sorted[index];
      if (Result.isSuccess(result)) {
        releases.push(result.success);
      } else if (entry !== undefined) {
        errors.set(entry.slug, result.failure);
      }
    }
    return { errors, releases };
  });

// The newest public release of every product the site lists; releases of anything else (an
// experiment, a product in development, an archived one) are not the catalogue's.
export const readCatalog = readLatest(LISTED);

// The newest public release of every experiment, for /lab.
export const readExperiments = readLatest(EXPERIMENTAL);

// An archived product's free release, for /archive: every installer of its final version. It
// exists once the Retire workflow has run for the product.
export const readFinalRelease = Effect.fn("readFinalRelease")(function* ({
  finalRelease,
  name,
  slug,
}: ArchivedProduct) {
  const tag = freeReleaseTag(finalRelease);
  const version = releaseOfTag(finalRelease)?.version;
  if (version === undefined) {
    return yield* refused(`No published release ${tag}`);
  }
  const github = yield* Github;
  const release = yield* github.release(tag);
  if (release.tag !== tag || release.draft) {
    return yield* refused(`No published release ${tag}`);
  }
  const published = yield* publishedRelease(
    release,
    slug,
    version,
    { name, recorded: true, store: () => false },
    undefined
  );
  return { ...published, product: slug };
});

const isLiveVercelRevalidation = siteConfig.pipe(
  Effect.map(({ building, onVercel }) => onVercel && !building),
  Effect.orElseSucceed(() => false)
);

// What a page shows when GitHub can't be read. During live Vercel ISR revalidation an outage or rate
// limit dies, so Vercel keeps serving the last good cached page rather than overwriting it with
// `fallback`. During cold builds, local dev and tests the page shows `fallback`.
const orKeepCached =
  <A>(what: string, fallback: A) =>
  (error: GithubError): Effect.Effect<A> =>
    isLiveVercelRevalidation.pipe(
      Effect.flatMap((keepCached) =>
        keepCached
          ? Effect.logError(
              `${what} could not be read; keeping cached snapshot`,
              error
            ).pipe(Effect.andThen(Effect.die(error)))
          : Effect.logError(`${what} could not be read`, error).pipe(
              Effect.as(fallback)
            )
      )
    );

// The catalogue as a page renders it: the releases, which products failed to resolve, and whether
// GitHub could be read at all.
const forPage = <Slug extends string>(
  catalog: Effect.Effect<ReleaseCatalog<Slug>, GithubError, Github>
): Effect.Effect<PageReleases<Slug>, never, Github> =>
  catalog.pipe(
    Effect.tap(({ errors }) =>
      Effect.forEach(errors.values(), ({ cause, message }) =>
        Effect.logError(message, cause)
      )
    ),
    Effect.map(({ errors, releases }) => ({
      errors,
      releases,
      unavailable: false,
    })),
    Effect.catchTag(
      "GithubError",
      orKeepCached<PageReleases<Slug>>("GitHub's releases", {
        errors: new Map(),
        releases: [],
        unavailable: true,
      })
    )
  );

export const readReleasesForPage = forPage(readCatalog);

// Releases for /sitemap.xml: on live ISR revalidation, fail on a GitHub outage (Effect.orDie) so
// Next.js keeps serving the last good cached sitemap with <lastmod> dates intact; during a cold
// `next build`, degrade to [] so offline/CI builds stay green.
export const readReleasesForSitemap = Effect.gen(function* () {
  const { building } = yield* siteConfig.pipe(
    Effect.orElseSucceed(() => ({
      building: false,
      onVercel: false,
      production: false,
    }))
  );
  if (building) {
    const { releases } = yield* readReleasesForPage;
    return releases;
  }
  const { errors, releases } = yield* readCatalog.pipe(
    Effect.tapError((error) =>
      Effect.logError(
        "GitHub's release list could not be read for sitemap; keeping cached snapshot",
        error
      )
    ),
    Effect.orDie
  );
  yield* Effect.forEach(errors.values(), ({ cause, message }) =>
    Effect.logError(message, cause)
  );
  return releases;
});

export const readExperimentsForPage = forPage(readExperiments);

// One product's release for its own pages, which offer nothing else: a record GitHub couldn't serve
// is an outage here, where the catalogue's pages flag the product and keep the rest.
export const readProductReleaseForPage = Effect.fn("readProductReleaseForPage")(
  function* (slug: ProductSlug) {
    const { errors, releases, unavailable } = yield* forPage(
      readLatest(LISTED, slug).pipe(
        Effect.tap((catalog) => {
          const cause = catalog.errors.get(slug)?.cause;
          return cause instanceof GithubError && !cause.notFound
            ? Effect.fail(cause)
            : Effect.void;
        })
      )
    );
    return {
      release: releases.at(0),
      unavailable: unavailable || errors.has(slug),
    };
  }
);

export interface ReleaseHistoryEntry {
  readonly date: string;
  readonly url: string;
}

// Published GitHub release dates and tag URLs for every version of `slug` (stable and prerelease).
// Returns an empty map if GitHub cannot be read so changelog pages always render cleanly.
export const readProductReleaseHistory = Effect.fn("readProductReleaseHistory")(
  function* (slug: ProductSlug) {
    const github = yield* Github;
    return yield* Stream.runCollect(github.publishedReleases).pipe(
      Effect.map((listed) => {
        const byVersion = new Map<string, ReleaseHistoryEntry>();
        for (const release of listed) {
          // A tag keeps the slug its release was made with. releaseOfTag reads stable versions only,
          // and this page lists prereleases too.
          const [, tagged, version] =
            /^(?<slug>[^/]+)\/v(?<version>.+)$/u.exec(release.tag) ?? [];
          if (
            tagged === undefined ||
            version === undefined ||
            currentSlug(tagged) !== slug
          ) {
            continue;
          }
          const date =
            release.publishedAt !== undefined &&
            release.publishedAt.length >= 10
              ? release.publishedAt.slice(0, 10)
              : "";
          byVersion.set(version, { date, url: releasePage(release.tag) });
        }
        return byVersion;
      }),
      Effect.catchTag(
        "GithubError",
        orKeepCached<Map<string, ReleaseHistoryEntry>>(
          `GitHub's release history for ${slug}`,
          new Map()
        )
      )
    );
  }
);

// Each archived product's free release as /archive renders it: null where there is none yet or its
// record is not one the site can offer, logged, and answered on the page with the final release's
// link.
export const readFinalReleasesForPage = Effect.fn("readFinalReleasesForPage")(
  function* (products: readonly ArchivedProduct[]) {
    return yield* Effect.forEach(
      products,
      (product) => {
        const tag = freeReleaseTag(product.finalRelease);
        return readFinalRelease(product).pipe(
          Effect.catchIf(
            (error): error is GithubError =>
              error instanceof GithubError && !error.notFound,
            orKeepCached(`Release ${tag}`, null)
          ),
          Effect.catch((error) =>
            Effect.logError(`Unavailable release ${tag}`, error).pipe(
              Effect.as(null)
            )
          )
        );
      },
      { concurrency: CONCURRENCY }
    );
  }
);

// The listed plug-ins' releases published on GitHub during `month` (YYYY-MM), free ones included:
// the form beside a free download promises its updates. When GitHub can't be read the program
// fails with GithubError, and the monthly route answers that no draft was made.
export const releasesInMonth = Effect.fn("releasesInMonth")(function* (
  month: string
) {
  const github = yield* Github;
  const listed = yield* Stream.runCollect(github.releases);
  return listed.flatMap(({ publishedAt, tag }): PublishedRelease[] => {
    const named = releaseOfTag(tag);
    const slug = named === undefined ? undefined : currentSlug(named.slug);
    return named !== undefined &&
      slug !== undefined &&
      isProductSlug(slug) &&
      publishedAt?.startsWith(month) === true
      ? [{ slug, version: named.version }]
      : [];
  });
});
