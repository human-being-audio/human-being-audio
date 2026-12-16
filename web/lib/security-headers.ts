// HTTP response security headers attached via next.config.ts. Framing protection is enforced
// immediately; the broader resource CSP reports violations to /api/csp-report (both legacy
// report-uri and modern Reporting-Endpoints / report-to) so every third-party and interactive
// path (WebGPU, AudioWorklet blobs, Vercel Analytics, Polar checkout) can be observed cleanly
// before flipping the header name to Content-Security-Policy.

export interface SecurityHeader {
  readonly key: string;
  readonly value: string;
}

export interface SecurityHeaderOptions {
  readonly isDev?: boolean;
}

export const CSP_REPORT_PATH = "/api/csp-report";
export const CSP_REPORT_GROUP = "csp-endpoint";

export const buildCspReportOnly = ({
  isDev = false,
}: SecurityHeaderOptions = {}): string => {
  const scriptSources = [
    "'self'",
    "'unsafe-inline'",
    ...(isDev ? ["'unsafe-eval'"] : []),
    "blob:",
    "https://va.vercel-scripts.com",
  ];
  return [
    "default-src 'self'",
    "base-uri 'self'",
    "object-src 'none'",
    "frame-ancestors 'none'",
    "frame-src 'none'",
    `script-src ${scriptSources.join(" ")}`,
    "style-src 'self' 'unsafe-inline'",
    "img-src 'self' data: blob:",
    "font-src 'self' data:",
    "media-src 'self' blob:",
    "worker-src 'self' blob:",
    "connect-src 'self' https://vitals.vercel-insights.com https://va.vercel-scripts.com",
    "form-action 'self' https://polar.sh https://buy.polar.sh https://sandbox.polar.sh https://sandbox-api.polar.sh",
    `report-uri ${CSP_REPORT_PATH}`,
    `report-to ${CSP_REPORT_GROUP}`,
  ].join("; ");
};

export const buildSecurityHeaders = ({
  isDev = false,
}: SecurityHeaderOptions = {}): SecurityHeader[] => [
  { key: "X-Content-Type-Options", value: "nosniff" },
  { key: "Referrer-Policy", value: "strict-origin-when-cross-origin" },
  { key: "X-Frame-Options", value: "DENY" },
  {
    key: "Permissions-Policy",
    value: "camera=(), microphone=(), geolocation=()",
  },
  {
    key: "Reporting-Endpoints",
    value: `${CSP_REPORT_GROUP}="${CSP_REPORT_PATH}"`,
  },
  ...(isDev
    ? []
    : [
        {
          key: "Strict-Transport-Security",
          value: "max-age=63072000; includeSubDomains",
        },
      ]),
  { key: "Content-Security-Policy", value: "frame-ancestors 'none'" },
  {
    key: "Content-Security-Policy-Report-Only",
    value: buildCspReportOnly({ isDev }),
  },
];
