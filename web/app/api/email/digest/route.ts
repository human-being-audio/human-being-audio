import { digestDraft } from "../../../../server/email-list.ts";
import { route } from "../../../../server/runtime.ts";

// Monthly (vercel.json): last month's plug-in releases as one "What's new", created in
// Resend as a draft for the owner to read and send. No releases, no draft.
export const dynamic = "force-dynamic";

export const GET = route("GET /api/email/digest", digestDraft);
