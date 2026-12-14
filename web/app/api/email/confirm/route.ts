import { confirm } from "../../../../server/email-list.ts";
import { route } from "../../../../server/runtime.ts";

// POST from the Confirm button on /email/confirm: only a signed, unexpired token from the mail
// adds its address to the list. A button rather than the link itself, so a mail scanner that
// opens every link signs no one up.
export const POST = route("POST /api/email/confirm", confirm);
