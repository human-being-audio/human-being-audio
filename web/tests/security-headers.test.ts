import assert from "node:assert/strict";
import { test } from "node:test";

import {
  buildCspReportOnly,
  buildSecurityHeaders,
} from "../lib/security-headers.ts";
import nextConfig from "../next.config.ts";

const headerMap = (
  headers: readonly { key: string; value: string }[]
): Map<string, string> =>
  new Map(headers.map(({ key, value }) => [key.toLowerCase(), value]));

const parseCsp = (policy: string): Map<string, string[]> => {
  const directives = new Map<string, string[]>();
  for (const part of policy.split(";")) {
    const tokens = part.trim().split(/\s+/u).filter(Boolean);
    const [name, ...values] = tokens;
    if (name !== undefined) {
      directives.set(name, values);
    }
  }
  return directives;
};

void test("security headers enforce MIME sniffing, referrer, and framing protections while starting CSP in report-only mode", () => {
  const map = headerMap(buildSecurityHeaders({ isDev: false }));
  assert.equal(map.get("x-content-type-options"), "nosniff");
  assert.equal(map.get("referrer-policy"), "strict-origin-when-cross-origin");
  assert.equal(map.get("x-frame-options"), "DENY");
  assert.equal(
    map.get("permissions-policy"),
    "camera=(), microphone=(), geolocation=()"
  );
  // Framing protection is enforced immediately; the broader resource CSP starts in report-only mode.
  assert.equal(map.get("content-security-policy"), "frame-ancestors 'none'");
  const reportOnly = map.get("content-security-policy-report-only");
  assert.ok(reportOnly !== undefined && reportOnly.length > 0);
});

void test("report-only CSP allows first-party assets, AudioWorklet blobs, Vercel Analytics, and Polar checkout without production unsafe-eval", () => {
  const prod = parseCsp(buildCspReportOnly({ isDev: false }));
  assert.deepEqual(prod.get("default-src"), ["'self'"]);
  assert.deepEqual(prod.get("base-uri"), ["'self'"]);
  assert.deepEqual(prod.get("object-src"), ["'none'"]);
  assert.deepEqual(prod.get("frame-ancestors"), ["'none'"]);
  assert.deepEqual(prod.get("frame-src"), ["'none'"]);

  const scriptSrc = prod.get("script-src") ?? [];
  assert.ok(scriptSrc.includes("'self'"));
  assert.ok(scriptSrc.includes("blob:"));
  assert.ok(scriptSrc.includes("https://va.vercel-scripts.com"));
  assert.ok(!scriptSrc.includes("'unsafe-eval'"));

  const workerSrc = prod.get("worker-src") ?? [];
  assert.ok(workerSrc.includes("'self'"));
  assert.ok(workerSrc.includes("blob:"));

  const mediaSrc = prod.get("media-src") ?? [];
  assert.ok(mediaSrc.includes("'self'"));

  const connectSrc = prod.get("connect-src") ?? [];
  assert.ok(connectSrc.includes("'self'"));
  assert.ok(connectSrc.includes("https://vitals.vercel-insights.com"));
  assert.ok(connectSrc.includes("https://va.vercel-scripts.com"));

  const formAction = prod.get("form-action") ?? [];
  assert.ok(formAction.includes("'self'"));
  assert.ok(formAction.includes("https://polar.sh"));
  assert.ok(formAction.includes("https://buy.polar.sh"));
  assert.ok(formAction.includes("https://sandbox.polar.sh"));

  // upgrade-insecure-requests is ignored in report-only policies and triggers browser warnings.
  assert.equal(prod.has("upgrade-insecure-requests"), false);

  // Development permits unsafe-eval for Next.js dev error stacks.
  const dev = parseCsp(buildCspReportOnly({ isDev: true }));
  assert.ok((dev.get("script-src") ?? []).includes("'unsafe-eval'"));
});

void test("next.config.ts attaches security headers to all routes", async () => {
  assert.equal(typeof nextConfig.headers, "function");
  const rules = await nextConfig.headers?.();
  assert.ok(Array.isArray(rules));
  const catchAll = rules.find((rule) => rule.source === "/:path*");
  assert.ok(catchAll !== undefined);
  const map = headerMap(catchAll.headers);
  assert.equal(map.get("x-content-type-options"), "nosniff");
  assert.equal(map.get("referrer-policy"), "strict-origin-when-cross-origin");
  assert.equal(map.get("content-security-policy"), "frame-ancestors 'none'");
  assert.ok(map.has("content-security-policy-report-only"));
});
