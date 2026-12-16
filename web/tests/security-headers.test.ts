import assert from "node:assert/strict";
import { test } from "node:test";

import { Effect, Logger } from "effect";

import {
  buildCspReportOnly,
  buildSecurityHeaders,
  CSP_REPORT_GROUP,
  CSP_REPORT_PATH,
} from "../lib/security-headers.ts";
import nextConfig from "../next.config.ts";
import { cspReportResponse } from "../server/csp-report.ts";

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
  assert.equal(
    map.get("reporting-endpoints"),
    `${CSP_REPORT_GROUP}="${CSP_REPORT_PATH}"`
  );
  assert.equal(
    map.get("strict-transport-security"),
    "max-age=63072000; includeSubDomains"
  );
  // Framing protection is enforced immediately; the broader resource CSP starts in report-only mode.
  assert.equal(map.get("content-security-policy"), "frame-ancestors 'none'");
  const reportOnly = map.get("content-security-policy-report-only");
  assert.ok(reportOnly !== undefined && reportOnly.length > 0);

  // Dev omits HSTS so plain HTTP localhost stays unaffected.
  const devMap = headerMap(buildSecurityHeaders({ isDev: true }));
  assert.equal(devMap.has("strict-transport-security"), false);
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

  assert.deepEqual(prod.get("report-uri"), [CSP_REPORT_PATH]);
  assert.deepEqual(prod.get("report-to"), [CSP_REPORT_GROUP]);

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
  assert.equal(
    map.get("reporting-endpoints"),
    `${CSP_REPORT_GROUP}="${CSP_REPORT_PATH}"`
  );
});

void test("POST /api/csp-report logs sanitized legacy and Reporting API payloads and rejects malformed or oversized ones", async () => {
  const logged: unknown[] = [];
  const capture = Logger.layer([
    Logger.make(({ message }) => {
      logged.push(message);
    }),
  ]);
  const post = async (body: string, headers?: Record<string, string>) =>
    await Effect.runPromise(
      cspReportResponse(
        new Request("https://humanbeingaudio.com/api/csp-report", {
          body,
          headers: { "content-type": "application/csp-report", ...headers },
          method: "POST",
        })
      ).pipe(Effect.provide(capture))
    );

  const legacy = await post(
    JSON.stringify({
      "csp-report": {
        "blocked-uri": "https://evil.example/script.js?token=secret#frag",
        disposition: "report",
        "document-uri":
          "https://humanbeingaudio.com/thanks?checkout_id=1234-secret",
        "effective-directive": "script-src",
        "status-code": 200,
      },
    })
  );
  assert.equal(legacy.status, 204);
  assert.equal(legacy.headers.get("cache-control"), "no-store");
  const serialized = JSON.stringify(logged);
  assert.ok(serialized.includes("https://humanbeingaudio.com/thanks"));
  assert.ok(serialized.includes("https://evil.example/script.js"));
  assert.ok(!serialized.includes("checkout_id"));
  assert.ok(!serialized.includes("secret"));

  const reportingApi = await post(
    JSON.stringify([
      {
        body: {
          blockedURL: "data:text/javascript,alert(1)",
          disposition: "report",
          documentURL:
            "https://humanbeingaudio.com/plugins/tract-form?utm_source=x",
          effectiveDirective: "script-src",
        },
        type: "csp-violation",
      },
    ]),
    { "content-type": "application/reports+json" }
  );
  assert.equal(reportingApi.status, 204);
  assert.ok(!JSON.stringify(logged).includes("alert(1)"));
  assert.ok(!JSON.stringify(logged).includes("utm_source"));

  const badJson = await post("{not-json");
  assert.equal(badJson.status, 400);
  const emptyBody = await post("");
  assert.equal(emptyBody.status, 400);
  const oversized = await post("x".repeat(20_000));
  assert.equal(oversized.status, 413);

  // Chunked requests without Content-Length stop streaming and cancel as soon as 16 KiB is exceeded.
  let pulls = 0;
  let cancelled = false;
  const chunk = new Uint8Array(4096).fill(0x78);
  const stream = new ReadableStream<Uint8Array>({
    cancel() {
      cancelled = true;
    },
    pull(controller) {
      pulls += 1;
      if (pulls <= 100) {
        controller.enqueue(chunk);
      } else {
        controller.close();
      }
    },
  });
  const init: RequestInit & { duplex: "half" } = {
    body: stream,
    duplex: "half",
    headers: { "content-type": "application/csp-report" },
    method: "POST",
  };
  const chunked = await Effect.runPromise(
    cspReportResponse(
      new Request("https://humanbeingaudio.com/api/csp-report", init)
    ).pipe(Effect.provide(capture))
  );
  assert.equal(chunked.status, 413);
  assert.equal(cancelled, true);
  assert.ok(
    pulls <= 6,
    `expected streaming limit to cancel near 16 KiB, pulled ${pulls} chunks`
  );
});
