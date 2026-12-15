import { subscribe } from "../../../../server/email-list.ts";
import { route } from "../../../../server/runtime.ts";

// POST from the signup form: mails a link to confirm the address, and adds nothing to the list.
// Plain form submits get a 303 redirect to /email; enhanced clients accepting JSON get a reply in
// place. The form's plug-in and the visit's source, if sent, go into the count and no further.
export const POST = route("POST /api/email/subscribe", subscribe);
