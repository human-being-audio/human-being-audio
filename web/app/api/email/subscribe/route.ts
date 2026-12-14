import {
  emailList,
  normalizeEmail,
  sendConfirmation,
  signupTags,
  statusPage,
} from "../../../../lib/email-list.ts";
import { countSignup } from "../../../../server/analytics.ts";
import { run } from "../../../../server/runtime.ts";

// POST from the signup form, which works without JavaScript: mails a link to confirm the address,
// and adds nothing to the list. Every answer is a redirect to /email, which says what happened.
// The form's plug-in and the visit's source, if it sent them, go into the count and no further.
export const POST = async (request: Request): Promise<Response> => {
  const config = emailList();
  if (config === null) {
    return new Response("Not found", { status: 404 });
  }
  const url = new URL(request.url);
  // A browser posting from another site says so in Origin; the host it posted to is this one.
  const origin = request.headers.get("origin");
  const host =
    request.headers.get("x-forwarded-host") ?? request.headers.get("host");
  if (
    origin !== null &&
    (!URL.canParse(origin) || new URL(origin).host !== host)
  ) {
    return new Response("Forbidden", { status: 403 });
  }
  let form: FormData | null = null;
  try {
    form = await request.formData();
  } catch {
    return statusPage(url, "address");
  }
  // People never see the "website" field; a form that fills it in is a bot, told it worked.
  const trap = form.get("website");
  if (typeof trap !== "string" || trap.length > 0) {
    return statusPage(url, "sent");
  }
  const email = normalizeEmail(form.get("email"));
  if (email === null) {
    return statusPage(url, "address");
  }
  try {
    await sendConfirmation(config, email, url.origin);
  } catch (error) {
    console.error(error instanceof Error ? error.message : String(error));
    return statusPage(url, "failed");
  }
  await run(
    countSignup("signup", signupTags(form.get("product"), form.get("source")))
  );
  return statusPage(url, "sent");
};
