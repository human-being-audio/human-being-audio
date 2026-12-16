import { Effect, Schema } from "effect";

const MAX_REPORT_BYTES = 16_384;
const MAX_LOGGED_REPORTS = 10;
const NO_STORE = { "Cache-Control": "no-store" } as const;

const OptionalText = Schema.optionalKey(Schema.String);
const OptionalNumber = Schema.optionalKey(Schema.Finite);

class CspReportReadError extends Schema.TaggedError<
  CspReportReadError,
  { readonly brand: unique symbol }
>()("CspReportReadError", {
  cause: Schema.optional(Schema.Defect()),
}) {}

// Legacy browsers (Safari, Firefox) send `application/csp-report` with a top-level `csp-report` object.
const LegacyCspReport = Schema.Struct({
  "csp-report": Schema.Struct({
    "blocked-uri": OptionalText,
    disposition: OptionalText,
    "document-uri": OptionalText,
    "effective-directive": OptionalText,
    "status-code": OptionalNumber,
    "violated-directive": OptionalText,
  }),
});

// Chromium sends `application/reports+json` (Reporting API v1) as an array of report envelopes.
const ReportingApiItem = Schema.Struct({
  body: Schema.Struct({
    blockedURL: OptionalText,
    disposition: OptionalText,
    documentURL: OptionalText,
    effectiveDirective: OptionalText,
    statusCode: OptionalNumber,
  }),
  type: Schema.String,
  url: OptionalText,
});

const CspReportPayload = Schema.fromJsonString(
  Schema.Union([LegacyCspReport, Schema.Array(ReportingApiItem)])
);

interface SanitizedReport {
  readonly blockedUri: string;
  readonly directive: string;
  readonly disposition: string;
  readonly documentUri: string;
  readonly statusCode?: number;
}

// Strip query strings, fragments, and inline data payloads so checkout IDs, confirmation tokens,
// or UTM parameters never reach server logs.
const sanitizeUri = (value: string | undefined): string => {
  if (value === undefined) {
    return "";
  }
  const trimmed = value.trim();
  if (trimmed.length === 0) {
    return "";
  }
  if (/^(?:https?):\/\//iu.test(trimmed)) {
    try {
      const parsed = new URL(trimmed);
      return `${parsed.origin}${parsed.pathname}`.slice(0, 200);
    } catch {
      return "";
    }
  }
  const scheme = /^(?<scheme>[a-z][a-z0-9+.-]*):/iu.exec(trimmed)?.groups
    ?.scheme;
  if (scheme !== undefined) {
    return `${scheme.toLowerCase()}:`;
  }
  return trimmed.slice(0, 64);
};

const normalizeReports = (
  payload: Schema.Schema.Type<typeof CspReportPayload>
): SanitizedReport[] => {
  if ("csp-report" in payload) {
    const report = payload["csp-report"];
    const statusCode = report["status-code"];
    return [
      {
        blockedUri: sanitizeUri(report["blocked-uri"]),
        directive: (
          report["effective-directive"] ??
          report["violated-directive"] ??
          ""
        ).slice(0, 80),
        disposition: (report.disposition ?? "report").slice(0, 32),
        documentUri: sanitizeUri(report["document-uri"]),
        ...(statusCode === undefined ? {} : { statusCode }),
      },
    ];
  }
  return payload
    .filter((entry) => entry.type === "csp-violation")
    .slice(0, MAX_LOGGED_REPORTS)
    .map(({ body, url }) => ({
      blockedUri: sanitizeUri(body.blockedURL),
      directive: (body.effectiveDirective ?? "").slice(0, 80),
      disposition: (body.disposition ?? "report").slice(0, 32),
      documentUri: sanitizeUri(body.documentURL ?? url),
      ...(body.statusCode === undefined ? {} : { statusCode: body.statusCode }),
    }));
};

const readBodyBytes = (request: Request) =>
  Effect.tryPromise({
    catch: (cause) => new CspReportReadError({ cause }),
    try: () => request.arrayBuffer(),
  });

const empty = (status: number): Response =>
  new Response(null, { headers: NO_STORE, status });

// POST /api/csp-report: accepts legacy `application/csp-report` and Reporting API v1
// `application/reports+json`, strips query strings/fragments before logging, and answers 204.
export const cspReportResponse = Effect.fn("cspReportResponse")(function* (
  request: Request
) {
  const declaredLength = Number(request.headers.get("content-length") ?? "0");
  if (Number.isFinite(declaredLength) && declaredLength > MAX_REPORT_BYTES) {
    return empty(413);
  }
  const buffer = yield* readBodyBytes(request).pipe(
    Effect.orElseSucceed((): ArrayBuffer | null => null)
  );
  if (buffer === null) {
    return empty(400);
  }
  if (buffer.byteLength > MAX_REPORT_BYTES) {
    return empty(413);
  }
  if (buffer.byteLength === 0) {
    return empty(400);
  }
  const text = new TextDecoder().decode(buffer);
  const decoded = yield* Schema.decodeEffect(CspReportPayload)(text).pipe(
    Effect.orElseSucceed(() => null)
  );
  if (decoded === null) {
    return empty(400);
  }
  const reports = normalizeReports(decoded);
  if (reports.length > 0) {
    yield* Effect.logWarning("CSP violation reported", {
      count: reports.length,
      reports,
    });
  }
  return empty(204);
});
