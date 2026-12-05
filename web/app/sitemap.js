import { PRODUCTS, STUDIO } from "../lib/catalog.mjs";
import { manualPath } from "../lib/manuals.mjs";
import { pluginPath } from "../lib/structuredData.mjs";

// /sitemap.xml: the catalogue, every plug-in's page and manual, support, about, the field guides
// and the terms of sale and privacy pages.
export default function sitemap() {
  const url = (path) => new URL(path, STUDIO.website).href;
  return [
    { url: url("/"), changeFrequency: "weekly", priority: 1 },
    ...PRODUCTS.map(({ slug }) => ({ url: url(pluginPath(slug)), changeFrequency: "weekly", priority: 0.9 })),
    ...PRODUCTS.map(({ slug }) => ({ url: url(manualPath(slug)), changeFrequency: "monthly", priority: 0.7 })),
    { url: url("/support"), changeFrequency: "monthly", priority: 0.7 },
    { url: url("/about"), changeFrequency: "yearly", priority: 0.5 },
    { url: url("/learn"), changeFrequency: "monthly", priority: 0.6 },
    { url: url("/learn/pole-field"), changeFrequency: "monthly", priority: 0.6 },
    { url: url("/terms"), changeFrequency: "yearly", priority: 0.3 },
    { url: url("/privacy"), changeFrequency: "yearly", priority: 0.3 },
  ];
}
