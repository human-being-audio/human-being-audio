import type { ProductSlug } from "./catalog.ts";

// What /how-we-build reports of the repository, read from it when the site is built
// (lib/evidence-fs.ts). The parsers here take the files' text, so tests can hold them to fixtures.

export interface Validator {
  version: string;
  strictness?: number;
}

export interface TestCounts {
  // Catch2 TEST_CASEs in the plug-in's tests/ folder.
  cases: number;
  // Those tagged [truth] or kept in a *Truth* file: what the editor draws or forecasts, measured
  // against what the engine plays.
  truth: number;
  // Those whose names say they null; those tagged [timing] or [benchmark], the tags that keep
  // clock-measured tests out of sanitizer runs; those tagged [fuzz] or named for fuzzing.
  nulls: number;
  speed: number;
  fuzz: number;
  // Scripted editor sessions in tests/ui/scripts, each run as a test.
  scripts: number;
}

export interface Evidence {
  pluginval: Validator;
  clapValidator: Validator;
  sharedTests: number;
  products: ReadonlyMap<ProductSlug, TestCounts>;
  // Each shared DSP header in SHARED_CREDITS and the plug-ins whose sources include it.
  headerUsers: Record<string, ProductSlug[]>;
}

export const parsePluginval = (script: string): Validator => {
  const version = /^version=(?<v>\S+)$/mu.exec(script)?.groups?.v;
  const levels = [...script.matchAll(/--strictness-level (?<n>\d+)/gu)].map(
    (match) => Number(match.groups?.n)
  );
  const [strictness] = levels;
  if (
    version === undefined ||
    strictness === undefined ||
    levels.some((level) => level !== strictness)
  ) {
    throw new Error(
      "factory/release/pluginval.sh must set version= and run every check at one --strictness-level"
    );
  }
  return { strictness, version };
};

export const parseClapValidator = (script: string): Validator => {
  const version = /^version=(?<v>\S+)$/mu.exec(script)?.groups?.v;
  if (version === undefined) {
    throw new Error("factory/release/clap-validator.sh must set version=");
  }
  return { version };
};

// A test case's name, then its tags up to the closing parenthesis, on whatever lines they sit.
const TEST_CASE =
  /^\s*TEST_CASE\s*\(\s*"(?<name>(?:[^"\\]|\\.)*)"(?<rest>[^)]*)\)/gmu;
const NULLS = /\bnull/iu;
const SPEED_TAGS = ["[timing]", "[benchmark]"] as const;
const FUZZ = /\bfuzz|adversarial/iu;

// Counts the test cases in one plug-in's test sources (everything but the scripts).
export interface TestSource {
  file: string;
  text: string;
}

export const countTests = (
  sources: readonly TestSource[],
  scripts: number
): TestCounts => {
  const counts: TestCounts = {
    cases: 0,
    fuzz: 0,
    nulls: 0,
    scripts,
    speed: 0,
    truth: 0,
  };
  for (const { file, text } of sources) {
    const truthFile = /Truth[^/\\]*$/u.test(file);
    for (const match of text.matchAll(TEST_CASE)) {
      const name = match.groups?.name ?? "";
      const rest = match.groups?.rest ?? "";
      counts.cases += 1;
      counts.truth += truthFile || rest.includes("[truth]") ? 1 : 0;
      counts.nulls += NULLS.test(name) ? 1 : 0;
      counts.speed += SPEED_TAGS.some((tag) => rest.includes(tag)) ? 1 : 0;
      counts.fuzz += rest.includes("[fuzz]") || FUZZ.test(name) ? 1 : 0;
    }
  }
  return counts;
};

export const includesHeader = (source: string, header: string): boolean =>
  source.includes(`#include "hba/dsp/${header}"`) ||
  source.includes(`#include <hba/dsp/${header}>`);
