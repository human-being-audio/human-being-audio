import { LISTED_COURSE } from "../../../../../lib/blind-corner.ts";
import { PRODUCTS_BY_SLUG } from "../../../../../lib/catalog.ts";
import { shareImage } from "../../../../share-image.tsx";

// Drawn once per Blind Corner chapter at build time, like the chapter pages themselves.
export const dynamic = "force-static";
export const dynamicParams = false;
export const generateStaticParams = () =>
  LISTED_COURSE.map(({ slug }) => ({ part: slug }));

export const GET = async (
  _request: Request,
  context: { params: Promise<{ part: string }> }
): Promise<Response> => {
  const { part } = await context.params;
  const chapter = LISTED_COURSE.find((entry) => entry.slug === part);
  if (chapter === undefined) {
    return new Response("Not found", { status: 404 });
  }
  const product = PRODUCTS_BY_SLUG[chapter.products[0]];
  return shareImage({
    hue: product.hue,
    kicker: `Blind Corner · ${chapter.id} ${chapter.topic}`,
    line: chapter.intro,
    tag: "Free",
    title: chapter.title,
  });
};
