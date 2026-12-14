import { recommended } from "@effect/tsgo/oxlint-presets";
import { defineConfig } from "oxlint";
import core from "ultracite/oxlint/core";
import next from "ultracite/oxlint/next";
import playwright from "ultracite/oxlint/playwright";
import react from "ultracite/oxlint/react";

// Code that is all Effect reaches the outside world only through its services: the HTTP client, the
// Clock, the logger, Config. A route under app/api joins this list once it is a route(...) handler.
const EFFECT_ONLY = [
  "server/**",
  "app/api/checkout/route.ts",
  "app/api/email/*/route.ts",
  "app/api/store/route.ts",
];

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
      files: EFFECT_ONLY,
      rules: {
        ...Object.fromEntries(
          [
            "crypto-random-uuid",
            "global-console",
            "global-date",
            "global-fetch",
            "global-json",
            "global-random",
            "global-timers",
            "process-env",
          ].flatMap((rule) => [
            [`effecttsgo/${rule}`, "error"],
            [`effecttsgo/${rule}-in-effect`, "error"],
          ])
        ),
        "effecttsgo/async-function": "error",
        "effecttsgo/new-promise": "error",
        // A Promise here is a vendor's, handed to Effect.tryPromise as a plain thunk.
        "typescript/promise-function-async": "off",
      },
    },
    {
      // Where Effects become the Promises Next awaits.
      files: ["server/runtime.ts"],
      rules: { "effecttsgo/async-function": "off" },
    },
  ],
});
