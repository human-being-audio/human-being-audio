import {
  addOptedInBuyers,
  cronAuthorized,
  emailList,
} from "../../../../lib/email-list.ts";

// Daily (vercel.json): adds to the list every buyer of the last few days who ticked the email box
// at checkout. Without the list configured it does nothing.
export const dynamic = "force-dynamic";
// A launch week's buyers, a few Resend calls each, one at a time.
export const maxDuration = 300;

export const GET = async (request: Request): Promise<Response> => {
  const config = emailList();
  if (config === null) {
    return Response.json({ skipped: "the email list is not configured" });
  }
  if (!cronAuthorized(request, config)) {
    return new Response("Unauthorized", { status: 401 });
  }
  try {
    const { listed, failed } = await addOptedInBuyers(config);
    return Response.json(
      { listed, failed },
      { status: failed > 0 ? 502 : 200 }
    );
  } catch (error) {
    console.error(error instanceof Error ? error.message : String(error));
    return Response.json(
      { error: "Polar orders unavailable" },
      { status: 502 }
    );
  }
};
