import type { MetadataRoute } from "next";

import { PRODUCTS, STUDIO } from "../lib/catalog.ts";
import { FAQ_PATH } from "../lib/faq.ts";
import { manualPath } from "../lib/manuals.ts";
import { pluginPath } from "../lib/structured-data.ts";

const url = (path: string): string => new URL(path, STUDIO.website).href;

// /sitemap.xml: the catalogue, every plug-in's page and manual, support, about, the field guides
// the buyers' questions, and the terms of sale and privacy pages.
const sitemap = (): MetadataRoute.Sitemap => [
  { changeFrequency: "weekly", priority: 1, url: url("/") },
  ...PRODUCTS.map(({ slug }) => ({
    changeFrequency: "weekly" as const,
    priority: 0.9,
    url: url(pluginPath(slug)),
  })),
  ...PRODUCTS.map(({ slug }) => ({
    changeFrequency: "monthly" as const,
    priority: 0.7,
    url: url(manualPath(slug)),
  })),
  { changeFrequency: "monthly", priority: 0.7, url: url("/support") },
  { changeFrequency: "yearly", priority: 0.5, url: url("/about") },
  { changeFrequency: "monthly", priority: 0.6, url: url("/learn") },
  { changeFrequency: "monthly", priority: 0.6, url: url("/learn/pole-field") },
  { changeFrequency: "monthly", priority: 0.6, url: url(FAQ_PATH) },
  { changeFrequency: "yearly", priority: 0.3, url: url("/terms") },
  { changeFrequency: "yearly", priority: 0.3, url: url("/privacy") },
];

export default sitemap;
