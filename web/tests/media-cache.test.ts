import assert from "node:assert/strict";
import { readdirSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

import { MEDIA_FILE_TYPES, mediaCacheRule } from "../lib/media-cache.ts";
import nextConfig from "../next.config.ts";

const publicDir = fileURLToPath(new URL("../public", import.meta.url));

void test("every kind of file in public/ is kept by the media cache rule", () => {
  const types = new Set<string>(MEDIA_FILE_TYPES);
  const missing = readdirSync(publicDir, {
    recursive: true,
    withFileTypes: true,
  })
    .filter((entry) => entry.isFile())
    .map((entry) => path.extname(entry.name).slice(1).toLowerCase())
    .filter((type) => !types.has(type));
  assert.deepEqual(
    [...new Set(missing)],
    [],
    "add the file type to MEDIA_FILE_TYPES in lib/media-cache.ts, so browsers keep it instead of asking for it again on every page"
  );
});

void test("next.config serves the media cache rule", async () => {
  const rules = (await nextConfig.headers?.()) ?? [];
  assert.ok(rules.includes(mediaCacheRule));
});
