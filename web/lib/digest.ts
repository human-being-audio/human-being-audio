import type { ProductSlug } from "./catalog.ts";
import {
  isProductSlug,
  PRODUCT_SLUGS,
  PRODUCTS_BY_SLUG,
  STUDIO,
} from "./catalog.ts";
import type { ReleaseNoteEntry } from "./changelog.ts";
import { changelogPath, compareVersionsDesc } from "./changelog.ts";
import type { Mail } from "./email-list.ts";
import type { JsonReader } from "./releases.ts";
import { api, readJson, RELEASE_TAG } from "./releases.ts";
import { BUNDLE, EDITION_SLUGS, nameOf, PAID_SLUGS, PORTAL } from "./store.ts";
import { pluginPath } from "./structured-data.ts";

// The list's mail: a monthly "What's new" from the release notes the changelog pages show, and a
// launch mail for one plug-in. Both become drafts in Resend for the owner to read and send.
export type NotesOf = (slug: ProductSlug) => readonly ReleaseNoteEntry[];

export interface PublishedRelease {
  readonly slug: ProductSlug;
  readonly version: string;
}

type Inline = string | { readonly text: string; readonly href: string };

interface Section {
  readonly title: string;
  readonly points: readonly string[];
  readonly links: readonly { readonly text: string; readonly href: string }[];
}

interface Letter {
  readonly subject: string;
  readonly heading: string;
  readonly intro: readonly Inline[][];
  readonly sections: readonly Section[];
  readonly outro: readonly Inline[][];
}

export const UNSUBSCRIBE = "{{{RESEND_UNSUBSCRIBE_URL}}}";
const MAX_POINTS = 4;
const PAID = new Set<string>(PAID_SLUGS);

const isRecord = (input: unknown): input is Record<string, unknown> =>
  typeof input === "object" && input !== null;

// A note's text as plain words, with no Markdown and nothing Resend would read as a variable.
const plain = (markdown: string): string =>
  markdown
    .replaceAll(/\[(?<label>[^\]]*)\]\([^)]*\)/gu, "$<label>")
    .replaceAll(/[*_`]/gu, "")
    .replaceAll("{{", "{ {")
    .replaceAll("}}", "} }")
    .trim()
    .replace(/[.:]$/u, "");

const SECTION_HEAD = /^#{1,3}\s/u;
const LEAD = /^[-*]\s+\*\*(?<lead>.+?)\*\*/u;

// The bold lead-ins of a note's bullets under the first heading `heading` matches.
const leads = (entry: ReleaseNoteEntry, heading: RegExp): string[] => {
  const lines = entry.body.split(/\r?\n/u);
  const start = lines.findIndex((line) => heading.test(line));
  if (start === -1) {
    return [];
  }
  const points: string[] = [];
  for (const line of lines.slice(start + 1)) {
    if (SECTION_HEAD.test(line)) {
      break;
    }
    const lead = LEAD.exec(line)?.groups?.lead;
    if (lead !== undefined) {
      points.push(plain(lead));
    }
  }
  return points;
};

const WHATS_NEW = /^#{2,3}\s+What[’']s new\b/iu;
const WHAT_IT_DOES = /^#{2,3}\s+What it does\b/iu;

// A release's headline points: its "What's new" bullets' bold lead-ins, else the note's subtitle.
export const headlines = (entry: ReleaseNoteEntry): string[] => {
  const points = leads(entry, WHATS_NEW);
  if (points.length > 0) {
    return points;
  }
  return entry.subtitle === undefined ? [] : [plain(entry.subtitle)];
};

export const escapeHtml = (text: string): string =>
  text
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;")
    .replaceAll("'", "&#39;");

const inlineHtml = (parts: readonly Inline[]): string =>
  parts
    .map((part) =>
      typeof part === "string"
        ? escapeHtml(part)
        : `<a href="${escapeHtml(part.href)}" style="color:#4b3fd1">${escapeHtml(part.text)}</a>`
    )
    .join("");

const inlineText = (parts: readonly Inline[]): string =>
  parts
    .map((part) =>
      typeof part === "string" ? part : `${part.text} (${part.href})`
    )
    .join("");

const footer = (postalAddress: string): Inline[][] => [
  [
    `You get this email because you joined the ${STUDIO.publisher} email list on our site or at checkout. `,
    { href: UNSUBSCRIBE, text: "Unsubscribe" },
    ".",
  ],
  [`${STUDIO.publisher}, ${postalAddress}`],
];

const P = 'style="margin:0 0 16px"';

const render = (letter: Letter, postalAddress: string): Mail => {
  const html = [
    '<div style="font-family:system-ui,-apple-system,Segoe UI,sans-serif;font-size:16px;line-height:1.5;color:#1d1b26;max-width:560px">',
    `<h1 style="font-size:22px;margin:0 0 16px">${escapeHtml(letter.heading)}</h1>`,
    ...letter.intro.map((parts) => `<p ${P}>${inlineHtml(parts)}</p>`),
    ...letter.sections.flatMap((section) => [
      `<h2 style="font-size:18px;margin:24px 0 8px">${escapeHtml(section.title)}</h2>`,
      ...(section.points.length > 0
        ? [
            `<ul style="margin:0 0 8px;padding-left:20px">${section.points.map((point) => `<li>${escapeHtml(point)}</li>`).join("")}</ul>`,
          ]
        : []),
      `<p ${P}>${section.links.map((link) => inlineHtml([link])).join(" · ")}</p>`,
    ]),
    ...letter.outro.map((parts) => `<p ${P}>${inlineHtml(parts)}</p>`),
    '<hr style="border:0;border-top:1px solid #d9d6e3;margin:24px 0">',
    ...footer(postalAddress).map(
      (parts) =>
        `<p style="margin:0 0 8px;font-size:13px;color:#5d5a6b">${inlineHtml(parts)}</p>`
    ),
    "</div>",
  ].join("\n");
  const text = [
    letter.heading,
    ...letter.intro.map(inlineText),
    ...letter.sections.map((section) =>
      [
        section.title,
        ...section.points.map((point) => `- ${point}`),
        ...section.links.map((link) => `${link.text}: ${link.href}`),
      ].join("\n")
    ),
    ...letter.outro.map(inlineText),
    "--",
    ...footer(postalAddress).map(inlineText),
  ].join("\n\n");
  return { html, subject: letter.subject, text };
};

const absolute = (path: string): string => `${STUDIO.website}${path}`;
const andList = new Intl.ListFormat("en", { type: "conjunction" });

export const monthLabel = (month: string): string =>
  new Intl.DateTimeFormat("en-GB", {
    month: "long",
    timeZone: "UTC",
    year: "numeric",
  }).format(new Date(`${month}-01T00:00:00Z`));

// The calendar month before `now`, in UTC, as YYYY-MM.
export const previousMonth = (now: number = Date.now()): string => {
  const date = new Date(now);
  return new Date(Date.UTC(date.getUTCFullYear(), date.getUTCMonth() - 1, 1))
    .toISOString()
    .slice(0, 7);
};

// Paid plug-ins' releases published on GitHub during `month` (YYYY-MM): drafts and pre-releases
// are left out, as the site's release list leaves them out.
export const releasesInMonth = async (
  month: string,
  read: JsonReader = readJson
): Promise<PublishedRelease[]> => {
  const found: PublishedRelease[] = [];
  for (let page = 1; page <= 20; page += 1) {
    // oxlint-disable-next-line no-await-in-loop -- each page says whether there is another
    const rows = await read(`${api}/releases?per_page=100&page=${page}`);
    if (!Array.isArray(rows)) {
      throw new TypeError("Expected a GitHub release list");
    }
    for (const row of rows) {
      const groups = isRecord(row)
        ? RELEASE_TAG.exec(typeof row.tag_name === "string" ? row.tag_name : "")
            ?.groups
        : undefined;
      if (
        isRecord(row) &&
        groups?.slug !== undefined &&
        groups.version !== undefined &&
        isProductSlug(groups.slug) &&
        PAID.has(groups.slug) &&
        row.draft !== true &&
        row.prerelease !== true &&
        typeof row.published_at === "string" &&
        row.published_at.startsWith(month)
      ) {
        found.push({
          slug: groups.slug,
          version: groups.version,
        });
      }
    }
    if (rows.length < 100) {
      break;
    }
  }
  return found;
};

const changelogLink = (slug: ProductSlug) => ({
  href: absolute(changelogPath(slug)),
  text: "Full release notes",
});

// One "What's new" for the month's releases, or null when there were none.
export const composeDigest = (
  month: string,
  releases: readonly PublishedRelease[],
  notesOf: NotesOf,
  postalAddress: string
): Mail | null => {
  const sections: Section[] = [];
  for (const slug of PRODUCT_SLUGS) {
    const versions = [
      ...new Set(releases.filter((r) => r.slug === slug).map((r) => r.version)),
    ].toSorted((a, b) => compareVersionsDesc(b, a));
    if (versions.length > 0) {
      const entries = notesOf(slug).filter((entry) =>
        versions.includes(entry.version)
      );
      // A release without its note here means the notes didn't reach the server: no draft then.
      const missing = versions.filter(
        (version) => !entries.some((entry) => entry.version === version)
      );
      if (missing.length > 0) {
        throw new Error(`No release note for ${slug} ${missing.join(", ")}`);
      }
      const points = entries.flatMap(headlines);
      sections.push({
        links: [changelogLink(slug)],
        points: [...new Set(points)].slice(0, MAX_POINTS),
        title: `${PRODUCTS_BY_SLUG[slug].name} ${andList.format(versions)}`,
      });
    }
  }
  if (sections.length === 0) {
    return null;
  }
  const label = monthLabel(month);
  return render(
    {
      heading: `What's new: ${label}`,
      intro: [[`What changed in our plugins in ${label}.`]],
      outro: [
        [
          "Own one of these? The new version is in your ",
          { href: PORTAL, text: "customer portal" },
          ": sign in with the email you bought with, download it and install it over the old one.",
        ],
      ],
      sections,
      subject: `What's new in ${STUDIO.publisher} plugins, ${label}`,
    },
    postalAddress
  );
};

// The launch mail for one plug-in, from its newest release note, or null without one.
export const composeLaunch = (
  slug: ProductSlug,
  notesOf: NotesOf,
  postalAddress: string
): Mail | null => {
  const [entry] = notesOf(slug);
  if (entry === undefined) {
    return null;
  }
  const product = PRODUCTS_BY_SLUG[slug];
  const described = leads(entry, WHAT_IT_DOES);
  const points = described.length > 0 ? described : headlines(entry);
  return render(
    {
      heading: `${product.name} ${entry.version}`,
      intro: [[product.tagline]],
      outro: EDITION_SLUGS.includes(slug)
        ? [
            [
              `If you have ${nameOf(BUNDLE)}, ${product.name} is already in your `,
              { href: PORTAL, text: "customer portal" },
              ".",
            ],
          ]
        : [],
      sections: [
        {
          links: [
            {
              href: absolute(pluginPath(slug)),
              text: `${product.name} on our site`,
            },
            changelogLink(slug),
          ],
          points: points.slice(0, MAX_POINTS),
          title: `What ${product.name} does`,
        },
      ],
      subject: `New from ${STUDIO.publisher}: ${product.name}`,
    },
    postalAddress
  );
};
