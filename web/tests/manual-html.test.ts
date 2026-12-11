import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { existsSync, mkdtempSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import path from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

import {
  isProductSlug,
  PRODUCT_SLUGS,
  PRODUCTS_BY_SLUG,
  STAGES,
  STUDIO,
} from "../lib/catalog.ts";
import { plainText } from "../lib/inline.ts";
import type { ManualDocument } from "../lib/manual-document.ts";
import { manualDocument } from "../lib/manual-document.ts";
import { manualHtml } from "../lib/manual-html.ts";
import { MANUALS, manualPath, PARAMETER_REFERENCES } from "../lib/manuals.ts";

// The manual every installer carries, so a player has it offline (factory/release/release.py manual).
const web = fileURLToPath(new URL("..", import.meta.url));
const repo = path.join(web, "..");
const VERSION = "9.8.7";
const OWN = { newest: false, version: VERSION };
const NEWEST = { newest: true, version: VERSION };

const escape = (text: string): string =>
  text
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;")
    .replaceAll("'", "&#39;");

// Every word of a document, and every link it makes, as the HTML must hold them.
const words = (value: unknown, key = ""): string[] => {
  if (typeof value === "string") {
    if (key === "id" || key === "slug") {
      return [];
    }
    if (key === "href") {
      return [
        `href="${escape(value.startsWith("/") ? `${STUDIO.website}${value}` : value)}"`,
      ];
    }
    return [escape(value)];
  }
  if (Array.isArray(value)) {
    return value.flatMap((item) => words(item, key));
  }
  if (typeof value === "object" && value !== null) {
    return Object.entries(value).flatMap(([name, item]) => words(item, name));
  }
  return [];
};

void test("every released plug-in in studio.json has what its manual is written from", () => {
  const released = [...STAGES].filter(([, stage]) => stage === undefined);
  for (const [slug] of released) {
    const todo = `${slug} is released, so it ships a manual in every installer: give it products/${slug}/docs/parameters.json (its parameter test writes it), web/lib/manuals/${slug}.ts, both registered in web/lib/manuals.ts (PARAMETER_REFERENCES and MANUALS), and its entry in web/lib/catalog.ts`;
    assert.ok(isProductSlug(slug), todo);
    assert.ok(
      existsSync(path.join(repo, "products", slug, "docs/parameters.json")),
      todo
    );
    assert.ok(existsSync(path.join(web, "lib/manuals", `${slug}.ts`)), todo);
    assert.ok(PARAMETER_REFERENCES[slug] !== undefined, todo);
    assert.ok(MANUALS[slug] !== undefined, todo);
    assert.ok(PRODUCTS_BY_SLUG[slug] !== undefined, todo);
  }
});

void test("an installer's manual holds every word and link of the website's, and names its version", () => {
  for (const slug of PRODUCT_SLUGS) {
    const html = manualHtml(slug, OWN);
    const document: ManualDocument = manualDocument(slug, OWN);
    const tagged = document.reference.sections.some(({ parameters }) =>
      parameters.some(({ automatable }) => !automatable)
    );
    // The no-automation tag shows only on a parameter the host cannot automate, on the website as here.
    const shown = tagged
      ? document
      : {
          ...document,
          reference: { ...document.reference, noAutomation: undefined },
        };
    for (const word of words(shown)) {
      assert.ok(html.includes(word), `${slug}'s packaged manual lacks ${word}`);
    }
    const { name } = PRODUCTS_BY_SLUG[slug];
    assert.ok(html.includes(`<title>${name} ${VERSION} manual · `));
    assert.ok(
      html.includes(`href="${STUDIO.website}${manualPath(slug)}"`),
      `${slug}'s packaged manual must link its newest copy`
    );
    assert.ok(
      html.includes(`tree/${slug}/v${VERSION}/products/${slug}`),
      `${slug}'s packaged manual must link the source it was released from`
    );
    for (const parameter of PARAMETER_REFERENCES[slug].parameters) {
      assert.ok(
        html.includes(`<tr id="param-${parameter.id}">`),
        `${slug}'s packaged manual lacks ${parameter.id}`
      );
    }
  }
  const site = manualDocument("remanence");
  assert.equal(site.packaged, undefined);
  assert.ok(
    JSON.stringify(site.install.closing).includes(
      `tree/main/products/remanence`
    )
  );
});

void test("only an installer's copy says where installers put it, which is false of releases before it", () => {
  for (const slug of PRODUCT_SLUGS) {
    const { packaged } = manualDocument(slug, OWN);
    assert.ok(packaged !== undefined);
    const installed = escape(plainText(packaged.installed).slice(0, 40));
    assert.ok(manualHtml(slug, OWN).includes(installed), slug);
    assert.ok(
      !manualHtml(slug).includes(installed),
      `${slug}'s web manual says what only an installer's copy may: ${installed}`
    );
    assert.ok(!manualHtml(slug).includes('class="edition"'), slug);
  }
});

void test("a copy written from newer sources than the version it installs does not claim to be that version's", () => {
  for (const slug of PRODUCT_SLUGS) {
    const { name } = PRODUCTS_BY_SLUG[slug];
    const html = manualHtml(slug, NEWEST);
    assert.ok(html.includes(`<title>${escape(name)} manual · `), slug);
    assert.ok(!html.includes(`${escape(name)} ${VERSION} manual`), slug);
    assert.ok(!html.includes("came with"), slug);
    assert.ok(
      html.includes(
        escape(
          `This copy describes ${name} as it stood when this installer was built, so it may differ from ${name} ${VERSION}, the version the installer holds.`
        )
      ),
      slug
    );
    assert.ok(
      html.includes(`href="${STUDIO.website}${manualPath(slug)}"`),
      slug
    );
    // The source link is the installed version's, whose release tagged it.
    assert.ok(html.includes(`tree/${slug}/v${VERSION}/products/${slug}`), slug);
  }
});

// Installers carry the manual, not the product's README, so the people running a plug-in learn its credits
// and the licences of what it is built from there.
void test("a README's credits reach the manual", () => {
  const heading = /^## (?:Credits|Acknowledg\w*|Thanks|Third[- ]party\b.*)$/imu;
  for (const slug of PRODUCT_SLUGS) {
    const readme = path.join(repo, "products", slug, "README.md");
    if (!existsSync(readme)) {
      continue;
    }
    const text = readFileSync(readme, "utf-8");
    const found = heading.exec(text);
    if (found === null) {
      continue;
    }
    const todo = `products/${slug}/README.md has a ${found[0].slice(3)} section; installers carry the manual, not the README: put it in \`credits\` in web/lib/manuals/${slug}.ts`;
    const { credits } = manualDocument(slug);
    assert.ok(credits !== undefined && credits.body.length > 0, todo);
    const written = credits.body.map(plainText).join("\n");
    const section = text.slice(found.index).split(/^## /mu)[1] ?? "";
    for (const { groups } of section.matchAll(/\*\*(?<name>[^*]+)\*\*/gu)) {
      assert.ok(
        written.includes(groups?.name ?? ""),
        `${todo} (${groups?.name})`
      );
    }
  }
  const livecut = (manualDocument("livecut-redux").credits?.body ?? [])
    .map(plainText)
    .join("\n");
  for (const credit of [
    "Remy Muller",
    "GPL v2 or later",
    "Nick Collins",
    "Livecut-GUI 0.1",
    "Inter",
    "AGPLv3",
    "VST3 SDK is MIT-licensed",
  ]) {
    assert.ok(
      livecut.includes(credit),
      `Livecut Redux's credits lack ${credit}`
    );
  }
});

void test("an installer's manual opens offline and fetches nothing", () => {
  for (const slug of PRODUCT_SLUGS) {
    const html = manualHtml(slug, OWN);
    assert.match(
      html,
      /<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'">/u
    );
    for (const pattern of [
      /\ssrc=/u,
      /<link\b/u,
      /<script\b/u,
      /<img\b/u,
      /@import/u,
      /url\(/u,
    ]) {
      assert.doesNotMatch(html, pattern, `${slug}'s manual loads something`);
    }
    for (const { groups } of html.matchAll(/href="(?<href>[^"]*)"/gu)) {
      const href = groups?.href ?? "";
      assert.match(
        href,
        /^(?:#|https:\/\/)/u,
        `${slug}'s manual has a link that leads nowhere once installed: ${href}`
      );
    }
    const fragments = new Set(
      [...html.matchAll(/\sid="(?<id>[^"]+)"/gu)].map(
        ({ groups }) => groups?.id
      )
    );
    for (const { groups } of html.matchAll(/href="#(?<target>[^"]+)"/gu)) {
      const target = groups?.target ?? "";
      assert.ok(fragments.has(target), `${slug}'s manual links #${target}`);
    }
  }
});

void test("the website's manual page shows only the document's words", () => {
  const page = readFileSync(
    path.join(web, "app/plugins/[slug]/manual/page.tsx"),
    "utf-8"
  );
  assert.match(page, /manualDocument\(slug\)/u);
  for (const helper of [
    "MANUALS",
    "PARAMETER_REFERENCES",
    "kitSections",
    "quickStartFor",
    "describe",
    "rangeText",
    "referenceSections",
    "installNotes",
    "REQUIREMENTS",
  ]) {
    assert.doesNotMatch(
      page,
      new RegExp(`\\b${helper}\\b`, "u"),
      `the manual page must take its words from lib/manual-document.ts, which installers print too, not ${helper}`
    );
  }
  const prose = [...page.matchAll(/>(?<text>[^<>{}]*[A-Za-z][^<>{}]*)</gu)].map(
    ({ groups }) => groups?.text.trim()
  );
  assert.deepEqual(
    prose,
    [],
    "words written into the manual page would be missing from the installers' copy: put them in lib/manual-document.ts"
  );
});

// What a release runs: plain Node, without web/node_modules.
void test("the manual script runs on plain Node and writes the packaged manual", () => {
  const script = path.join(web, "scripts/manual.ts");
  const seen = new Set<string>();
  const visit = (file: string): void => {
    if (seen.has(file)) {
      return;
    }
    seen.add(file);
    const source = readFileSync(file, "utf-8");
    for (const { groups } of source.matchAll(
      /^(?:import|export)\s+(?<kind>type\s+)?[^;]*?from\s+"(?<specifier>[^"]+)"/gmu
    )) {
      const kind = groups?.kind;
      const specifier = groups?.specifier ?? "";
      if (kind !== undefined || specifier.startsWith("node:")) {
        continue;
      }
      assert.ok(
        specifier.startsWith("."),
        `${path.relative(web, file)} imports ${specifier}, which a release, having no web/node_modules, cannot load`
      );
      if (specifier.endsWith(".ts")) {
        visit(path.resolve(path.dirname(file), specifier));
      }
    }
  };
  visit(script);
  assert.ok(seen.size > 5);

  const folder = mkdtempSync(path.join(tmpdir(), "manual-"));
  try {
    const out = path.join(folder, "Remanence manual.html");
    execFileSync(process.execPath, [script, "remanence", VERSION, out]);
    assert.equal(readFileSync(out, "utf-8"), manualHtml("remanence", OWN));
    execFileSync(process.execPath, [
      script,
      "remanence",
      VERSION,
      out,
      "--newest",
    ]);
    assert.equal(readFileSync(out, "utf-8"), manualHtml("remanence", NEWEST));
    const other = path.join(folder, "other.html");
    for (const args of [
      ["not-a-plug-in", VERSION, other],
      ["remanence", "v1", other],
      ["remanence", VERSION],
      ["remanence", VERSION, other, "--latest"],
    ]) {
      assert.throws(
        () =>
          execFileSync(process.execPath, [script, ...args], { stdio: "pipe" }),
        `manual.ts ${args.join(" ")} must fail`
      );
    }
    assert.ok(!existsSync(other));
  } finally {
    rmSync(folder, { force: true, recursive: true });
  }
});
