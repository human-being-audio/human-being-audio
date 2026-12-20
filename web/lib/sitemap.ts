import type { MetadataRoute } from "next";

import { LISTED_COURSE } from "./blind-corner.ts";
import { PRODUCTS, STUDIO } from "./catalog.ts";
import type { ProductSlug } from "./catalog.ts";
import { changelogPath } from "./changelog.ts";
import { FAQ_PATH } from "./faq.ts";
import { UPDATED } from "./legal.ts";
import { LISTED_LESSONS } from "./lessons.ts";
import { manualPath } from "./manuals.ts";
import type { ProductRelease } from "./releases.ts";
import { pluginPath } from "./structured-data.ts";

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
    {
      changeFrequency: "weekly",
      ...(latestDate === undefined ? {} : { lastModified: latestDate }),
      priority: 0.9,
      url: url("/plugins"),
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
    ...LISTED_COURSE.map(({ slug }) => ({
      changeFrequency: "monthly" as const,
      priority: 0.6,
      url: url(`/learn/blind-corner/${slug}`),
    })),
    ...LISTED_LESSONS.map(({ slug }) => ({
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
