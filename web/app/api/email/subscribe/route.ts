import { subscribe } from "../../../../server/email-list.ts";
import { route } from "../../../../server/runtime.ts";

// POST from the signup form, which works without JavaScript: mails a link to confirm the address,
// and adds nothing to the list. Every answer is a redirect to /email, which says what happened.
// The form's plug-in and the visit's source, if it sent them, go into the count and no further.
export const POST = route("POST /api/email/subscribe", subscribe);
