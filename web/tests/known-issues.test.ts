import assert from "node:assert/strict";
import { test } from "node:test";

import { Layer } from "effect";
import { FetchHttpClient } from "effect/http";

import { PRODUCTS_BY_SLUG } from "../lib/catalog.ts";
import { api } from "../lib/releases.ts";
import { GithubLive } from "../server/github.ts";
import { readKnownIssues } from "../server/known-issues.ts";
import {
  after,
  capturedLogs,
  environment,
  fakeFetch,
  runWith,
} from "./effect.ts";

const poleField = PRODUCTS_BY_SLUG["pole-field"];

const row = (number: number, title: string) => ({
  html_url: `https://github.com/x/issues/${number}`,
  title,
});

const githubOn = (
  fetch: ReturnType<typeof fakeFetch>,
  variables: Record<string, string> = {}
) => {
  const logs = capturedLogs();
  const layer = GithubLive.pipe(
    Layer.provideMerge(
      Layer.mergeAll(
        FetchHttpClient.layer,
        fetch.layer,
        environment(variables),
        logs.layer
      )
    )
  );
  return { layer, logs: logs.logs };
};

void test("one page of known issues is the plug-in's own and the studio-wide ones, read as the page's fetch reads them", async () => {
  const fetch = fakeFetch(() =>
    Response.json([
      row(1, "Pole Field clicks on bypass"),
      row(2, "Tract Form drops notes"),
      row(3, "Installers fail on a full disk"),
    ])
  );
  const { layer } = githubOn(fetch, { STUDIO_RELEASES_TOKEN: "token" });
  const issues = await runWith(layer, readKnownIssues(poleField));
  assert.deepEqual(issues, [
    { title: "Pole Field clicks on bypass", url: row(1, "").html_url },
    { title: "Installers fail on a full disk", url: row(3, "").html_url },
  ]);
  assert.equal(fetch.calls.length, 1);
  const [call] = fetch.calls;
  assert.ok(call !== undefined);
  const url = new URL(call.request.url);
  assert.equal(`${url.origin}${url.pathname}`, `${api}/issues`);
  assert.deepEqual(Object.fromEntries(url.searchParams), {
    labels: "known issue",
    page: "1",
    per_page: "100",
    state: "open",
  });
  const { headers } = call.request;
  assert.equal(headers.get("authorization"), "Bearer token");
  assert.equal(headers.get("user-agent"), "human-being-audio-catalogue");
  assert.equal(headers.get("accept"), "application/json");
  assert.deepEqual(
    [headers.get("traceparent"), headers.get("b3")],
    [null, null],
    "Next's data cache keys a fetch on its headers: a trace header would make every read a miss"
  );
  assert.deepEqual(
    (call.init as { next?: unknown }).next,
    { revalidate: 60 },
    "Next's data cache keeps the issue list a minute, as the page does"
  );
});

void test("a full page asks for the next, even when none of its rows is the plug-in's", async () => {
  const fetch = fakeFetch((request) =>
    new URL(request.url).searchParams.get("page") === "1"
      ? Response.json(
          Array.from({ length: 100 }, (_, index) =>
            row(index, "Cutline: notes")
          )
        )
      : Response.json([row(200, "Pole Field: clicks")])
  );
  const issues = await runWith(
    githubOn(fetch).layer,
    readKnownIssues(poleField)
  );
  assert.deepEqual(
    fetch.calls.map(({ request }) =>
      new URL(request.url).searchParams.get("page")
    ),
    ["1", "2"]
  );
  assert.deepEqual(issues, [
    { title: "Pole Field: clicks", url: row(200, "").html_url },
  ]);
  assert.equal(
    fetch.calls[0]?.request.headers.get("authorization"),
    null,
    "without STUDIO_RELEASES_TOKEN the read is anonymous"
  );
});

void test("a pull request on the list is not a known issue", async () => {
  const fetch = fakeFetch(() =>
    Response.json([
      row(1, "Pole Field clicks on bypass"),
      { ...row(2, "Pole Field: fix clicks"), pull_request: {} },
    ])
  );
  const issues = await runWith(
    githubOn(fetch).layer,
    readKnownIssues(poleField)
  );
  assert.deepEqual(
    issues?.map(({ url }) => url),
    [row(1, "").html_url]
  );
});

void test("an issue list GitHub can't give is unknown, not empty, and logged once", async () => {
  for (const answer of [
    () => new Response("Not Found", { status: 404 }),
    () => Response.json({ message: "not a list" }),
    () => Response.json([{ title: "no url" }]),
  ]) {
    const fetch = fakeFetch(answer);
    const { layer, logs } = githubOn(fetch);
    // oxlint-disable-next-line no-await-in-loop -- one answer at a time
    assert.equal(await runWith(layer, readKnownIssues(poleField)), null);
    assert.equal(logs.length, 1);
    assert.equal(logs[0]?.level, "Error");
  }
  const empty = fakeFetch(() => Response.json([]));
  assert.deepEqual(
    await runWith(githubOn(empty).layer, readKnownIssues(poleField)),
    []
  );
});

void test("GitHub busy is asked again after the wait it names, on the test clock", async () => {
  const fetch = fakeFetch((_, call) =>
    call === 1
      ? new Response("busy", { headers: { "Retry-After": "1" }, status: 503 })
      : Response.json([row(1, "Pole Field clicks on bypass")])
  );
  const started = performance.now();
  const issues = await runWith(
    githubOn(fetch).layer,
    readKnownIssues(poleField).pipe(after("1 second"))
  );
  assert.equal(issues?.length, 1);
  assert.equal(fetch.calls.length, 2);
  assert.ok(performance.now() - started < 500, "the test waited in real time");
});

void test("a GitHub that stays down is given up within the page's 8 seconds", async () => {
  const fetch = fakeFetch(() => new Response("down", { status: 502 }));
  const issues = await runWith(
    githubOn(fetch).layer,
    readKnownIssues(poleField).pipe(after("8 seconds"))
  );
  assert.equal(issues, null);
  assert.equal(fetch.calls.length, 3, "the first read and two more");
});
