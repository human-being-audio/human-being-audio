import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";

import { withoutFragment } from "../lib/analytics.ts";
import {
  PRODUCT_SLUGS,
  PRODUCTS_BY_SLUG,
  RELEASED_SLUGS,
  STUDIO,
} from "../lib/catalog.ts";
import { readProductChangelog } from "../lib/changelog-fs.ts";
import {
  changelogPath,
  headingSlug,
  parseReleaseNote,
  releasedNotes,
  rewriteReleaseHref,
  scopedHeadingId,
} from "../lib/changelog.ts";
import { buildSitemap } from "../lib/sitemap.ts";
import {
  compareVersionsDesc,
  installedVersion,
  versionAnchor,
} from "../lib/versions.ts";

const RELEASE_NOTE_FILE = /^\d+\.\d+\.\d+(?:-(?:alpha|beta|rc)\.\d+)?\.md$/u;

void test("compareVersionsDesc orders SemVer 2.0.0 numeric and prerelease versions newest first", () => {
  const sorted = [
    "0.3.0",
    "1.0.0-alpha.1",
    "1.0.0-beta.1",
    "1.0.0-beta.2",
    "1.0.0-rc.1",
    "1.0.0",
    "2.1.2",
    "2.1.10",
  ].toSorted(compareVersionsDesc);

  assert.deepEqual(sorted, [
    "2.1.10",
    "2.1.2",
    "1.0.0",
    "1.0.0-rc.1",
    "1.0.0-beta.2",
    "1.0.0-beta.1",
    "1.0.0-alpha.1",
    "0.3.0",
  ]);
});

void test("a What's new link's fragment is compared with the newest published release only, and says nothing otherwise", () => {
  const versions = ["2.1.0", "2.1.0-rc.1", "2.0.1", "2.0.0", "1.0.0"];
  assert.deepEqual(installedVersion("#2.1.0", versions, "2.1.0"), {
    installed: "2.1.0",
    kind: "current",
  });
  assert.deepEqual(installedVersion("#2.0.1", versions, "2.1.0"), {
    installed: "2.0.1",
    kind: "behind",
    latest: "2.1.0",
  });
  assert.deepEqual(installedVersion("#1.0.0", versions, "2.1.0"), {
    installed: "1.0.0",
    kind: "behind",
    latest: "2.1.0",
  });
  // The newest note is merged but not yet published: 2.0.1 is still current, and nobody is told
  // 2.1.0 is available.
  assert.deepEqual(installedVersion("#2.0.1", versions, "2.0.1"), {
    installed: "2.0.1",
    kind: "current",
  });
  assert.deepEqual(installedVersion("#1.0.0", versions, "2.0.1"), {
    installed: "1.0.0",
    kind: "behind",
    latest: "2.0.1",
  });
  assert.equal(installedVersion("#2.1.0", versions, "2.0.1"), null);
  // Release data unavailable, or the product never published: nothing, whatever the fragment.
  for (const fragment of ["#2.1.0", "#2.0.1", "#1.0.0"]) {
    assert.equal(installedVersion(fragment, versions, undefined), null);
  }
  // Newer than the published release, a version that never existed, and malformed fragments.
  for (const fragment of [
    "#2.2.0",
    "#3.0.0",
    "#1.5.0",
    "#2.1.0-rc.1",
    "",
    "#",
    "#v2.1.0",
    "#v-2.1.0",
    "#2.1",
    "#2.1.0.0",
    "#2.1.0x",
    "# 2.1.0",
    "#%32.1.0",
    "#v-2.1.0--whats-new",
  ]) {
    assert.equal(installedVersion(fragment, versions, "2.1.0"), null, fragment);
  }
});

void test("a note merged ahead of its release stays off the version history until that version is published", () => {
  const notes = ["1.2.0", "1.1.1", "1.1.0", "1.0.0"].map((version) => ({
    version,
  }));
  const shown = (published: string | undefined, history: readonly string[]) =>
    releasedNotes(notes, published, new Set(history)).map(
      ({ version }) => version
    );
  assert.deepEqual(shown("1.1.0", ["1.1.0", "1.0.0"]), ["1.1.0", "1.0.0"]);
  assert.deepEqual(shown("1.2.0", ["1.2.0", "1.1.0"]), [
    "1.2.0",
    "1.1.1",
    "1.1.0",
    "1.0.0",
  ]);
  // A published pre-release is newer than the newest stable version, and is out all the same.
  assert.deepEqual(shown("1.1.0", ["1.2.0", "1.1.0"]), [
    "1.2.0",
    "1.1.0",
    "1.0.0",
  ]);
  // No published release, or GitHub unreadable: nothing says which notes are early.
  assert.deepEqual(
    shown(undefined, []),
    notes.map(({ version }) => version)
  );
});

void test("analytics events never carry a URL fragment or sensitive query parameters", () => {
  const url = "https://humanbeingaudio.com/plugins/kick-stencil/changelog";
  assert.deepEqual(withoutFragment({ type: "pageview", url: `${url}#1.1.0` }), {
    type: "pageview",
    url,
  });
  assert.deepEqual(
    withoutFragment({ type: "event", url: `${url}?a=1#1.1.0` }),
    { type: "event", url: `${url}?a=1` }
  );
  assert.deepEqual(
    withoutFragment({
      type: "pageview",
      url: "https://humanbeingaudio.com/email/confirm?token=abc.123.sig",
    }),
    { type: "pageview", url: "https://humanbeingaudio.com/email/confirm" }
  );
  assert.deepEqual(
    withoutFragment({
      type: "event",
      url: "https://humanbeingaudio.com/thanks?checkout_id=chk_123&item=kick-stencil#top",
    }),
    {
      type: "event",
      url: "https://humanbeingaudio.com/thanks?item=kick-stencil",
    }
  );
});

void test("rewriteReleaseHref maps sibling notes to version anchors, scopes fragments, and resolves repo assets", () => {
  const known = new Set(["0.5.0", "0.5.1", "1.0.0-beta.1"]);

  // Sibling release note links jump to that release's anchor on the same page.
  assert.equal(
    rewriteReleaseHref("0.5.1.md", "livecut-redux", "0.5.0", known),
    `#${versionAnchor("0.5.1")}`
  );
  // In-page anchors scope to the containing release so duplicate headings never collide.
  assert.equal(
    rewriteReleaseHref(
      "#whats-not-final",
      "livecut-redux",
      "1.0.0-beta.1",
      known
    ),
    `#${scopedHeadingId("1.0.0-beta.1", "What's not final")}`
  );
  assert.equal(headingSlug("What's not final"), "whats-not-final");
  // Relative repository assets resolve against GitHub rather than 404ing on the site.
  assert.equal(
    rewriteReleaseHref("../editor-recut.png", "livecut-redux", "0.5.0", known),
    `${STUDIO.repository}/blob/main/products/livecut-redux/docs/editor-recut.png`
  );
  // External URLs stay untouched.
  assert.equal(
    rewriteReleaseHref(
      "https://github.com/human-being-audio/human-being-audio",
      "livecut-redux",
      "0.5.0",
      known
    ),
    "https://github.com/human-being-audio/human-being-audio"
  );
});

void test("parseReleaseNote strips leading H1 or H2 headings and keeps subtitle and body", () => {
  const h1 = parseReleaseNote(
    "livecut-redux",
    "1.0.0-beta.1",
    "# Livecut 1.0.0-beta.1 — the pad\n\nBody paragraph.\n",
    "Livecut Redux"
  );
  assert.equal(h1.title, "Livecut 1.0.0-beta.1 — the pad");
  assert.equal(h1.subtitle, "the pad");
  assert.equal(h1.body, "Body paragraph.");

  const h2 = parseReleaseNote(
    "tract-form",
    "1.1.0",
    "## Tract Form 1.1.0\n\n- Improved clipper.\n",
    "Tract Form"
  );
  assert.equal(h2.title, "Tract Form 1.1.0");
  assert.equal(h2.subtitle, undefined);
  assert.equal(h2.body, "- Improved clipper.");
});

void test("every plug-in loads all of its repo release notes newest first without missing or non-release files", () => {
  const productsRoot = path.resolve(
    import.meta.dirname,
    "..",
    "..",
    "products"
  );
  for (const slug of PRODUCT_SLUGS) {
    const dir = path.join(productsRoot, slug, "docs", "releases");
    const expectedFiles = readdirSync(dir)
      .filter((name) => RELEASE_NOTE_FILE.test(name))
      .map((name) => name.slice(0, -3))
      .toSorted(compareVersionsDesc);

    const entries = readProductChangelog(slug);
    assert.ok(entries.length > 0, `${slug} has no release notes`);
    assert.deepEqual(
      entries.map((entry) => entry.version),
      expectedFiles,
      `${slug} changelog does not match products/${slug}/docs/releases/*.md`
    );
    for (const entry of entries) {
      assert.ok(
        entry.body.length > 0,
        `${slug} ${entry.version} has empty body`
      );
      assert.ok(
        entry.sourceUrl.endsWith(
          `/products/${slug}/docs/releases/${entry.version}.md`
        ),
        `${slug} ${entry.version} sourceUrl mismatch`
      );
    }
  }

  for (const slug of RELEASED_SLUGS) {
    const dir = path.join(productsRoot, slug, "docs", "releases");
    for (const name of readdirSync(dir)) {
      const note = readFileSync(path.join(dir, name), "utf-8");
      for (const { groups } of note.matchAll(
        /humanbeingaudio\.com\/plugins\/(?<linked>[a-z0-9-]+)/gu
      )) {
        assert.ok(
          RELEASED_SLUGS.some((released) => released === groups?.linked),
          `products/${slug}/docs/releases/${name} links to /plugins/${groups?.linked}, which is no page: link to the plug-in's address today`
        );
      }
    }
  }

  // Livecut Redux includes both 1.0.0 and 1.0.0-beta.1 in exact SemVer order.
  const livecutVersions = readProductChangelog("livecut-redux").map(
    (entry) => entry.version
  );
  assert.ok(
    livecutVersions.indexOf("1.0.0") < livecutVersions.indexOf("1.0.0-beta.1"),
    "1.0.0 must sort newer than 1.0.0-beta.1"
  );
  assert.ok(
    PRODUCTS_BY_SLUG["livecut-redux"].name.length > 0 &&
      livecutVersions.length >= 21
  );
});

void test("every plug-in page, the home release list, and the sitemap reach every plug-in's changelog", () => {
  const app = new URL("../app/", import.meta.url);
  assert.match(
    readFileSync(new URL("plugins/[slug]/page.tsx", app), "utf-8"),
    /changelogPath\(/u,
    "plug-in page must link its changelog"
  );
  assert.match(
    readFileSync(new URL("page.tsx", app), "utf-8"),
    /changelogPath\(/u,
    "home release list must link each plug-in's changelog"
  );
  const paths = new Set(
    buildSitemap([]).map(({ url }) => new URL(url).pathname)
  );
  for (const slug of PRODUCT_SLUGS) {
    assert.ok(
      paths.has(changelogPath(slug)),
      `${slug}'s changelog missing from the sitemap`
    );
  }
});
