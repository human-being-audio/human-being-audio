import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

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
  const client = sources(".").filter((file) =>
    /^\s*["']use client["']/u.test(readFileSync(file, "utf-8"))
  );
  assert.ok(client.length > 3, "the client files were not found");
  assert.deepEqual(
    loadsEffect(client),
    [],
    "Effect in the browser costs every visitor its download: keep it in server/, and pass the browser plain values"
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
