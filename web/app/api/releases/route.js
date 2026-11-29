import { readCatalog } from "../../../lib/releases.mjs";
export const revalidate = 60;
// Like the home page, one product's invalid release withholds only that product: it is listed
// in `unavailable` and the rest still resolve. Only a failed release list is a 502.
export async function GET() {
  let catalog;
  try {
    catalog = await readCatalog();
  } catch (error) {
    console.error(error);
    return Response.json(
      { error: "Studio release data is unavailable" },
      { status: 502, headers: { "Cache-Control": "no-store" } },
    );
  }
  const { releases, errors } = catalog;
  for (const error of errors.values()) console.error(error);
  return Response.json({ releases, unavailable: [...errors.keys()] });
}
