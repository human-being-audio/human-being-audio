import assert from "node:assert/strict";
import { test } from "node:test";

import type { Effect } from "effect";
import { Layer, Option, Redacted } from "effect";

import { SIGNING_SECRET_MIN } from "../lib/email-list.ts";
import {
  emailListConfig,
  githubConfig,
  polarConfig,
  siteConfig,
  sourceRevision,
} from "../server/config.ts";
import { capturedLogs, environment, runWith } from "./effect.ts";

const read = async <A, E>(
  group: Effect.Effect<A, E>,
  variables: Record<string, string>
) => {
  const logs = capturedLogs();
  const value = await runWith(
    Layer.merge(environment(variables), logs.layer),
    group
  );
  return { logs: logs.logs, value };
};

const secret = (value: Option.Option<Redacted.Redacted>) =>
  value.pipe(Option.map(Redacted.value));

void test("Polar: no token sells nothing, any POLAR_SERVER but production is the sandbox, and a malformed map is no map", async () => {
  const cases: [Record<string, string>, string, Record<string, string>][] = [
    [{}, "sandbox", {}],
    [
      { POLAR_ACCESS_TOKEN: "", POLAR_PRODUCT_IDS: "", POLAR_SERVER: "" },
      "sandbox",
      {},
    ],
    [{ POLAR_ACCESS_TOKEN: "  ", POLAR_SERVER: "Production" }, "sandbox", {}],
    [
      { POLAR_ACCESS_TOKEN: "polar", POLAR_SERVER: "production" },
      "production",
      {},
    ],
    [
      { POLAR_PRODUCT_IDS: '{"pole-field":"p1","edition-2026":"e1"}' },
      "sandbox",
      { "edition-2026": "e1", "pole-field": "p1" },
    ],
    [{ POLAR_PRODUCT_IDS: "not json" }, "sandbox", {}],
    [{ POLAR_PRODUCT_IDS: '{"pole-field":1}' }, "sandbox", {}],
    [{ POLAR_PRODUCT_IDS: '["p1"]' }, "sandbox", {}],
  ];
  for (const [variables, server, productIds] of cases) {
    // oxlint-disable-next-line no-await-in-loop -- one environment at a time
    const { value, logs } = await read(polarConfig, variables);
    const token = variables.POLAR_ACCESS_TOKEN ?? "";
    assert.deepEqual(
      secret(value.token),
      token.length > 0 ? Option.some(token) : Option.none(),
      JSON.stringify(variables)
    );
    assert.equal(value.server, server, JSON.stringify(variables));
    assert.deepEqual(value.productIds, productIds, JSON.stringify(variables));
    const ids = variables.POLAR_PRODUCT_IDS ?? "";
    assert.equal(
      logs.length,
      ids.length > 0 && Object.keys(value.productIds).length === 0 ? 1 : 0,
      `a malformed POLAR_PRODUCT_IDS is logged once: ${JSON.stringify(variables)}`
    );
  }
});

const LIST: Record<string, string> = {
  CRON_SECRET: "cron",
  EMAIL_FROM: "Human Being Audio <news@example.test>",
  EMAIL_SIGNING_SECRET: "s".repeat(SIGNING_SECRET_MIN),
  POLAR_ACCESS_TOKEN: "polar",
  RESEND_API_KEY: "re_key",
  RESEND_SEGMENT_ID: "segment",
};

const listed = (variables: Record<string, string>) => ({
  apiKey: variables.RESEND_API_KEY,
  cronSecret: variables.CRON_SECRET,
  from: variables.EMAIL_FROM,
  segmentId: variables.RESEND_SEGMENT_ID,
  signingSecret: variables.EMAIL_SIGNING_SECRET,
});

void test("the email list is on only with every variable it needs, trimmed, and a long enough signing secret", async () => {
  const on: [Record<string, string>, Record<string, string>][] = [
    [LIST, LIST],
    [
      { ...LIST, EMAIL_FROM: " a@b.test\n", RESEND_API_KEY: "  re_key  " },
      { ...LIST, EMAIL_FROM: "a@b.test", RESEND_API_KEY: "re_key" },
    ],
  ];
  const configs = await Promise.all(
    on.map(async ([variables]) => await read(emailListConfig, variables))
  );
  for (const [index, { value }] of configs.entries()) {
    const [variables, values] = on[index] ?? [{}, {}];
    assert.ok(Option.isSome(value), JSON.stringify(variables));
    const list = value.value;
    assert.deepEqual(
      {
        apiKey: Redacted.value(list.apiKey),
        cronSecret: Redacted.value(list.cronSecret),
        from: list.from,
        segmentId: list.segmentId,
        signingSecret: Redacted.value(list.signingSecret),
      },
      listed(values),
      JSON.stringify(variables)
    );
  }
  const off: Record<string, string>[] = [
    { ...LIST, EMAIL_SIGNING_SECRET: "s".repeat(SIGNING_SECRET_MIN - 1) },
    {
      ...LIST,
      EMAIL_SIGNING_SECRET: ` ${"s".repeat(SIGNING_SECRET_MIN - 1)} `,
    },
    ...Object.keys(LIST).flatMap((name) => [
      Object.fromEntries(Object.entries(LIST).filter(([key]) => key !== name)),
      { ...LIST, [name]: "" },
      { ...LIST, [name]: "   " },
    ]),
  ];
  for (const variables of off) {
    // oxlint-disable-next-line no-await-in-loop -- one environment at a time
    const { value } = await read(emailListConfig, variables);
    assert.ok(Option.isNone(value), JSON.stringify(variables));
  }
});

void test("GitHub: an unset or empty STUDIO_RELEASES_TOKEN reads anonymously, any other is sent", async () => {
  for (const [variables, token] of [
    [{}, Option.none()],
    [{ STUDIO_RELEASES_TOKEN: "" }, Option.none()],
    [{ STUDIO_RELEASES_TOKEN: " " }, Option.some(" ")],
    [{ STUDIO_RELEASES_TOKEN: "ghs_x" }, Option.some("ghs_x")],
  ] as const) {
    // oxlint-disable-next-line no-await-in-loop -- one environment at a time
    const { value } = await read(githubConfig, variables);
    assert.deepEqual(secret(value.token), token, JSON.stringify(variables));
    assert.doesNotMatch(String(value.token), /ghs_x/u, "a secret is Redacted");
  }
});

void test("the site is on Vercel only where VERCEL is 1, in production where NODE_ENV says so, and building during Next production build", async () => {
  for (const [variables, building, onVercel, production] of [
    [{}, false, false, false],
    [{ NODE_ENV: "", VERCEL: "" }, false, false, false],
    [{ NODE_ENV: "development", VERCEL: "0" }, false, false, false],
    [{ NODE_ENV: "test", VERCEL: "true" }, false, false, false],
    [{ NODE_ENV: "production", VERCEL: "1" }, false, true, true],
    [
      {
        NEXT_PHASE: "phase-production-build",
        NODE_ENV: "production",
        VERCEL: "1",
      },
      true,
      true,
      true,
    ],
    // Vercel sets VERCEL_ENV and VERCEL_URL beside VERCEL, which the environment reader nests.
    [
      { VERCEL: "1", VERCEL_ENV: "production", VERCEL_URL: "x.vercel.app" },
      false,
      true,
      false,
    ],
  ] as const) {
    // oxlint-disable-next-line no-await-in-loop -- one environment at a time
    const { value } = await read(siteConfig, variables);
    assert.deepEqual(
      value,
      { building, onVercel, production },
      JSON.stringify(variables)
    );
  }
});

void test("source links name the commit a deployment is built from, and main anywhere else", async () => {
  for (const [variables, revision] of [
    [{}, "main"],
    [{ VERCEL: "1", VERCEL_GIT_COMMIT_SHA: " " }, "main"],
    [{ VERCEL: "1", VERCEL_GIT_COMMIT_SHA: "355707297297" }, "355707297297"],
  ] as const) {
    // oxlint-disable-next-line no-await-in-loop -- one environment at a time
    const { value } = await read(sourceRevision, variables);
    assert.equal(value, revision);
  }
});
