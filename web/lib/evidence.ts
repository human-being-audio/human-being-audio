import type { ProductSlug } from "./catalog.ts";

// What /how-we-build reports of the repository, read from it when the site is built
// (lib/evidence-fs.ts). The parsers here take the files' text, so tests can hold them to fixtures.

export interface Validator {
  version: string;
  strictness?: number;
}

export interface TestCounts {
  // Catch2 TEST_CASEs in the plug-in's tests/ folder, a shared test macro's counted as the cases
  // it expands to.
  cases: number;
  // Those tagged [truth] or kept in a *Truth* file: what the editor draws or forecasts, measured
  // against what the engine plays.
  truth: number;
  // Those whose names say they null; those that measure elapsed time; those tagged [fuzz] or
  // named for fuzzing.
  nulls: number;
  speed: number;
  fuzz: number;
  // Scripted editor sessions in tests/ui/scripts or tests driving a JUCE editor directly.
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
const FUZZ = /\bfuzz|adversarial/iu;
// What factory/quality/repo_rules.py's clock_test_gaps calls measuring elapsed time: a test whose
// body reads the clock and takes a duration. A tag can't say it: Livecut Redux's [timing] tests
// hold cuts to the host's grid.
const CLOCK_READ = /\b(?:steady_clock|high_resolution_clock)\s*::\s*now\b/u;
const ELAPSED = /\bduration\s*<\s*double\b/u;
// Strings are kept, so a "//" in a test's name is not a comment.
const COMMENT_OR_STRING =
  /(?<string>"(?:[^"\\\n]|\\.)*"|'(?:[^'\\\n]|\\.)*')|\/\/[^\n]*|\/\*[\s\S]*?\*\//gu;

const withoutComments = (text: string): string =>
  text.replaceAll(
    COMMENT_OR_STRING,
    (match, string?: string) => string ?? match.replaceAll(/[^\n]/gu, " ")
  );

// The macros a test header defines that expand to TEST_CASEs, with how many each makes.
const DEFINE = /^#\s*define\s+(?<name>\w+)\((?<body>(?:[^\n]*\\\n)*[^\n]*)/gmu;

export const testMacros = (
  headers: readonly string[]
): ReadonlyMap<string, number> =>
  new Map(
    headers.flatMap((header) =>
      [...withoutComments(header).matchAll(DEFINE)].flatMap(({ groups }) => {
        const made = groups?.body.match(/\bTEST_CASE\s*\(/gu)?.length ?? 0;
        return made > 0 && groups !== undefined ? [[groups.name, made]] : [];
      })
    )
  );

// Counts the test cases in one plug-in's test sources (everything but the scripts).
export interface TestSource {
  file: string;
  text: string;
}

const drivesEditor = (body: string, tags: string): boolean =>
  body.includes(".createEditor()") &&
  // Afterbar's controls sit inside zones: its tests find them with byId.
  (body.includes("findChildWithID") || body.includes("byId(")) &&
  !tags.includes("[.");

export const countTests = (
  sources: readonly TestSource[],
  scripts: number,
  macros: ReadonlyMap<string, number> = new Map()
): TestCounts => {
  const counts: TestCounts = {
    cases: 0,
    fuzz: 0,
    nulls: 0,
    scripts,
    speed: 0,
    truth: 0,
  };
  const uses = [...macros].map(([name, made]) => ({
    made,
    use: new RegExp(String.raw`^\s*${name}\s*\(`, "gmu"),
  }));
  for (const { file, text } of sources) {
    const code = withoutComments(text);
    const truthFile = /Truth[^/\\]*$/u.test(file);
    const matches = [...code.matchAll(TEST_CASE)];
    for (const [index, match] of matches.entries()) {
      const name = match.groups?.name ?? "";
      const rest = match.groups?.rest ?? "";
      const body = code.slice(
        match.index + match[0].length,
        matches[index + 1]?.index ?? code.length
      );
      counts.cases += 1;
      counts.scripts += Number(drivesEditor(body, rest));
      counts.truth += truthFile || rest.includes("[truth]") ? 1 : 0;
      counts.nulls += NULLS.test(name) ? 1 : 0;
      counts.speed += CLOCK_READ.test(body) && ELAPSED.test(body) ? 1 : 0;
      counts.fuzz += rest.includes("[fuzz]") || FUZZ.test(name) ? 1 : 0;
    }
    for (const { made, use } of uses) {
      counts.cases += made * (code.match(use)?.length ?? 0);
    }
  }
  return counts;
};

export const includesHeader = (source: string, header: string): boolean =>
  source.includes(`#include "hba/dsp/${header}"`) ||
  source.includes(`#include <hba/dsp/${header}>`);
