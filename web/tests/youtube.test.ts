import assert from "node:assert/strict";
import { existsSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";

import listening from "../../film/series/listening.json" with { type: "json" };
import { ARCHIVE, PRODUCTS, STUDIO } from "../lib/catalog.ts";
import { readRepoFile, repoRoot } from "../lib/evidence-fs.ts";
import { manualPath } from "../lib/manuals.ts";
import { pluginPath } from "../lib/structured-data.ts";
import { readSessions } from "../lib/youtube-fs.ts";
import {
  channelCopy,
  DESCRIPTION_MAX_BYTES,
  parseSessions,
  SECTION_FRAMES,
  SESSION_FPS,
  SESSION_FRAMES,
  TITLE_MAX_CHARACTERS,
  videoCopies,
  youtubeProblems,
} from "../lib/youtube.ts";
import type { VideoCopy } from "../lib/youtube.ts";

const sessions = readSessions();
const videos = videoCopies(sessions);
const channel = channelCopy(sessions);

void test("every listed plugin's film has copy YouTube takes as it is, in the order the posters number", () => {
  assert.deepEqual(youtubeProblems(channel, videos), []);
  assert.deepEqual(
    videos.map(({ product }) => product.slug).toSorted(),
    PRODUCTS.map(({ slug }) => slug).toSorted(),
    "Every listed plugin needs a Product Sessions film in film/series/direction.json and a video in lib/media.ts"
  );
  assert.deepEqual(
    videos.map(({ session }) => session),
    videos.map((_, index) => index + 1)
  );
});

void test("the chapters start where film/src/Sessions.tsx cuts the sections", () => {
  const cut = readRepoFile("film/src/Sessions.tsx");
  const root = readRepoFile("film/src/Root.tsx");
  for (const literal of ["168 + 336 * i", "from={1176}"]) {
    assert.ok(
      cut.includes(literal),
      `film/src/Sessions.tsx no longer cuts at ${literal}: move SECTION_FRAMES in lib/youtube.ts with it`
    );
  }
  assert.ok(
    root.includes(`durationInFrames={${SESSION_FRAMES}}`) &&
      root.includes(`fps={${SESSION_FPS}}`),
    "film/src/Root.tsx changed the films' length or frame rate: update lib/youtube.ts"
  );
  assert.deepEqual(SECTION_FRAMES, [0, 504, 840, 1176]);
  for (const { chapters, description, product } of videos) {
    if (product.slug === "hba-3x12") {
      assert.deepEqual(
        chapters.map(({ seconds }) => seconds),
        [0, 18, 30, 42, 54, 68]
      );
      assert.ok(description.includes("01:08 The full riff"));
      continue;
    }
    if (listening.includes(product.slug)) {
      const captions = readRepoFile(
        `web/public/media/${product.slug}/${product.slug}-demo.vtt`
      );
      const cues = [
        ...captions.matchAll(
          /^00:00:(?<time>[\d.]+) --> .*\n\[(?<sound>[^:]+):/gmu
        ),
      ];
      assert.equal(cues.length, 6, product.name);
      assert.equal(chapters.length, 3, product.name);
      for (const [index, chapter] of chapters.entries()) {
        const first = cues[index * 2]?.groups;
        const second = cues[index * 2 + 1]?.groups;
        assert.ok(first && second);
        const start = index === 0 ? 0 : Math.round(Number(first.time));
        assert.equal(chapter.seconds, start);
        assert.equal(chapter.title, `${first.sound} / ${second.sound}`);
        assert.ok(
          description.includes(
            `00:${String(start).padStart(2, "0")} ${chapter.title}`
          )
        );
      }
      continue;
    }
    if (product.slug === "livecut-redux") {
      assert.deepEqual(
        chapters.map(({ seconds }) => seconds),
        [0, 11, 28, 39, 50, 61, 73]
      );
      assert.ok(description.includes("01:13 The full track"));
      continue;
    }
    if (product.slug === "afterbar") {
      assert.deepEqual(
        chapters.map(({ seconds }) => seconds),
        [0, 12, 27, 38]
      );
      assert.ok(description.includes("00:38 Pick bars and drag into Live"));
      continue;
    }
    assert.deepEqual(
      chapters.map(({ seconds }) => seconds),
      [0, 17, 28, 39],
      product.name
    );
    assert.ok(
      description.includes(
        ["00:00", "00:17", "00:28", "00:39"]
          .map((time, index) => `${time} ${chapters[index]?.title ?? ""}`)
          .join("\n")
      ),
      `${product.name}: the description lists its chapters from 00:00`
    );
  }
});

const siteLinks = ({ description }: VideoCopy): URL[] =>
  [...description.matchAll(/https:\/\/\S+/gu)]
    .map(([href]) => new URL(href))
    .filter(({ origin }) => origin === new URL(STUDIO.website).origin);

void test("each description leads with the tagline and the plugin's tracked page, and links only pages the site has", () => {
  for (const video of videos) {
    const { slug, tagline } = video.product;
    const [first, second] = video.description.split("\n");
    assert.equal(first, tagline);
    assert.equal(second, siteLinks(video)[0]?.href);
    const pages = siteLinks(video).map(({ pathname }) => pathname);
    assert.deepEqual(pages, [pluginPath(slug), manualPath(slug), "/"]);
    for (const url of siteLinks(video)) {
      assert.equal(url.searchParams.get("utm_source"), "youtube");
      assert.equal(url.searchParams.get("utm_medium"), "video");
      assert.equal(url.searchParams.get("utm_campaign"), slug);
    }
    for (const file of [video.file, video.captions, video.poster]) {
      assert.ok(
        existsSync(path.join(repoRoot(), "web", "public", file)),
        `${slug}: ${file} is missing from web/public`
      );
    }
  }
});

void test("the playlists hold the series in session order, each family, and the free plugins", () => {
  const [series, ...rest] = channel.playlists;
  assert.deepEqual(
    series?.products.map(({ slug }) => slug),
    videos.map(({ product }) => product.slug)
  );
  const free = rest.at(-1);
  assert.deepEqual(
    free?.products.map(({ slug }) => slug),
    PRODUCTS.filter(({ tier }) => tier === "free").map(({ slug }) => slug)
  );
  assert.deepEqual(
    rest
      .slice(0, -1)
      .flatMap(({ products }) => products.map(({ slug }) => slug))
      .toSorted(),
    PRODUCTS.map(({ slug }) => slug).toSorted()
  );
});

void test("no retired plugin is named, and the channel links the site and the source", () => {
  const text = [
    channel.description,
    ...videos.flatMap(({ description, title }) => [title, description]),
  ].join("\n");
  for (const { name } of ARCHIVE) {
    assert.ok(!text.includes(name), `${name} is retired`);
  }
  assert.deepEqual(
    channel.links.map(({ url }) => new URL(url).origin),
    [new URL(STUDIO.website).origin, new URL(STUDIO.repository).origin]
  );
});

void test("youtubeProblems names a long title, a description over its bytes, angle brackets and short chapters", () => {
  const [video] = videos;
  assert.ok(video !== undefined);
  const problems = youtubeProblems({ ...channel, description: "a <b>" }, [
    {
      ...video,
      chapters: [
        { seconds: 0, title: "One" },
        { seconds: 5, title: "Two" },
        { seconds: 30, title: "Three" },
      ],
      description: "é".repeat(DESCRIPTION_MAX_BYTES / 2 + 1),
      title: "x".repeat(TITLE_MAX_CHARACTERS + 1),
    },
    { ...video, chapters: video.chapters.slice(1) },
  ]);
  const { name } = video.product;
  assert.deepEqual(problems, [
    "The channel description holds < or >",
    `${name}: the title is ${TITLE_MAX_CHARACTERS + 1} characters, over ${TITLE_MAX_CHARACTERS}`,
    `${name}: the description is ${DESCRIPTION_MAX_BYTES + 2} bytes, over ${DESCRIPTION_MAX_BYTES}`,
    `${name}: the chapter "One" is shorter than 10 seconds`,
    `${name}: chapters need at least 3, the first at 00:00`,
  ]);
});

void test("parseSessions keeps the film's order and leaves out what the catalogue doesn't list", () => {
  const parsed = parseSessions(
    { "pole-field": {}, retired: {}, "kick-stencil": {} },
    { "kick-stencil": [{ title: "a" }, { title: "b" }] },
    { retired: [{ title: "c" }] }
  );
  assert.deepEqual(parsed.order, ["pole-field", "kick-stencil"]);
  assert.deepEqual([...parsed.titles], [["kick-stencil", ["a", "b"]]]);
});
