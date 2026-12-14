import { addOptedInBuyers } from "../../../../server/email-list.ts";
import { route } from "../../../../server/runtime.ts";

// Daily (vercel.json): adds to the list every buyer of the last few days who ticked the email box
// at checkout. Without the list configured it does nothing.
export const dynamic = "force-dynamic";
// A launch week's buyers, a few Resend calls each, one at a time.
export const maxDuration = 300;

export const GET = route("GET /api/email/buyers", addOptedInBuyers);
