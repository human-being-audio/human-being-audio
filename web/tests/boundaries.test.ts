import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

import { BROWSER_FETCH, EFFECT_ONLY } from "../oxlint.config.ts";
import { importClosure } from "./imports.ts";

// web/ has three kinds of code. lib/ is plain TypeScript that runs anywhere, the browser and the
// release scripts included. server/ is Effect: config, the runtime, a service per vendor, the
// programs. app/ is pages and routes, which run those programs only through server/runtime.ts.
const web = fileURLToPath(new URL("..", import.meta.url));

const OUTSIDE = new Set([
  ".next",
  "node_modules",
  "playwright-report",
  "public",
  "test-results",
]);

const sources = (folder: string): string[] =>
  readdirSync(path.join(web, folder), { withFileTypes: true }).flatMap(
    (entry) => {
      const relative = path.join(folder, entry.name);
      if (entry.isDirectory()) {
        return OUTSIDE.has(entry.name) ? [] : sources(relative);
      }
      return /\.tsx?$/u.test(entry.name) ? [path.join(web, relative)] : [];
    }
  );

const fromWeb = (file: string) => path.relative(web, file);

const under = (folder: string, file: string) =>
  fromWeb(file).startsWith(`${folder}${path.sep}`);

const isClient = (file: string) =>
  /^\s*["']use client["']/u.test(readFileSync(file, "utf-8"));

// The lines of these files that match `pattern`, as "file:line: text". A comment line is not code.
const matching = (files: readonly string[], pattern: RegExp): string[] =>
  files.flatMap((file) =>
    readFileSync(file, "utf-8")
      .split("\n")
      .flatMap((line, index) =>
        pattern.test(line) && !/^\s*(?:\/\/|\*|\/\*)/u.test(line)
          ? [`${fromWeb(file)}:${index + 1}: ${line.trim()}`]
          : []
      )
  );

const isEffect = (specifier: string) =>
  /^(?:effect(?:\/|$)|@effect\/)/u.test(specifier);

const loadsEffect = (entries: readonly string[]) =>
  importClosure(entries)
    .filter(({ specifier, typeOnly }) => !typeOnly && isEffect(specifier))
    .map(({ file, specifier }) => `${path.relative(web, file)}: ${specifier}`);

void test("lib/ never loads Effect, so a page in the browser and a release script never carry it", () => {
  assert.deepEqual(
    loadsEffect(sources("lib")),
    [],
    "lib/ is plain TypeScript: put code that needs Effect in server/, or import only its types (import type)"
  );
});

void test('no "use client" file loads Effect, nor anything it imports', () => {
  const client = sources(".").filter(isClient);
  assert.ok(client.length > 3, "the client files were not found");
  assert.deepEqual(
    loadsEffect(client),
    [],
    "Effect in the browser costs every visitor its download: keep it in server/, and pass the browser plain values"
  );
});

void test('no "use client" file loads the product catalogue or studio.json, nor anything it imports', () => {
  const loads = importClosure(sources(".").filter(isClient))
    .filter(
      ({ specifier, typeOnly }) =>
        !typeOnly &&
        ["catalog.ts", "studio.json"].includes(path.basename(specifier))
    )
    .map(({ file, specifier }) => `${fromWeb(file)}: ${specifier}`);
  assert.deepEqual(
    loads,
    [],
    "studio.json and lib/catalog.ts hold every product, unlisted ones included, and the browser would download all of it: pass the values down as props, or keep what the browser needs in a file that doesn't import it (lib/arrangement.ts)"
  );
});

void test("every route(...) file follows the lint's Effect rules", () => {
  const listed = EFFECT_ONLY.map(
    (glob) =>
      new RegExp(
        `^${glob
          .split("**")
          .map((part) => part.replaceAll(".", "\\.").replaceAll("*", "[^/]*"))
          .join(".*")}$`,
        "u"
      )
  );
  const escaped = sources("app")
    .filter((file) => /\broute\(\s*["`]/u.test(readFileSync(file, "utf-8")))
    .map((file) => fromWeb(file).split(path.sep).join("/"))
    .filter((file) => !listed.some((glob) => glob.test(file)));
  assert.deepEqual(
    escaped,
    [],
    "add the route to EFFECT_ONLY in oxlint.config.ts, so the lint keeps its clock, network and errors in Effect"
  );
});

void test("the manual script loads no Effect", () => {
  assert.deepEqual(loadsEffect([path.join(web, "scripts/manual.ts")]), []);
});

void test("only server/runtime.ts, scripts and tests run an Effect", () => {
  const runs = sources(".")
    .filter((file) => {
      const relative = path.relative(web, file);
      return !(
        relative === path.join("server", "runtime.ts") ||
        relative.startsWith(`scripts${path.sep}`) ||
        relative.startsWith(`tests${path.sep}`)
      );
    })
    .filter((file) =>
      /\bEffect\.run[A-Z]|\bManagedRuntime\.make\b/u.test(
        readFileSync(file, "utf-8")
      )
    )
    .map((file) => path.relative(web, file));
  assert.deepEqual(
    runs,
    [],
    "a page awaits run(program) and a route handler is route(name, handler), both from server/runtime.ts, so every program runs on the one runtime with its services and logger"
  );
});

void test("the import walk finds Effect where it is loaded and only there", () => {
  const found = importClosure([path.join(web, "server/runtime.ts")]);
  assert.ok(
    found.some(({ specifier, typeOnly }) => !typeOnly && isEffect(specifier))
  );
  assert.ok(
    found.some(
      ({ file, specifier }) =>
        file.endsWith(path.join("server", "github.ts")) &&
        specifier === "effect/http"
    )
  );
});

// Where the environment may be read. Everything else on the server reads server/config.ts.
const READS_ENVIRONMENT = new Set(
  [
    "next.config.ts",
    "playwright.config.ts",
    "release/playwright.config.ts",
    "release/downloads.spec.ts",
    "server/config.ts",
  ].map((file) => path.join(...file.split("/")))
);

void test("process.env is read only by the configs, the release check and server/config.ts", () => {
  assert.deepEqual(
    matching(
      sources(".").filter(
        (file) =>
          !(under("tests", file) || READS_ENVIRONMENT.has(fromWeb(file)))
      ),
      /\bprocess\.env\b/u
    ),
    [],
    "declare the variable once in server/config.ts and read it there with Config; a page gets its value with run(...), and lib/ takes it as an argument"
  );
});

const ASSIGNS_GLOBALS =
  /\bglobal(?:This)?\.fetch\s*(?:=(?!=)|\?\?=|\|\|=)|\bprocess\.env\b(?:\.\w+|\[[^\]]*\])?\s*(?:=(?!=)|\?\?=|\|\|=)|\bdelete\s+process\.env\b|\bObject\.assign\(\s*(?:process\.env|global(?:This)?)\b|\b(?:Reflect\.(?:set|deleteProperty|defineProperty)|Object\.defineProperty|mock\.(?:method|property))\(\s*(?:process\.env\b|process\s*,\s*["']env["']|global(?:This)?\s*,\s*["']fetch["'])/u;

void test("no test assigns the global fetch or process.env", () => {
  for (const sample of [
    "globalThis.fetch = fake;",
    "process.env.POLAR_ACCESS_TOKEN = 'x';",
    'process.env["CI"] ??= "1";',
    "delete process.env.CI;",
    "Object.assign(process.env, variables);",
    't.mock.property(process, "env", {});',
    "global.fetch = fake;",
    "Object.assign(globalThis, { fetch: fake });",
    'Object.defineProperty(globalThis, "fetch", { value: fake });',
    't.mock.method(globalThis, "fetch", fake);',
  ]) {
    assert.match(sample, ASSIGNS_GLOBALS, "the check misses this assignment");
  }
  assert.deepEqual(
    matching(
      sources(".").filter(
        (file) => under("tests", file) && file !== import.meta.filename
      ),
      ASSIGNS_GLOBALS
    ),
    [],
    "a test that changes a global changes it for every test in its process: give the program fakeFetch(...) and environment({...}) from tests/effect.ts instead"
  );
});

void test("no isRecord is written outside tests/", () => {
  assert.deepEqual(
    matching(
      sources(".").filter((file) => !under("tests", file)),
      /\b(?:const|let|function)\s+is\w*Record\w*/u
    ),
    [],
    "read unknown input with a Schema in server/ (Schema.decodeUnknownEffect), where Predicate.isObject is also at hand; lib/ takes values already read"
  );
});

void test("nothing outside tests/ takes fetch as a default, or types its own fetch", () => {
  assert.deepEqual(
    matching(
      sources(".").filter((file) => !under("tests", file)),
      /\bFetchLike\b|=\s*(?:globalThis\.)?fetch\b(?!\s*\()/u
    ),
    [],
    "a vendor is a service on vendorClient (server/http.ts), and a variable is read in server/config.ts: a test fakes them with fakeFetch(...) and environment({...})"
  );
});

void test("nothing the server runs prints with console.log or console.error", () => {
  const server = sources(".").filter(
    (file) =>
      (under("lib", file) || under("server", file) || under("app", file)) &&
      !isClient(file)
  );
  assert.deepEqual(
    matching(server, /\bconsole\.(?:log|error)\b/u),
    [],
    "log with Effect.logError (or Effect.log) inside a program, so the line goes through the runtime's logger"
  );
});

void test("only browser code is let off the lint's fetch rule", () => {
  assert.ok(BROWSER_FETCH.length > 0);
  for (const file of BROWSER_FETCH) {
    assert.ok(
      isClient(path.join(web, file)),
      `${file} is in BROWSER_FETCH in oxlint.config.ts but is not a "use client" file: the server reaches a vendor through its service (server/http.ts)`
    );
  }
});
