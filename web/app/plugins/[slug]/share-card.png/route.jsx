import { PRODUCTS_BY_SLUG, PRODUCT_SLUGS } from "../../../../lib/catalog.mjs";
import { priceTag } from "../../../../lib/metadata.mjs";
import { shareImage } from "../../../ShareImage";

// Drawn once per plug-in at build time, like the pages themselves.
export const dynamic = "force-static";
export const dynamicParams = false;
export const generateStaticParams = () => PRODUCT_SLUGS.map((slug) => ({ slug }));

export async function GET(_, { params }) {
  const product = PRODUCTS_BY_SLUG[(await params).slug];
  return shareImage({
    kicker: product.kind,
    title: product.name,
    line: product.tagline,
    hue: product.hue,
    tag: priceTag(product),
  });
}
