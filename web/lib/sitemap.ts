import type { MetadataRoute } from "next";

import { LISTED_COURSE } from "./blind-corner.ts";
import { PRODUCTS, PRODUCTS_BY_SLUG, STUDIO } from "./catalog.ts";
import type { ProductSlug } from "./catalog.ts";
import { changelogPath } from "./changelog.ts";
import { collectionPath, STOCKED_COLLECTIONS } from "./collections.ts";
import { FAQ_PATH } from "./faq.ts";
import { UPDATED } from "./legal.ts";
import { LISTED_LESSONS } from "./lessons.ts";
import { manualPath } from "./manuals.ts";
import { PRODUCT_MEDIA } from "./media.ts";
import type { ProductRelease } from "./releases.ts";
import {
  FIELD_GUIDE_UPLOAD_DATE,
  lessonPath,
  pluginPath,
} from "./structured-data.ts";

const url = (path: string): string => new URL(path, STUDIO.website).href;

// Maintained editorial page dates (kept to real content updates rather than build timestamps).
const STATIC_PAGE_UPDATED = {
  about: "2026-12-20",
  faq: "2026-12-19",
  howWeBuild: "2026-12-19",
  support: "2026-12-16",
} as const;

const productMediaSitemap = (
  slug: ProductSlug
): Pick<MetadataRoute.Sitemap[number], "images" | "videos"> => {
  const media = PRODUCT_MEDIA[slug];
  if (media === undefined) {
    return {};
  }
  const { gallery, video } = media;
  const images = [
    ...(video === undefined ? [] : [url(video.poster)]),
    ...(gallery?.map(({ src }) => url(src)) ?? []),
  ];
  const mp4 =
    video?.sources.find(({ src }) => src.endsWith(".mp4")) ??
    video?.sources.at(0);
  const videos =
    video !== undefined && mp4 !== undefined
      ? [
          {
            content_loc: url(mp4.src),
            description: video.caption,
            duration: video.seconds,
            family_friendly: "yes" as const,
            publication_date: video.uploadDate,
            requires_subscription: "no" as const,
            thumbnail_loc: url(video.poster),
            title: video.title,
          },
        ]
      : undefined;
  return {
    ...(images.length > 0 ? { images } : {}),
    ...(videos === undefined ? {} : { videos }),
  };
};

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
    ...STOCKED_COLLECTIONS.map(({ products, slug }) => {
      let collectionUpdated: string | undefined;
      for (const product of products) {
        const date = releaseDates.get(product.slug);
        if (
          date !== undefined &&
          (collectionUpdated === undefined || date > collectionUpdated)
        ) {
          collectionUpdated = date;
        }
      }
      return {
        changeFrequency: "weekly" as const,
        ...(collectionUpdated === undefined
          ? {}
          : { lastModified: collectionUpdated }),
        priority: slug === "free" ? 0.9 : 0.8,
        url: url(collectionPath(slug)),
      };
    }),
    ...PRODUCTS.map(({ slug }) => {
      const lastModified = releaseDates.get(slug);
      return {
        changeFrequency: "weekly" as const,
        ...(lastModified === undefined ? {} : { lastModified }),
        ...productMediaSitemap(slug),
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
    {
      changeFrequency: "monthly",
      lastModified: STATIC_PAGE_UPDATED.support,
      priority: 0.7,
      url: url("/support"),
    },
    {
      changeFrequency: "yearly",
      lastModified: STATIC_PAGE_UPDATED.about,
      priority: 0.5,
      url: url("/about"),
    },
    {
      changeFrequency: "monthly",
      ...(latestDate === undefined ? {} : { lastModified: latestDate }),
      priority: 0.4,
      url: url("/press"),
    },
    {
      changeFrequency: "monthly",
      lastModified: STATIC_PAGE_UPDATED.howWeBuild,
      priority: 0.5,
      url: url("/how-we-build"),
    },
    {
      changeFrequency: "monthly",
      lastModified: FIELD_GUIDE_UPLOAD_DATE,
      priority: 0.6,
      url: url("/learn"),
    },
    ...LISTED_COURSE.map(({ id, intro, slug, title }) => ({
      changeFrequency: "monthly" as const,
      images: [url(`/learn/blind-corner/${id}/poster.webp`)],
      lastModified: FIELD_GUIDE_UPLOAD_DATE,
      priority: 0.6,
      url: url(`/learn/blind-corner/${slug}`),
      videos: [
        {
          content_loc: url(`/learn/blind-corner/${id}/film.mp4`),
          description: intro,
          duration: 56,
          family_friendly: "yes" as const,
          publication_date: FIELD_GUIDE_UPLOAD_DATE,
          requires_subscription: "no" as const,
          thumbnail_loc: url(`/learn/blind-corner/${id}/poster.webp`),
          title: `${title} · Blind Corner`,
        },
      ],
    })),
    ...LISTED_LESSONS.map(({ intro, slug, title }) => ({
      changeFrequency: "monthly" as const,
      images: [url(`/learn/${slug}/poster.webp`)],
      lastModified: FIELD_GUIDE_UPLOAD_DATE,
      priority: 0.6,
      url: url(lessonPath(slug)),
      videos: [
        {
          content_loc: url(`/learn/${slug}/film.mp4`),
          description: intro,
          duration: 39,
          family_friendly: "yes" as const,
          publication_date: FIELD_GUIDE_UPLOAD_DATE,
          requires_subscription: "no" as const,
          thumbnail_loc: url(`/learn/${slug}/poster.webp`),
          title: `${title} · ${PRODUCTS_BY_SLUG[slug].name}`,
        },
      ],
    })),
    {
      changeFrequency: "monthly",
      lastModified: STATIC_PAGE_UPDATED.faq,
      priority: 0.6,
      url: url(FAQ_PATH),
    },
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
