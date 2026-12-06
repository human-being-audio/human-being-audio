import assert from "node:assert/strict";
import { readdirSync, readFileSync, statSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

import { PLATFORMS, PRODUCTS_BY_SLUG, STUDIO } from "../lib/catalog.ts";
import { knownIssuesOf, readKnownIssues } from "../lib/known-issues.ts";
import {
  PLATFORM_NAMES,
  REQUIREMENTS,
  RUNNER_NAMES,
  SYSTEM_NAMES,
  SYSTEMS,
  testedHosts,
} from "../lib/requirements.ts";

const { platforms } = STUDIO;
const web = fileURLToPath(new URL("..", import.meta.url));

const sources = (directory: string): string[] =>
  readdirSync(directory).flatMap((name) => {
    const file = path.join(directory, name);
    if (statSync(file).isDirectory()) {
      return sources(file);
    }
    return /\.(?:ts|tsx)$/u.test(name) ? [file] : [];
  });

const failing = async (): Promise<unknown> =>
  await Promise.reject(new Error("503"));
const empty = async (): Promise<unknown> => await Promise.resolve([]);

const noop = (): void => {
  // Intentional silence for console mocks.
};

void test("every system the store sells for has requirements from studio.json", () => {
  const keys = Object.keys(platforms).toSorted();
  assert.deepEqual(REQUIREMENTS.map((r) => r.platform).toSorted(), keys);
  assert.deepEqual([...STUDIO.store.storePlatforms].toSorted(), keys);
  for (const requirement of REQUIREMENTS) {
    assert.ok(requirement.details.length > 0, requirement.platform);
  }
});

void test("systems read macOS, Windows, then Linux", () => {
  assert.deepEqual(SYSTEM_NAMES, [
    PLATFORM_NAMES.macos,
    PLATFORM_NAMES.windows,
    PLATFORM_NAMES.linux,
  ]);
});

void test("the offer names only the systems the installers are tested on", () => {
  assert.match(SYSTEMS, /^macOS, Windows and /u);
  assert.ok(SYSTEMS.includes(PLATFORM_NAMES.linux));
  assert.ok(
    !SYSTEMS.includes("Linux"),
    "Linux alone names distributions the build doesn't run on"
  );
});

void test("Linux names only the distributions the release loads on", () => {
  const { linux } = platforms;
  const names = [PLATFORM_NAMES.linux, PLATFORMS.linux];
  for (const distro of linux.runsOn) {
    for (const name of names) {
      assert.ok(name.includes(distro.name.replace(/ LTS$/u, "")), name);
    }
  }
  for (const distro of linux.doesNotRunOn) {
    for (const name of names) {
      assert.ok(!name.includes(distro.name.replace(/ LTS$/u, "")), name);
    }
  }
  const row = REQUIREMENTS.find((r) => r.platform === "linux");
  const details = row?.details ?? [];
  assert.ok(details.some((d) => d.includes(`glibc ${linux.glibc}`)));
  for (const distro of linux.doesNotRunOn) {
    assert.ok(
      details.some((d) => d.includes(distro.name)),
      distro.name
    );
  }
});

void test("the tested hosts name every runner release.yml tests on", () => {
  const hosts = testedHosts(PRODUCTS_BY_SLUG["pole-field"]).join(" ");
  for (const { runner } of Object.values(platforms)) {
    const name = RUNNER_NAMES[runner];
    assert.ok(name, `RUNNER_NAMES needs a name for ${runner}`);
    assert.ok(hosts.includes(name), runner);
  }
  assert.ok(hosts.includes("Ableton Live 12 on macOS"));
  assert.ok(
    !testedHosts(PRODUCTS_BY_SLUG.ligature).join(" ").includes("Ableton"),
    "a host is named only where a demo was recorded in it"
  );
});

void test("no page or library spells out a system version studio.json holds", () => {
  const versions: string[] = [
    `macOS ${platforms.macos.minimum}`,
    `Windows ${platforms.windows.minimum}`,
    platforms.linux.glibc,
    ...platforms.linux.runsOn.map((d) => d.image.split(":")[1] ?? d.image),
  ];
  for (const file of [
    ...sources(path.join(web, "app")),
    ...sources(path.join(web, "lib")),
  ]) {
    if (file.endsWith(path.join("lib", "requirements.ts"))) {
      continue;
    }
    const text = readFileSync(file, "utf-8");
    for (const version of versions) {
      assert.ok(
        !text.includes(version),
        `${file} spells out "${version}": read it from studio.json's platforms`
      );
    }
  }
});

void test("known issues are the plug-in's own and the studio-wide ones, never pull requests", () => {
  const rows = [
    { html_url: "https://x/1", title: "Pole Field clicks on bypass" },
    { html_url: "https://x/2", title: "Tract Form drops notes" },
    { html_url: "https://x/3", title: "Installers fail on a full disk" },
    {
      html_url: "https://x/4",
      pull_request: {},
      title: "Pole Field: fix clicks",
    },
  ];
  assert.deepEqual(
    knownIssuesOf(PRODUCTS_BY_SLUG["pole-field"], rows).map((i) => i.url),
    ["https://x/1", "https://x/3"]
  );
  assert.throws(() => knownIssuesOf(PRODUCTS_BY_SLUG["pole-field"], {}));
});

void test("macOS install notes explain format customization and how to uninstall bundles", () => {
  const source = readFileSync(
    path.join(web, "app", "install-notes.tsx"),
    "utf-8"
  );
  assert.match(source, /Customize/u);
  assert.match(source, /\/Library\/Audio\/Plug-Ins\/Components/u);
  assert.match(source, /\/Library\/Audio\/Plug-Ins\/VST3/u);
  assert.match(source, /\/Applications/u);
  assert.match(source, /\/Library\/Application Support\/Human Being Audio/u);
  assert.match(source, /uninstall/iu);
});

void test("an unreadable issue list is unknown, not empty", async (t) => {
  t.mock.method(console, "error", noop);
  assert.equal(
    await readKnownIssues(PRODUCTS_BY_SLUG["pole-field"], failing),
    null
  );
  assert.deepEqual(
    await readKnownIssues(PRODUCTS_BY_SLUG["pole-field"], empty),
    []
  );
});
