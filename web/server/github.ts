import { Context, Effect, Layer, Option, Result, Schema, Stream } from "effect";
import {
  HttpClient,
  HttpClientError,
  HttpClientRequest,
  HttpClientResponse,
} from "effect/http";

import { api } from "../lib/releases.ts";
import { githubConfig } from "./config.ts";
import { revalidate, vendorClient } from "./http.ts";

// GitHub could not be read: the request's own failure is the cause, and says why.
export class GithubError extends Schema.TaggedError<
  GithubError,
  { readonly brand: unique symbol }
>()("GithubError", { cause: Schema.Defect() }) {
  override get message(): string {
    return this.cause instanceof Error
      ? this.cause.message
      : String(this.cause);
  }

  // GitHub answered that it has no such thing; any other failure is an outage.
  get notFound(): boolean {
    return (
      HttpClientError.isHttpClientError(this.cause) &&
      this.cause.response?.status === 404
    );
  }
}

const PER_PAGE = 100;

// An issue row of GitHub's REST API. The issue list holds pull requests too: they carry
// `pull_request`.
const IssueRow = Schema.Struct({
  html_url: Schema.String,
  pull_request: Schema.optional(Schema.Unknown),
  title: Schema.String,
});

export interface Issue {
  readonly title: string;
  readonly url: string;
}

// A file a release holds, as GitHub lists it. Where a size or digest is missing, the file matches
// no record, and is refused where it is read.
const ReleaseAsset = Schema.Struct({
  browser_download_url: Schema.String,
  id: Schema.optional(Schema.Int),
  digest: Schema.optional(Schema.NullOr(Schema.String)),
  name: Schema.String,
  size: Schema.optional(Schema.Finite),
});

// A release row of GitHub's REST API is read in two parts. What places it on the list: a row
// without it is not a release the site reads, and is passed over.
const ReleaseListing = Schema.Struct({
  draft: Schema.optional(Schema.Boolean),
  prerelease: Schema.optional(Schema.Boolean),
  published_at: Schema.optional(Schema.NullOr(Schema.String)),
  tag_name: Schema.String,
});

// And what it holds, read only for the release a page offers: a row whose files can't be read is
// still its product's newest release, shown as unavailable rather than passed over for an older one.
export const ReleaseFiles = Schema.Struct({
  assets: Schema.Array(ReleaseAsset),
  target_commitish: Schema.optional(Schema.String),
});
export type ReleaseFiles = typeof ReleaseFiles.Type;

const ReleaseList = Schema.Array(Schema.Unknown).annotate({
  message: "Expected a GitHub release list",
});

export interface GithubRelease {
  readonly tag: string;
  readonly draft: boolean;
  readonly prerelease: boolean;
  readonly publishedAt: string | undefined;
  readonly files: Result.Result<ReleaseFiles, Schema.SchemaError>;
}

const readRelease = (
  row: unknown
): Result.Result<GithubRelease, Schema.SchemaError> =>
  Result.map(
    Schema.decodeUnknownResult(ReleaseListing)(row),
    ({ draft, prerelease, published_at, tag_name }) => ({
      draft: draft === true,
      files: Schema.decodeUnknownResult(ReleaseFiles)(row),
      prerelease: prerelease === true,
      publishedAt: published_at ?? undefined,
      tag: tag_name,
    })
  );

export class Github extends Context.Service<
  Github,
  {
    // Every open issue with this label, a page at a time, without the pull requests.
    readonly openIssues: (label: string) => Stream.Stream<Issue, GithubError>;
    // Every published release, a page at a time: drafts left out, pre-releases included.
    readonly publishedReleases: Stream.Stream<GithubRelease, GithubError>;
    // Every stable published release, a page at a time: drafts and pre-releases left out.
    readonly releases: Stream.Stream<GithubRelease, GithubError>;
    // The release with this tag, a draft included.
    readonly release: (
      tag: string
    ) => Effect.Effect<GithubRelease, GithubError>;
    // A file a release holds, as text. The host that serves release files never sees the token.
    readonly releaseFile: (
      url: string,
      id?: number
    ) => Effect.Effect<string, GithubError>;
  }
>()("web/server/Github") {}

export const GithubLive = Layer.effect(
  Github,
  Effect.gen(function* () {
    const { token, manifests } = yield* githubConfig;
    const http = yield* HttpClient.HttpClient;
    const vendor = {
      headers: { "User-Agent": "human-being-audio-catalogue" },
      longestWait: "2 seconds",
      retries: 2,
      timeout: "8 seconds",
    } as const;
    const client = http.pipe(
      vendorClient({
        ...vendor,
        baseUrl: api,
        token: Option.getOrUndefined(token),
      })
    );
    // Fetch strips Authorization when GitHub redirects to its signed download host.
    const assets = client.pipe(
      HttpClient.mapRequest(
        HttpClientRequest.setHeader("accept", "application/octet-stream")
      )
    );
    const files = http.pipe(
      vendorClient({ ...vendor, baseUrl: "", token: undefined })
    );

    // A full page means there may be another, whatever this one holds.
    const issuePage = Effect.fn("Github.issuePage")(
      function* (label: string, page: number) {
        const rows = yield* client
          .get("/issues", {
            urlParams: {
              labels: label,
              page,
              per_page: PER_PAGE,
              state: "open",
            },
          })
          .pipe(
            Effect.flatMap(
              HttpClientResponse.schemaBodyJson(Schema.Array(IssueRow))
            ),
            revalidate(60)
          );
        return [
          rows,
          rows.length < PER_PAGE ? Option.none() : Option.some(page + 1),
        ] as const;
      },
      Effect.mapError((cause) => new GithubError({ cause }))
    );

    const openIssues = (label: string) =>
      Stream.paginate(1, (page: number) => issuePage(label, page)).pipe(
        Stream.filter((row) => row.pull_request === undefined),
        Stream.map(({ html_url, title }) => ({ title, url: html_url }))
      );

    // Each row is read on its own: one the site can't read costs no other row its place.
    const releasePage = Effect.fn("Github.releasePage")(
      function* ({ page, after }: { page: number; after: string }) {
        // Next keys a cached fetch on its headers. A publication that pushes the last
        // tag onto the next page must also retire the cached continuation.
        const rows = yield* client
          .get("/releases", {
            headers: after
              ? { "X-HBA-After": encodeURIComponent(after.toWellFormed()) }
              : {},
            urlParams: { page, per_page: PER_PAGE },
          })
          .pipe(
            Effect.flatMap(HttpClientResponse.schemaBodyJson(ReleaseList)),
            revalidate(60)
          );
        const published = rows
          .flatMap((row) => Option.toArray(Result.getSuccess(readRelease(row))))
          .filter(({ draft }) => !draft);
        return [
          published,
          rows.length < PER_PAGE
            ? Option.none()
            : Option.some({
                page: page + 1,
                after: published.at(-1)?.tag ?? "",
              }),
        ] as const;
      },
      Effect.mapError((cause) => new GithubError({ cause }))
    );

    const release = Effect.fn("Github.release")(
      function* (tag: string) {
        const row = yield* client
          .get(`/releases/tags/${tag}`)
          .pipe(
            Effect.flatMap(HttpClientResponse.schemaBodyJson(Schema.Unknown)),
            revalidate(60)
          );
        return yield* Effect.fromResult(readRelease(row));
      },
      Effect.mapError((cause) => new GithubError({ cause }))
    );

    // A published release's files never change: Next keeps each a day.
    const releaseFile = Effect.fn("Github.releaseFile")(
      function* (url: string, id?: number) {
        if (Option.isSome(manifests)) {
          const record =
            id === undefined ? undefined : manifests.value[String(id)];
          if (record === undefined) {
            return yield* Effect.die(new Error(`No CI manifest for ${url}`));
          }
          return record;
        }
        const request =
          id !== undefined && Option.isSome(token)
            ? assets.get(`/releases/assets/${id}`)
            : files.get(url);
        return yield* request.pipe(
          Effect.flatMap((response) => response.text),
          revalidate(86_400)
        );
      },
      Effect.mapError((cause) => new GithubError({ cause }))
    );

    const publishedReleases = Stream.paginate(
      { page: 1, after: "" },
      releasePage
    ).pipe(
      Stream.tapError((error) =>
        Option.isSome(manifests)
          ? Effect.die(
              new Error("GitHub's release list could not be read", {
                cause: error,
              })
            )
          : Effect.void
      )
    );

    return Github.of({
      openIssues,
      publishedReleases,
      release,
      releaseFile,
      releases: publishedReleases.pipe(
        Stream.filter(({ prerelease }) => !prerelease)
      ),
    });
  })
);
