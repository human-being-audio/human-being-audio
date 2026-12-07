import {
  emailList,
  statusPage,
  upsertContact,
  verifyToken,
} from "../../../../lib/email-list.ts";

// POST from the Confirm button on /email/confirm: only a signed, unexpired token from the mail
// adds its address to the list. A button rather than the link itself, so a mail scanner that
// opens every link signs no one up.
export const POST = async (request: Request): Promise<Response> => {
  const config = emailList();
  if (config === null) {
    return new Response("Not found", { status: 404 });
  }
  const url = new URL(request.url);
  let form: FormData | null = null;
  try {
    form = await request.formData();
  } catch {
    return statusPage(url, "invalid");
  }
  const check = verifyToken(form.get("token"), config.signingSecret);
  if (check.kind !== "ok") {
    return statusPage(url, check.kind);
  }
  try {
    await upsertContact(config, check.email, { resubscribe: true });
  } catch (error) {
    console.error(error instanceof Error ? error.message : String(error));
    return statusPage(url, "failed");
  }
  return statusPage(url, "confirmed");
};
