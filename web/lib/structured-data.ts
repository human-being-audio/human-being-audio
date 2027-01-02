// schema.org JSON-LD for the catalogue, plug-in pages, and films: what search engines show as the
// product's name, price, platforms, video and version. Built from the same data the pages render.
import { PLATFORMS, STUDIO, STUDIO_CHANNELS } from "./catalog.ts";
import type { Product, ProductSlug, StudioChannel } from "./catalog.ts";
import { FOUNDER } from "./legal.ts";
import type { ProductRelease } from "./releases.ts";

const absolute = (path: string): string => new URL(path, STUDIO.website).href;
export const pluginPath = (slug: string): string => `/plugins/${slug}`;
export const lessonPath = (slug: ProductSlug): string => `/learn/${slug}`;
export const softwareId = (slug: ProductSlug): string =>
  absolute(`${pluginPath(slug)}#software`);

// Commit date of #470, when all eight playable Field Guide films were published.
export const FIELD_GUIDE_UPLOAD_DATE = "2026-12-12T00:00:00Z";

export const ISO_DATETIME_WITH_TIMEZONE =
  /^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}(?:\.\d+)?(?:Z|[+-]\d{2}:\d{2})$/u;

const logo = {
  "@type": "ImageObject",
  height: 192,
  url: absolute("/logo.png"),
  width: 192,
} as const;

export const founderPerson = {
  "@id": absolute("/about#founder"),
  "@type": "Person",
  name: FOUNDER,
  url: absolute("/about"),
} as const;

export const organizationSameAs = (
  channels: readonly StudioChannel[] = STUDIO_CHANNELS
): string[] => [STUDIO.repository, ...channels.map(({ href }) => href)];

const publisher = {
  "@id": absolute("/#organization"),
  "@type": "Organization",
  founder: founderPerson,
  logo,
  name: STUDIO.publisher,
  sameAs: organizationSameAs(),
  url: STUDIO.website,
} as const;

const websiteId = absolute("/#website");

export const organizationJsonLd = (): Record<string, unknown> => ({
  "@context": "https://schema.org",
  ...publisher,
});

export const websiteJsonLd = (): Record<string, unknown> => ({
  "@context": "https://schema.org",
  "@id": websiteId,
  "@type": "WebSite",
  alternateName: "HBA",
  inLanguage: "en",
  name: STUDIO.publisher,
  publisher: { "@id": publisher["@id"] },
  url: STUDIO.website,
});

const nonEmpty = (value: string | undefined): string | undefined =>
  value !== undefined && value.length > 0 ? value : undefined;

const isoDuration = (totalSeconds: number): string => {
  const whole = Math.max(0, Math.round(totalSeconds));
  const minutes = Math.floor(whole / 60);
  const seconds = whole % 60;
  return minutes > 0 ? `PT${minutes}M${seconds}S` : `PT${seconds}S`;
};

export interface ProductJsonLdOptions {
  readonly screenshots?: readonly string[] | undefined;
  readonly sold?: boolean | undefined;
  readonly unavailable?: boolean | undefined;
}

const productOffer = (
  product: Product,
  release: ProductRelease | undefined,
  url: string,
  sold: boolean,
  unavailable: boolean
): Record<string, unknown> | undefined => {
  const offered =
    (product.tier === "free" || sold) && (release !== undefined || unavailable);
  if (!offered) {
    return undefined;
  }
  return {
    "@type": "Offer",
    availability: "https://schema.org/InStock",
    price: product.tier === "free" ? "0" : String(product.price),
    priceCurrency: STUDIO.store.currency,
    url,
  };
};

// `price` is the catalogue price (studio.json). Free plug-ins offer at 0 (and expose downloadUrl)
// once released (or during a release-feed outage). Paid plug-ins emit an InStock Offer only when
// this deployment can actually sell them (`sold: true`), matching the visible page's Buy button.
// Ratings are intentionally omitted until real user reviews exist.
export const productJsonLd = (
  product: Product,
  release: ProductRelease | undefined,
  image: string | undefined,
  options: ProductJsonLdOptions = {}
): Record<string, unknown> => {
  const { screenshots, sold = false, unavailable = false } = options;
  const path = pluginPath(product.slug);
  const url = absolute(path);
  const modified = nonEmpty(release?.date);
  const downloadUrl =
    product.tier === "free" ? nonEmpty(release?.url) : undefined;
  const gallery =
    screenshots !== undefined && screenshots.length > 0
      ? screenshots.map(absolute)
      : undefined;
  return {
    "@context": "https://schema.org",
    "@id": softwareId(product.slug),
    "@type": "SoftwareApplication",
    applicationCategory: "MultimediaApplication",
    applicationSubCategory: product.kind,
    dateModified: modified,
    datePublished: nonEmpty(release?.firstDate) ?? modified,
    description: product.tagline,
    ...(downloadUrl === undefined ? {} : { downloadUrl }),
    featureList: [
      ...product.features.map(([title]) => title),
      ...(release?.aax === true
        ? ["AAX Native for Pro Tools on macOS and Windows"]
        : []),
    ],
    image:
      image !== undefined && image.length > 0 ? absolute(image) : undefined,
    isAccessibleForFree: product.tier === "free",
    license: `https://spdx.org/licenses/${product.license}.html`,
    name: product.name,
    offers: productOffer(product, release, url, sold, unavailable),
    operatingSystem: Object.values(PLATFORMS).join(", "),
    publisher,
    releaseNotes: absolute(`${path}/changelog`),
    sameAs: `${STUDIO.repository}/tree/main/products/${product.slug}`,
    ...(gallery === undefined ? {} : { screenshot: gallery }),
    softwareHelp: {
      "@type": "CreativeWork",
      url: absolute(`${path}/manual`),
    },
    softwareRequirements:
      release?.aax === true
        ? "VST3, Audio Unit (macOS), AAX Native (Pro Tools on macOS and Windows), CLAP, or standalone app"
        : "VST3, Audio Unit (macOS), CLAP, or standalone host",
    softwareVersion: release?.version,
    url,
  };
};

export interface BundleJsonLdInput {
  readonly description: string;
  readonly includedSlugs: readonly ProductSlug[];
  readonly name: string;
  readonly price: number;
}

export const bundleJsonLd = ({
  description,
  includedSlugs,
  name,
  price,
}: BundleJsonLdInput): Record<string, unknown> => ({
  "@context": "https://schema.org",
  "@id": absolute("/#bundle"),
  "@type": "Product",
  brand: { "@id": publisher["@id"] },
  description,
  isRelatedTo: includedSlugs.map((slug) => ({ "@id": softwareId(slug) })),
  name,
  offers: {
    "@type": "Offer",
    availability: "https://schema.org/InStock",
    price: String(price),
    priceCurrency: STUDIO.store.currency,
    url: absolute("/#buy"),
  },
  url: absolute("/#buy"),
});

export interface FaqItem {
  readonly answer: string;
  readonly question: string;
}

export const faqJsonLd = (
  items: readonly FaqItem[]
): Record<string, unknown> => ({
  "@context": "https://schema.org",
  "@type": "FAQPage",
  mainEntity: items.map(({ answer, question }) => ({
    "@type": "Question",
    acceptedAnswer: {
      "@type": "Answer",
      text: answer,
    },
    name: question,
  })),
});

export interface ManualJsonLdInput {
  readonly description: string;
  readonly name: string;
  readonly slug: ProductSlug;
  readonly title: string;
}

export const manualJsonLd = ({
  description,
  name,
  slug,
  title,
}: ManualJsonLdInput): Record<string, unknown> => ({
  "@context": "https://schema.org",
  "@type": "TechArticle",
  about: {
    "@id": softwareId(slug),
    "@type": "SoftwareApplication",
    name,
  },
  author: { "@id": publisher["@id"] },
  description,
  headline: title,
  inLanguage: "en",
  isPartOf: { "@id": websiteId },
  publisher,
  url: absolute(`${pluginPath(slug)}/manual`),
});

export interface LearnItemSummary {
  readonly description: string;
  readonly name: string;
  readonly path: string;
}

export const learnHubJsonLd = (
  items: readonly LearnItemSummary[],
  description: string
): Record<string, unknown> => ({
  "@context": "https://schema.org",
  "@type": "CollectionPage",
  description,
  hasPart: items.map(({ description: itemDesc, name, path }) => ({
    "@type": "LearningResource",
    description: itemDesc,
    name,
    url: absolute(path),
  })),
  inLanguage: "en",
  isPartOf: { "@id": websiteId },
  name: "Field Guides",
  publisher,
  url: absolute("/learn"),
});

export const courseJsonLd = (
  chapters: readonly LearnItemSummary[]
): Record<string, unknown> => ({
  "@context": "https://schema.org",
  "@id": absolute("/learn#blind-corner"),
  "@type": "Course",
  description:
    "Build a 128-bar drum and bass track in Ableton Live across four chapters, each ending with a level-matched blind listening test and a walkthrough of the plugin C++ source.",
  educationalLevel: "Advanced",
  hasPart: chapters.map(({ description, name, path }) => ({
    "@type": "LearningResource",
    description,
    name,
    url: absolute(path),
  })),
  inLanguage: "en",
  isAccessibleForFree: true,
  name: "Blind Corner",
  provider: publisher,
  url: absolute("/learn#blind-corner"),
});

export interface LessonJsonLdInput {
  readonly aboutSlugs: readonly ProductSlug[];
  readonly description: string;
  readonly educationalLevel: string;
  readonly isPartOfCourse?: boolean | undefined;
  readonly name: string;
  readonly path: string;
  readonly teaches: string;
}

export const lessonJsonLd = ({
  aboutSlugs,
  description,
  educationalLevel,
  isPartOfCourse = false,
  name,
  path,
  teaches,
}: LessonJsonLdInput): Record<string, unknown> => ({
  "@context": "https://schema.org",
  "@type": "LearningResource",
  about: aboutSlugs.map((slug) => ({ "@id": softwareId(slug) })),
  author: { "@id": publisher["@id"] },
  description,
  educationalLevel,
  inLanguage: "en",
  isAccessibleForFree: true,
  ...(isPartOfCourse
    ? {
        isPartOf: {
          "@id": absolute("/learn#blind-corner"),
          "@type": "Course",
          name: "Blind Corner",
        },
      }
    : {}),
  learningResourceType: "Interactive guide",
  name,
  publisher,
  teaches,
  url: absolute(path),
});

export const aboutJsonLd = (
  path: string,
  name: string,
  description: string
): Record<string, unknown> => ({
  "@context": "https://schema.org",
  "@type": "AboutPage",
  author: founderPerson,
  description,
  inLanguage: "en",
  isPartOf: { "@id": websiteId },
  mainEntity: publisher,
  name,
  url: absolute(path),
});

export const contactPageJsonLd = (
  email: string,
  description: string
): Record<string, unknown> => ({
  "@context": "https://schema.org",
  "@type": "ContactPage",
  description,
  inLanguage: "en",
  isPartOf: { "@id": websiteId },
  mainEntity: {
    "@id": publisher["@id"],
    "@type": "Organization",
    contactPoint: {
      "@type": "ContactPoint",
      contactType: "customer support",
      email,
    },
    name: STUDIO.publisher,
    url: STUDIO.website,
  },
  name: "Support",
  url: absolute("/support"),
});

export interface VideoChapter {
  readonly seconds: number;
  readonly title: string;
}

export interface VideoJsonLdInput {
  readonly chapters?: readonly VideoChapter[] | undefined;
  readonly contentUrl: string;
  readonly description: string;
  readonly durationSeconds: number;
  readonly name: string;
  readonly pageUrl?: string | undefined;
  readonly thumbnailUrl: string;
  readonly uploadDate: string;
}

export const videoJsonLd = ({
  chapters,
  contentUrl,
  description,
  durationSeconds,
  name,
  pageUrl,
  thumbnailUrl,
  uploadDate,
}: VideoJsonLdInput): Record<string, unknown> => {
  const page = nonEmpty(pageUrl);
  const wholeDuration = Math.max(0, Math.round(durationSeconds));
  const clips =
    chapters !== undefined && chapters.length > 0 && page !== undefined
      ? chapters.map((chapter, index) => {
          const next = chapters[index + 1];
          const endOffset =
            next === undefined
              ? Math.max(chapter.seconds, wholeDuration)
              : next.seconds;
          return {
            "@type": "Clip",
            endOffset,
            name: chapter.title,
            startOffset: chapter.seconds,
            url: absolute(`${page}#t=${chapter.seconds}`),
          };
        })
      : undefined;
  return {
    "@context": "https://schema.org",
    "@type": "VideoObject",
    contentUrl: absolute(contentUrl),
    description,
    duration: isoDuration(durationSeconds),
    ...(clips === undefined ? {} : { hasPart: clips }),
    inLanguage: "en",
    name,
    publisher,
    thumbnailUrl: absolute(thumbnailUrl),
    uploadDate,
    ...(page === undefined ? {} : { url: absolute(page) }),
  };
};

export interface BreadcrumbItem {
  readonly name: string;
  readonly path: string;
}

export const breadcrumbTrailJsonLd = (
  items: readonly BreadcrumbItem[]
): Record<string, unknown> => ({
  "@context": "https://schema.org",
  "@type": "BreadcrumbList",
  itemListElement: items.map(({ name, path }, index) => ({
    "@type": "ListItem",
    item: absolute(path),
    name,
    position: index + 1,
  })),
});

export const breadcrumbJsonLd = (
  product: Pick<Product, "name" | "slug">
): Record<string, unknown> =>
  breadcrumbTrailJsonLd([
    { name: "Home", path: "/" },
    { name: "Plugins", path: "/plugins" },
    { name: product.name, path: pluginPath(product.slug) },
  ]);

export const catalogueJsonLd = (
  products: readonly Product[]
): Record<string, unknown> => ({
  "@context": "https://schema.org",
  "@type": "ItemList",
  itemListElement: products.map((product, index) => ({
    "@type": "ListItem",
    name: product.name,
    position: index + 1,
    url: absolute(pluginPath(product.slug)),
  })),
  name: `${STUDIO.publisher} plugins`,
});

export interface CollectionPageJsonLdInput {
  readonly description: string;
  readonly name: string;
  readonly path: string;
  readonly products: readonly Product[];
}

export const collectionPageJsonLd = ({
  description,
  name,
  path,
  products,
}: CollectionPageJsonLdInput): Record<string, unknown> => ({
  "@context": "https://schema.org",
  "@type": "CollectionPage",
  description,
  inLanguage: "en",
  isPartOf: { "@id": websiteId },
  mainEntity: {
    "@type": "ItemList",
    itemListElement: products.map((product, index) => ({
      "@type": "ListItem",
      item: {
        "@id": softwareId(product.slug),
        "@type": "SoftwareApplication",
        applicationCategory: "MultimediaApplication",
        applicationSubCategory: product.kind,
        isAccessibleForFree: product.tier === "free",
        name: product.name,
        url: absolute(pluginPath(product.slug)),
      },
      position: index + 1,
    })),
    numberOfItems: products.length,
  },
  name,
  publisher,
  url: absolute(path),
});

// Inline JSON-LD must not close its <script>: escape "<" (Next.js's own guidance).
export const serializeJsonLd = (data: unknown): string =>
  JSON.stringify(data).replaceAll("<", String.raw`\u003c`);
