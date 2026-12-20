import direction from "../../film/series/direction.json" with { type: "json" };
import effects from "../../film/series/effects/chapters.json" with { type: "json" };
import instruments from "../../film/series/instruments/chapters.json" with { type: "json" };
import type { ProductSlug } from "./catalog.ts";
import { PRODUCTS } from "./catalog.ts";
import { PRODUCT_MEDIA } from "./media.ts";
import { chaptersOf, parseSessions } from "./youtube.ts";
import type { Chapter, Sessions } from "./youtube.ts";

// The Product Sessions films' order and section titles, as film/series holds them.
export const readSessions = (): Sessions => {
  const series = parseSessions(direction, instruments, effects);
  // Individually edited films supply their own timings outside the series template.
  const custom = PRODUCTS.filter(
    ({ slug }) =>
      PRODUCT_MEDIA[slug]?.video?.chapters !== undefined &&
      !series.order.includes(slug)
  );
  return {
    ...series,
    order: [...series.order, ...custom.map(({ slug }) => slug)],
  };
};

const sessionChapters = readSessions().titles;

export const chaptersForProduct = (slug: ProductSlug): readonly Chapter[] =>
  PRODUCT_MEDIA[slug]?.video?.chapters ?? chaptersOf(sessionChapters.get(slug));
