import { Effect, Schema, Stream } from "effect";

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

class CspReportTooLargeError extends Schema.TaggedError<
  CspReportTooLargeError,
  { readonly brand: unique symbol }
>()("CspReportTooLargeError", {}) {}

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

const joinChunks = (
  chunks: readonly Uint8Array[],
  total: number
): Uint8Array => {
  const combined = new Uint8Array(total);
  let offset = 0;
  for (const chunk of chunks) {
    combined.set(chunk, offset);
    offset += chunk.byteLength;
  }
  return combined;
};

// Stream the request body with a running byte cap so chunked POSTs without Content-Length cancel
// immediately once MAX_REPORT_BYTES is exceeded rather than buffering arbitrary payloads.
const readBoundedBody = (
  request: Request
): Effect.Effect<Uint8Array, CspReportReadError | CspReportTooLargeError> => {
  const { body } = request;
  if (body === null) {
    return Effect.succeed(new Uint8Array(0));
  }
  return Stream.fromReadableStream({
    evaluate: () => body,
    onError: (cause) => new CspReportReadError({ cause }),
  }).pipe(
    Stream.runFoldEffect(
      (): { chunks: Uint8Array[]; total: number } => ({ chunks: [], total: 0 }),
      (state, chunk) => {
        const nextTotal = state.total + chunk.byteLength;
        if (nextTotal > MAX_REPORT_BYTES) {
          return Effect.fail(new CspReportTooLargeError());
        }
        state.chunks.push(chunk);
        state.total = nextTotal;
        return Effect.succeed(state);
      }
    ),
    Effect.map(({ chunks, total }) => joinChunks(chunks, total))
  );
};

const empty = (status: number): Response =>
  new Response(null, { headers: NO_STORE, status });

// POST /api/csp-report: accepts legacy `application/csp-report` and Reporting API v1
// `application/reports+json`, enforces a streaming 16 KiB cap, strips query strings/fragments
// before logging, and answers 204.
export const cspReportResponse = Effect.fn("cspReportResponse")(function* (
  request: Request
) {
  const declaredLength = Number(request.headers.get("content-length") ?? "0");
  if (Number.isFinite(declaredLength) && declaredLength > MAX_REPORT_BYTES) {
    return empty(413);
  }
  const bytes = yield* readBoundedBody(request).pipe(
    Effect.map(
      (data): { readonly data: Uint8Array } | { readonly status: number } => ({
        data,
      })
    ),
    Effect.catchTags({
      CspReportReadError: () => Effect.succeed({ status: 400 }),
      CspReportTooLargeError: () => Effect.succeed({ status: 413 }),
    })
  );
  if ("status" in bytes) {
    return empty(bytes.status);
  }
  if (bytes.data.byteLength === 0) {
    return empty(400);
  }
  const text = new TextDecoder().decode(bytes.data);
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
