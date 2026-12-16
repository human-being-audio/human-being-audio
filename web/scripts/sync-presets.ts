import { writeFileSync } from "node:fs";
import path from "node:path";

import { RELEASED_SLUGS } from "../lib/catalog.ts";
import { readBank } from "./preset-banks.ts";

const outPath = path.resolve(
  import.meta.dirname,
  "..",
  "lib",
  "factory-presets.json"
);

const banks = Object.fromEntries(
  RELEASED_SLUGS.map((slug) => [slug, readBank(slug)])
);

writeFileSync(outPath, `${JSON.stringify(banks, null, 2)}\n`, "utf-8");
const total = Object.values(banks).reduce((sum, bank) => sum + bank.total, 0);
console.log(
  `Wrote ${RELEASED_SLUGS.length} factory preset banks (${total} presets) to web/lib/factory-presets.json`
);
