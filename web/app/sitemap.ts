import type { MetadataRoute } from "next";

import { buildSitemap } from "../lib/sitemap.ts";
import { readReleasesForSitemap } from "../server/releases.ts";
import { run } from "../server/runtime.ts";

export const revalidate = 3600;

// /sitemap.xml: the catalogue, every plug-in's page and manual, support, about, the press kit, how
// we build, the field guides, the buyers' questions, and the terms of sale and privacy pages.
const sitemap = async (): Promise<MetadataRoute.Sitemap> => {
  const releases = await run(readReleasesForSitemap);
  return buildSitemap(releases);
};

export default sitemap;
