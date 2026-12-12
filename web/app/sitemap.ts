import type { MetadataRoute } from "next";

import { course } from "../lib/blind-corner.ts";
import { PRODUCTS, STUDIO } from "../lib/catalog.ts";
import type { ProductSlug } from "../lib/catalog.ts";
import { changelogPath } from "../lib/changelog.ts";
import { FAQ_PATH } from "../lib/faq.ts";
import { UPDATED } from "../lib/legal.ts";
import { lessons } from "../lib/lessons.ts";
import { manualPath } from "../lib/manuals.ts";
import { readReleasesForPage } from "../lib/releases.ts";
import type { ProductRelease } from "../lib/releases.ts";
import { pluginPath } from "../lib/structured-data.ts";

export const revalidate = 3600;

const url = (path: string): string => new URL(path, STUDIO.website).href;

export const buildSitemap = (
  releases: readonly ProductRelease[]
): MetadataRoute.Sitemap => {
  const releaseDates = new Map<ProductSlug, string>();
  let latestDate: string | undefined;
  for (const release of releases) {
    if (release.date.length > 0) {
      releaseDates.set(release.product, release.date);
      if (latestDate === undefined || release.date > latestDate) {
        latestDate = release.date;
      }
    }
  }

  return [
    {
      changeFrequency: "weekly",
      ...(latestDate === undefined ? {} : { lastModified: latestDate }),
      priority: 1,
      url: url("/"),
    },
    ...PRODUCTS.map(({ slug }) => {
      const lastModified = releaseDates.get(slug);
      return {
        changeFrequency: "weekly" as const,
        ...(lastModified === undefined ? {} : { lastModified }),
        priority: 0.9,
        url: url(pluginPath(slug)),
      };
    }),
    ...PRODUCTS.map(({ slug }) => {
      const lastModified = releaseDates.get(slug);
      return {
        changeFrequency: "monthly" as const,
        ...(lastModified === undefined ? {} : { lastModified }),
        priority: 0.7,
        url: url(manualPath(slug)),
      };
    }),
    ...PRODUCTS.map(({ slug }) => {
      const lastModified = releaseDates.get(slug);
      return {
        changeFrequency: "monthly" as const,
        ...(lastModified === undefined ? {} : { lastModified }),
        priority: 0.6,
        url: url(changelogPath(slug)),
      };
    }),
    { changeFrequency: "monthly", priority: 0.7, url: url("/support") },
    { changeFrequency: "yearly", priority: 0.5, url: url("/about") },
    { changeFrequency: "monthly", priority: 0.4, url: url("/press") },
    { changeFrequency: "monthly", priority: 0.5, url: url("/how-we-build") },
    { changeFrequency: "monthly", priority: 0.6, url: url("/learn") },
    ...course.map(({ slug }) => ({
      changeFrequency: "monthly" as const,
      priority: 0.6,
      url: url(`/learn/blind-corner/${slug}`),
    })),
    ...lessons.map(({ slug }) => ({
      changeFrequency: "monthly" as const,
      priority: 0.6,
      url: url(`/learn/${slug}`),
    })),
    { changeFrequency: "monthly", priority: 0.6, url: url(FAQ_PATH) },
    {
      changeFrequency: "yearly",
      lastModified: UPDATED.terms,
      priority: 0.3,
      url: url("/terms"),
    },
    {
      changeFrequency: "yearly",
      lastModified: UPDATED.privacy,
      priority: 0.3,
      url: url("/privacy"),
    },
  ];
};

// /sitemap.xml: the catalogue, every plug-in's page and manual, support, about, the press kit, how
// we build, the field guides, the buyers' questions, and the terms of sale and privacy pages.
const sitemap = async (): Promise<MetadataRoute.Sitemap> => {
  const { releases } = await readReleasesForPage();
  return buildSitemap(releases);
};

export default sitemap;
