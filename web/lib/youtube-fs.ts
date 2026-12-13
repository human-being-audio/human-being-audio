import { PRODUCTS } from "./catalog.ts";
import { readRepoFile } from "./evidence-fs.ts";
import { PRODUCT_MEDIA } from "./media.ts";
import { parseSessions } from "./youtube.ts";
import type { Sessions } from "./youtube.ts";

// The Product Sessions films' order and section titles, as film/series holds them.
const json = (relative: string): unknown => {
  const parsed: unknown = JSON.parse(readRepoFile(relative));
  return parsed;
};

export const readSessions = (): Sessions => {
  const series = parseSessions(
    json("film/series/direction.json"),
    json("film/series/instruments/chapters.json"),
    json("film/series/effects/chapters.json")
  );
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
