import { recommended } from "@effect/tsgo/oxlint-presets";
import { defineConfig } from "oxlint";
import core from "ultracite/oxlint/core";
import next from "ultracite/oxlint/next";
import playwright from "ultracite/oxlint/playwright";
import react from "ultracite/oxlint/react";

// Code that is all Effect reads the time, the environment and the network through its services (the
// Clock, Config, the HTTP client) and writes through the logger. A route joins this list once it
// is a route(...) handler.
export const EFFECT_ONLY = [
  "server/**",
  "app/api/checkout/route.ts",
  "app/api/csp-report/route.ts",
  "app/api/email/*/route.ts",
  "app/api/store/route.ts",
  "app/press/*/*/route.ts",
];

// The browser code that fetches with the page's own fetch, which no Effect service stands for. Only
// a "use client" file belongs here (tests/boundaries.test.ts).
export const BROWSER_FETCH = [
  "app/email-signup-form.tsx",
  "app/learn/player.tsx",
  "app/research/breakbone/listening-bench.tsx",
];

const twins = (rules: readonly string[]) =>
  Object.fromEntries(
    rules.flatMap((rule) => [
      [`effecttsgo/${rule}`, "error" as const],
      [`effecttsgo/${rule}-in-effect`, "error" as const],
    ])
  );

export default defineConfig({
  env: core.env,
  extends: [core, react, next, playwright, recommended],
  ignorePatterns: [
    ...core.ignorePatterns,
    "playwright-report",
    "test-results",
    "public",
  ],
  options: {
    denyWarnings: true,
    reportUnusedDisableDirectives: "error",
    typeAware: true,
    typeCheck: true,
  },
  // The language's own arrays, strings, records and numbers read better than Effect's.
  rules: {
    "effecttsgo/prefer-effect-array": "off",
    "effecttsgo/prefer-effect-number": "off",
    "effecttsgo/prefer-effect-record": "off",
    "effecttsgo/prefer-effect-string": "off",
  },
  overrides: [
    {
      // Effect's own idioms, which these rules misread: a program is an anonymous generator, a
      // service and its errors are classes beside each other, and Schema.TaggedError<E>()(…) makes
      // a class rather than throwing one.
      files: ["server/**", "tests/**"],
      rules: {
        "eslint/func-names": "off",
        "eslint/max-classes-per-file": "off",
        "unicorn/throw-new-error": "off",
      },
    },
    {
      // Everything the server runs reads the environment through server/config.ts and reaches a
      // vendor through its service.
      files: ["lib/**", "app/**"],
      rules: twins(["global-fetch", "process-env"]),
    },
    {
      files: BROWSER_FETCH,
      rules: {
        "effecttsgo/global-fetch": "off",
        "effecttsgo/global-fetch-in-effect": "off",
      },
    },
    {
      files: EFFECT_ONLY,
      rules: {
        ...twins([
          "crypto-random-uuid",
          "global-console",
          "global-date",
          "global-fetch",
          "global-json",
          "global-random",
          "global-timers",
          "process-env",
        ]),
        "effecttsgo/async-function": "error",
        "effecttsgo/new-promise": "error",
        // A Promise here is a vendor's, handed to Effect.tryPromise as a plain thunk.
        "typescript/promise-function-async": "off",
        // It asks for async/await, which Effect code has no use for: Effect.catch((error) => ...).
        "promise/prefer-await-to-callbacks": "off",
        // Effect.forEach(items, f) and Option.flatMap(option, f) take their data first, not a thisArg.
        "unicorn/no-array-method-this-argument": "off",
        // A Schema and its type share a name (const X = Schema...; type X = typeof X.Type), and
        // TypeScript itself refuses a real redeclaration.
        "eslint/no-redeclare": "off",
      },
    },
    {
      // Where Effects become the Promises Next awaits.
      files: ["server/runtime.ts"],
      rules: { "effecttsgo/async-function": "off" },
    },
  ],
});
