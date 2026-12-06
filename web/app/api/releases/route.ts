import { readCatalog } from "../../../lib/releases.ts";

export const revalidate = 60;

// Like the home page, one product's invalid release withholds only that product: it is listed
// in `unavailable` and the rest still resolve. Only a failed release list is a 502.
export const GET = async (): Promise<Response> => {
  try {
    const { releases, errors } = await readCatalog();
    for (const error of errors.values()) {
      console.error(error);
    }
    return Response.json({ releases, unavailable: [...errors.keys()] });
  } catch (error) {
    console.error(error);
    return Response.json(
      { error: "Studio release data is unavailable" },
      { headers: { "Cache-Control": "no-store" }, status: 502 }
    );
  }
};
