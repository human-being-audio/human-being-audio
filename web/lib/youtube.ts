import { FAMILIES, isProductSlug, PRODUCTS, STUDIO } from "./catalog.ts";
import type { Product, ProductSlug } from "./catalog.ts";
import { manualPath } from "./manuals.ts";
import { PRODUCT_MEDIA } from "./media.ts";
import type { ProductVideoMedia } from "./media.ts";
import { formatsLine, studioDescription } from "./press.ts";
import { pluginPath } from "./structured-data.ts";
import { trackedLink } from "./utm.ts";

// The studio's YouTube channel and one upload per plugin's Product Sessions film, written from the
// site's and the film's own data, so a video says what the plugin's page says. scripts/
// youtube-copy.ts prints it for the owner to paste into YouTube Studio; nothing here talks to
// YouTube.

// YouTube's limits: https://developers.google.com/youtube/v3/docs/videos (snippet.title,
// snippet.description) and https://developers.google.com/youtube/v3/docs/channels
// (brandingSettings.channel.description). Chapters: https://support.google.com/youtube/answer/9884579
export const TITLE_MAX_CHARACTERS = 100;
export const DESCRIPTION_MAX_BYTES = 5000;
export const CHANNEL_DESCRIPTION_MAX_CHARACTERS = 1000;
export const CHAPTER_MIN_SECONDS = 10;
const CHAPTERS_MIN = 3;
const FORBIDDEN = /[<>]/u;

// Where each film's sections start, as film/src/Sessions.tsx cuts them at 30 fps: three sections
// 336 frames apart from frame 168, and the return at 1176. The 168-frame opener is shorter than a
// YouTube chapter can be, so the first chapter starts at 0:00 and takes it in.
export const SESSION_FPS = 30;
export const SESSION_FRAMES = 1680;
export const SECTION_FRAMES = [0, 168 + 336, 168 + 336 * 2, 1176] as const;

// The film's order, in which its posters number the sessions, and each film's four section titles.
export interface Sessions {
  order: readonly ProductSlug[];
  titles: ReadonlyMap<ProductSlug, readonly string[]>;
}

export interface Chapter {
  seconds: number;
  title: string;
}

export interface VideoCopy {
  product: Product;
  session: number;
  title: string;
  description: string;
  chapters: readonly Chapter[];
  // Files under web/public, as the site serves them.
  file: string;
  captions: string;
  poster: string;
}

export interface Playlist {
  title: string;
  products: readonly Product[];
}

export interface ChannelCopy {
  name: string;
  description: string;
  links: readonly { title: string; url: string }[];
  playlists: readonly Playlist[];
}

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null && !Array.isArray(value);

const isTitled = (value: unknown): value is { title: string } =>
  isRecord(value) && typeof value.title === "string";

// film/series/direction.json's keys are the order; its instruments/ and effects/ chapters.json
// hold each film's sections. Slugs the catalogue doesn't list are left out.
export const parseSessions = (
  direction: unknown,
  ...chapterFiles: unknown[]
): Sessions => {
  if (!isRecord(direction)) {
    throw new Error(
      "film/series/direction.json must map each product's slug to its film"
    );
  }
  const titles = new Map<ProductSlug, readonly string[]>();
  for (const file of chapterFiles) {
    if (!isRecord(file)) {
      throw new Error(
        "film/series/*/chapters.json must map each product's slug to its chapters"
      );
    }
    for (const [slug, items] of Object.entries(file)) {
      if (!isProductSlug(slug)) {
        continue;
      }
      if (!Array.isArray(items) || !items.every(isTitled)) {
        throw new Error(
          `film/series chapters for ${slug} must each have a title`
        );
      }
      titles.set(
        slug,
        items.map(({ title }) => title)
      );
    }
  }
  const order = Object.keys(direction).filter(isProductSlug);
  return { order, titles };
};

const link = (path: string, campaign: string, content: string): string =>
  trackedLink({ campaign, content, path, source: "youtube" }, STUDIO.website);

const names = (products: readonly Product[]): string =>
  new Intl.ListFormat("en-GB").format(products.map(({ name }) => name));

// As YouTube's chapter help writes them: 00:00, 00:17.
const timestamp = (seconds: number): string =>
  [Math.floor(seconds / 60), seconds % 60]
    .map((part) => String(part).padStart(2, "0"))
    .join(":");

const mp4Of = (video: ProductVideoMedia): string => {
  const mp4 = video.sources.find(({ type }) => type.startsWith("video/mp4"));
  if (mp4 === undefined) {
    throw new Error(
      `${video.title} has no MP4: YouTube takes the MP4 the site serves`
    );
  }
  return mp4.src;
};

const chaptersOf = (titles: readonly string[] | undefined): Chapter[] =>
  titles?.length === SECTION_FRAMES.length
    ? SECTION_FRAMES.map((frame, index) => ({
        seconds: Math.round(frame / SESSION_FPS),
        title: titles[index] ?? "",
      }))
    : [];

// Every listed plugin with a film, in the film's session order: the order to publish them in.
export const videoCopies = (sessions: Sessions): VideoCopy[] =>
  PRODUCTS.flatMap((product) => {
    const { slug } = product;
    const video = PRODUCT_MEDIA[slug]?.video;
    const session = sessions.order.indexOf(slug) + 1;
    if (video === undefined || session === 0) {
      return [];
    }
    const chapters = video.chapters ?? chaptersOf(sessions.titles.get(slug));
    const description = [
      // The two lines YouTube shows before "more".
      product.tagline,
      link(pluginPath(slug), slug, "page"),
      "",
      video.caption,
      "",
      ...chapters.map(({ seconds, title }) => `${timestamp(seconds)} ${title}`),
      "",
      product.body,
      "",
      ...(product.tier === "free"
        ? [
            slug === "afterbar"
              ? "Free experimental plug-in. AI features require your OpenAI API key and incur usage charges. Features and saved projects can change."
              : "Free.",
            "",
          ]
        : []),
      `${formatsLine()}.`,
      `Manual: ${link(manualPath(slug), slug, "manual")}`,
      `Every ${STUDIO.publisher} plugin: ${link("/", slug, "catalogue")}`,
      `Source: ${STUDIO.repository}/tree/main/products/${slug}`,
    ].join("\n");
    return [
      {
        captions: video.captions,
        chapters,
        description,
        file: mp4Of(video),
        poster: video.poster,
        product,
        session,
        title: `${product.name}: ${product.kind} | ${STUDIO.publisher}`,
      },
    ];
  }).toSorted((a, b) => a.session - b.session);

export const channelCopy = (sessions: Sessions): ChannelCopy => {
  const [aiAndSource, catalogue] = studioDescription();
  const free = PRODUCTS.filter(({ tier }) => tier === "free");
  const website = link("/", "channel", "about");
  return {
    description: [
      catalogue,
      aiAndSource,
      `Each video plays one plugin, and its description says what you hear. ${names(free)} are free.`,
      `Downloads, manuals and audio demos: ${website}`,
      `Source: ${STUDIO.repository}`,
    ].join("\n\n"),
    links: [
      { title: STUDIO.publisher, url: website },
      { title: "Source on GitHub", url: STUDIO.repository },
    ],
    name: STUDIO.publisher,
    playlists: [
      {
        products: videoCopies(sessions).map(({ product }) => product),
        title: "Product Sessions",
      },
      ...FAMILIES.map(({ id, label }) => ({
        products: PRODUCTS.filter(({ family }) => family === id),
        title: label,
      })),
      { products: free, title: "Free plugins" },
    ],
  };
};

// UTF-16 units, never fewer than the characters YouTube counts.
const characters = (text: string): number => text.length;
const bytes = (text: string): number => new TextEncoder().encode(text).length;

const chapterProblems = (
  name: string,
  chapters: readonly Chapter[],
  duration: number
): string[] => {
  if (chapters.length < CHAPTERS_MIN || chapters[0]?.seconds !== 0) {
    return [
      `${name}: chapters need at least ${CHAPTERS_MIN}, the first at 00:00`,
    ];
  }
  const ends = [...chapters.slice(1).map(({ seconds }) => seconds), duration];
  return chapters.flatMap(({ seconds, title }, index) =>
    (ends[index] ?? 0) - seconds < CHAPTER_MIN_SECONDS
      ? [
          `${name}: the chapter "${title}" is shorter than ${CHAPTER_MIN_SECONDS} seconds`,
        ]
      : []
  );
};

// What YouTube would refuse, or play without chapters, one line each; empty when the copy can be
// pasted as it is.
export const youtubeProblems = (
  channel: ChannelCopy,
  videos: readonly VideoCopy[]
): string[] => {
  const problems: string[] = [];
  if (characters(channel.description) > CHANNEL_DESCRIPTION_MAX_CHARACTERS) {
    problems.push(
      `The channel description is ${characters(channel.description)} characters, over ${CHANNEL_DESCRIPTION_MAX_CHARACTERS}`
    );
  }
  if (FORBIDDEN.test(channel.description)) {
    problems.push("The channel description holds < or >");
  }
  for (const { chapters, description, product, title } of videos) {
    if (characters(title) > TITLE_MAX_CHARACTERS) {
      problems.push(
        `${product.name}: the title is ${characters(title)} characters, over ${TITLE_MAX_CHARACTERS}`
      );
    }
    if (bytes(description) > DESCRIPTION_MAX_BYTES) {
      problems.push(
        `${product.name}: the description is ${bytes(description)} bytes, over ${DESCRIPTION_MAX_BYTES}`
      );
    }
    if (FORBIDDEN.test(title) || FORBIDDEN.test(description)) {
      problems.push(`${product.name}: the title or description holds < or >`);
    }
    problems.push(
      ...chapterProblems(
        product.name,
        chapters,
        PRODUCT_MEDIA[product.slug]?.video?.seconds ?? 0
      )
    );
  }
  return problems;
};
