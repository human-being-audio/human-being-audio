import { Context, Effect, Layer, Option, Schema, Stream } from "effect";
import { HttpClient, HttpClientResponse } from "effect/http";

import { api } from "../lib/releases.ts";
import { githubConfig } from "./config.ts";
import { revalidate, vendorClient } from "./http.ts";

export class GithubError extends Schema.TaggedError<
  GithubError,
  { readonly brand: unique symbol }
>()("GithubError", { cause: Schema.Defect() }) {}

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

export class Github extends Context.Service<
  Github,
  {
    // Every open issue with this label, a page at a time, without the pull requests.
    readonly openIssues: (label: string) => Stream.Stream<Issue, GithubError>;
  }
>()("web/server/Github") {}

export const GithubLive = Layer.effect(
  Github,
  Effect.gen(function* () {
    const { token } = yield* githubConfig;
    const client = (yield* HttpClient.HttpClient).pipe(
      vendorClient({
        baseUrl: api,
        headers: { "User-Agent": "human-being-audio-catalogue" },
        longestWait: "2 seconds",
        retries: 2,
        timeout: "8 seconds",
        token: Option.getOrUndefined(token),
      })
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

    return Github.of({ openIssues });
  })
);
