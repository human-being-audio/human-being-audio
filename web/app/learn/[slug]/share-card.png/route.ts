import { PRODUCTS_BY_SLUG, productUrlSlug } from "../../../../lib/catalog.ts";
import { LISTED_LESSONS } from "../../../../lib/lessons.ts";
import { shareImage } from "../../../share-image.tsx";

// Drawn once per field guide at build time, like the lesson pages themselves.
export const dynamic = "force-static";
export const dynamicParams = false;
export const generateStaticParams = () =>
  LISTED_LESSONS.map(({ slug }) => ({ slug: productUrlSlug(slug) }));

export const GET = async (
  _request: Request,
  context: { params: Promise<{ slug: string }> }
): Promise<Response> => {
  const { slug } = await context.params;
  const lesson = LISTED_LESSONS.find(
    (entry) => productUrlSlug(entry.slug) === slug
  );
  if (lesson === undefined) {
    return new Response("Not found", { status: 404 });
  }
  const product = PRODUCTS_BY_SLUG[lesson.slug];
  return shareImage({
    hue: product.hue,
    kicker: `Field Guide · ${product.name}`,
    line: lesson.intro,
    tag: "Free",
    title: lesson.title,
  });
};
