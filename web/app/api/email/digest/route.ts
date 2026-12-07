import { readProductChangelog } from "../../../../lib/changelog-fs.ts";
import {
  composeDigest,
  previousMonth,
  releasesInMonth,
} from "../../../../lib/digest.ts";
import {
  createDraft,
  cronAuthorized,
  emailList,
} from "../../../../lib/email-list.ts";

// Monthly (vercel.json): last month's paid plug-in releases as one "What's new", created in
// Resend as a draft for the owner to read and send. No releases, no draft.
export const dynamic = "force-dynamic";

export const GET = async (request: Request): Promise<Response> => {
  const config = emailList();
  if (config === null) {
    return Response.json({ skipped: "the email list is not configured" });
  }
  if (!cronAuthorized(request, config)) {
    return new Response("Unauthorized", { status: 401 });
  }
  const month = previousMonth();
  try {
    const mail = composeDigest(
      month,
      await releasesInMonth(month),
      readProductChangelog,
      config.postalAddress
    );
    if (mail === null) {
      return Response.json({ draft: null, month });
    }
    return Response.json({ draft: await createDraft(config, mail), month });
  } catch (error) {
    console.error(error instanceof Error ? error.message : String(error));
    return Response.json({ error: "No draft made", month }, { status: 502 });
  }
};
