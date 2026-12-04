import { PRODUCTS_BY_SLUG, PRODUCT_SLUGS } from "../../../lib/catalog.mjs";
import { formatPrice } from "../../../lib/store.mjs";
import { SHARE_SIZE, shareImage } from "../../ShareImage";

export const alt = "A Human Being Audio plugin";
export const size = SHARE_SIZE;
export const contentType = "image/png";
// Drawn once per plug-in at build time, like the pages themselves.
export const generateStaticParams = () => PRODUCT_SLUGS.map((slug) => ({ slug }));

export default async function Image({ params }) {
  const product = PRODUCTS_BY_SLUG[(await params).slug];
  return shareImage({
    kicker: product.kind,
    title: product.name,
    line: product.tagline,
    hue: product.hue,
    tag: product.tier === "free" ? "Free" : formatPrice(product.price),
  });
}
