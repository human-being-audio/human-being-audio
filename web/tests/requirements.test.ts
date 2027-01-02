import assert from "node:assert/strict";
import { existsSync, readdirSync, readFileSync, statSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

import listening from "../../film/series/listening.json" with { type: "json" };
import cuts from "../../film/series/takes/cuts.json" with { type: "json" };
import { PLATFORMS, PRODUCTS_BY_SLUG, STUDIO } from "../lib/catalog.ts";
import { plainText } from "../lib/inline.ts";
import { auType, installNotes } from "../lib/install-notes.ts";
import { knownIssuesOf } from "../lib/known-issues.ts";
import { PRODUCT_MEDIA } from "../lib/media.ts";
import {
  PLATFORM_NAMES,
  REQUIREMENTS,
  requirementsFor,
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

void test("the Windows requirement names the Windows 10 version the binaries need", () => {
  const windows = REQUIREMENTS.find((r) => r.platform === "windows");
  assert.equal(
    windows?.system,
    `Windows ${platforms.windows.minimum} or later`
  );
  assert.doesNotMatch(
    platforms.windows.minimum,
    /^10$/u,
    "JUCE runs on Windows 10 from a version on: factory/quality's platform rule says which"
  );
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

// A product's own CMake files, which say what its Audio Unit is and what draws its editor.
const cmakeOf = (slug: string): string => {
  const product = path.join(web, "../products", slug);
  return [product, path.join(product, "plugin"), path.join(product, "ui")]
    .map((folder) => path.join(folder, "CMakeLists.txt"))
    .filter((file) => existsSync(file))
    .map((file) => readFileSync(file, "utf-8"))
    .join("\n");
};

const AU_MAIN_TYPES: Record<string, string> = {
  kAudioUnitType_MIDIProcessor: "MIDI FX",
  kAudioUnitType_MusicDevice: "instrument",
  kAudioUnitType_MusicEffect: "Music Effect",
};

void test("the install notes name each Audio Unit as its build does", () => {
  for (const product of Object.values(PRODUCTS_BY_SLUG)) {
    const type = /\bAU_MAIN_TYPE\s+(?<type>\w+)/u.exec(cmakeOf(product.slug))
      ?.groups?.type;
    assert.ok(type !== undefined, `${product.slug} sets no AU_MAIN_TYPE`);
    assert.equal(
      auType(product),
      AU_MAIN_TYPES[type],
      `${product.slug} is built as ${type}: correct auType in lib/install-notes.ts, or a player looks for it in the wrong slot`
    );
  }
});

void test("only an editor Visage draws asks for its graphics", () => {
  for (const product of Object.values(PRODUCTS_BY_SLUG)) {
    const drawn = /\bhba_(?:studio_kit|visage_ui)\b/u.test(
      cmakeOf(product.slug)
    );
    for (const { details, platform } of requirementsFor(product)) {
      assert.equal(
        details.some((detail) =>
          detail.startsWith(`Draws with ${platforms[platform].graphics}`)
        ),
        drawn,
        `${product.slug} on ${platform}`
      );
    }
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
  assert.match(hosts, /editor footage/u);
  assert.doesNotMatch(hosts, /demo was recorded/u);
  const native = new Set([
    // The 3.0 film captures the editor in the snapshot harness.
    "livecut-redux",
    // Listening sessions use the plug-ins’ own editor snapshots, outside the live takes.
    ...listening,
    ...Object.entries(cuts)
      .filter(([, take]) => "native" in take && take.native)
      .map(([slug]) => slug),
  ]);
  for (const product of Object.values(PRODUCTS_BY_SLUG)) {
    assert.equal(
      testedHosts(product).join(" ").includes("Ableton"),
      PRODUCT_MEDIA[product.slug]?.video !== undefined &&
        !native.has(product.slug),
      `${product.slug}: a host is named only where the editor was recorded in it`
    );
  }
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

void test("known issues are the plug-in's own and the studio-wide ones", () => {
  const issues = [
    { title: "Pole Field clicks on bypass", url: "https://x/1" },
    { title: "Tract Form drops notes", url: "https://x/2" },
    { title: "Installers fail on a full disk", url: "https://x/3" },
  ];
  assert.deepEqual(
    knownIssuesOf(PRODUCTS_BY_SLUG["pole-field"], issues).map((i) => i.url),
    ["https://x/1", "https://x/3"]
  );
});

void test("archived names still count and Backplanes is distinct from Backplane", () => {
  const issues = [
    { title: "Ligature Link fails to pair", url: "https://x/1" },
    { title: "Backplanes fail to load", url: "https://x/2" },
    { title: "Backplane and Ligature: timing", url: "https://x/3" },
  ];
  const urls = (name: string) =>
    knownIssuesOf({ name }, issues).map((issue) => issue.url);
  assert.deepEqual(urls("Backplane"), ["https://x/2", "https://x/3"]);
  assert.deepEqual(urls("Pole Field"), ["https://x/2"]);
});

void test("macOS install notes explain format customization and how to uninstall bundles", () => {
  for (const product of [undefined, PRODUCTS_BY_SLUG.cutline]) {
    const macos = installNotes(product).find(({ id }) => id === "macos");
    assert.ok(macos !== undefined, "the install notes lost their macOS note");
    const text = macos.paragraphs.map(plainText).join("\n");
    assert.match(text, /Customize/u);
    assert.ok(
      text.includes("/Library/Application Support/Avid/Audio/Plug-Ins")
    );
    for (const note of installNotes(product)) {
      assert.equal(
        note.paragraphs.map(plainText).join(" ").includes("AAX Native"),
        note.id === "windows" || note.id === "macos"
      );
    }
    assert.match(text, /\/Library\/Audio\/Plug-Ins\/Components/u);
    assert.match(text, /\/Library\/Audio\/Plug-Ins\/VST3/u);
    assert.match(text, /\/Library\/Audio\/Plug-Ins\/CLAP/u);
    assert.match(text, /\/Applications/u);
    assert.match(text, /\/Library\/Application Support\/Human Being Audio/u);
    assert.match(text, /uninstall/iu);
    assert.doesNotMatch(
      text,
      / for [),]/u,
      "the note names an Audio Unit type no listed plug-in has"
    );
  }
  const cutline = installNotes(PRODUCTS_BY_SLUG.cutline)
    .flatMap(({ paragraphs }) => paragraphs.map(plainText))
    .join("\n");
  assert.match(cutline, /Audio Unit MIDI FX/u);
  assert.match(
    cutline,
    /\/Library\/Audio\/Plug-Ins\/Components\/Cutline\.component/u
  );
});

void test("the Ubuntu install note is the install.sh both Linux archives pack", () => {
  const release = path.join(web, "../factory/release");
  for (const script of ["linux.sh", "linux-bundle.sh"]) {
    assert.match(
      readFileSync(path.join(release, script), "utf-8"),
      /linux-install\.sh"? "\$root\/install\.sh"/u,
      `${script} no longer packs install.sh: change the Ubuntu install note in lib/install-notes.ts to match`
    );
  }
  const linux = installNotes().find(({ id }) => id === "linux");
  assert.ok(linux !== undefined, "the install notes lost their Ubuntu note");
  const text = linux.paragraphs.map(plainText).join("\n");
  assert.match(text, /\.\/install\.sh /u);
  assert.match(text, /\.\/install\.sh --uninstall/u);
  assert.match(text, /~\/\.clap/u);
  assert.doesNotMatch(
    text,
    /\bcopy\b/iu,
    "install.sh installs: the note must not send anyone to copy by hand"
  );
});

void test("testedHosts names the same pluginval strictness level as pluginval.sh", () => {
  const script = readFileSync(
    path.join(web, "../factory/release/pluginval.sh"),
    "utf-8"
  );
  const level = /--strictness-level\s+(?<n>\d+)/u.exec(script)?.groups?.n;
  assert.ok(level !== undefined, "pluginval.sh lost --strictness-level");
  assert.match(
    testedHosts(PRODUCTS_BY_SLUG["pole-field"]).join(" "),
    new RegExp(`pluginval at strictness ${level}\\b`, "u")
  );
});
