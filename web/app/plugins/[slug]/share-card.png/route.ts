import {
  PRODUCT_SLUGS,
  PRODUCTS_BY_SLUG,
  productUrlSlug,
  resolveProductSlug,
} from "../../../../lib/catalog.ts";
import { priceTag } from "../../../../lib/metadata.ts";
import { shareImage } from "../../../share-image.tsx";

// Drawn once per plug-in at build time, like the pages themselves.
export const dynamic = "force-static";
export const dynamicParams = false;
export const generateStaticParams = () =>
  PRODUCT_SLUGS.map((slug) => ({ slug: productUrlSlug(slug) }));

export const GET = async (
  _request: Request,
  context: { params: Promise<{ slug: string }> }
): Promise<Response> => {
  const { slug: rawSlug } = await context.params;
  const slug = resolveProductSlug(rawSlug);
  if (slug === undefined) {
    return new Response("Not found", { status: 404 });
  }
  const product = PRODUCTS_BY_SLUG[slug];
  return shareImage({
    hue: product.hue,
    kicker: product.kind,
    line: product.tagline,
    tag: priceTag(product),
    title: product.name,
  });
};
