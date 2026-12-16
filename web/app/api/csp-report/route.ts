import { cspReportResponse } from "../../../server/csp-report.ts";
import { route } from "../../../server/runtime.ts";

// POST /api/csp-report: browser endpoint for Content-Security-Policy-Report-Only violations
// (legacy report-uri and Reporting API report-to). Logs sanitized directives and responds 204.
export const POST = route("POST /api/csp-report", cspReportResponse);
