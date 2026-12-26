import type { ProductSlug } from "./catalog.ts";
import { PRODUCT_SLUGS, PRODUCTS_BY_SLUG, STUDIO } from "./catalog.ts";
import type { ReleaseNoteEntry } from "./changelog.ts";
import { changelogPath } from "./changelog.ts";
import type { Mail } from "./email-list.ts";
import { underCurrentName } from "./former-names.ts";
import { POSTAL_ADDRESS } from "./legal.ts";
import { BUNDLE, EDITION_SLUGS, nameOf, PAID_SLUGS, PORTAL } from "./store.ts";
import { pluginPath } from "./structured-data.ts";
import { compareVersionsDesc } from "./versions.ts";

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
// In a month with many plug-ins each says less, so the mail stays one people read to the end.
const MANY_PLUGINS = 8;
const MAX_POINTS_OF_MANY = 2;
// A point this many plug-ins make is said once, above them.
const SHARED_BY = 3;
const PAID = new Set<string>(PAID_SLUGS);

// A note's text as plain words, with no Markdown and nothing Resend would read as a variable.
const plain = (markdown: string): string =>
  markdown
    .replaceAll(/\[(?<label>[^\]]*)\]\([^)]*\)/gu, "$<label>")
    .replaceAll(/[*_`]/gu, "")
    .replaceAll("{{", "{ {")
    .replaceAll("}}", "} }")
    .trim()
    .replace(/[.:]$/u, "");

const HEADING = /^(?<level>#{1,6})\s/u;
const BULLET = /^[-*]\s+(?<text>.*)$/u;
// A bold lead-in stands alone: it ends its own sentence, or the bullet ends with it.
const LEAD = /^\*\*(?<lead>.+?)(?:(?<=[.:!?])\*\*|\*\*(?=$|:))/u;
// Full stops the segmenter takes for a sentence's end: an abbreviation's before a capital, and the key's in "Ctrl+.".
const RUNS_ON = /(?:\b(?:e\.g|i\.e|vs|approx|incl)|\+)\.\s*$/iu;
const sentences = new Intl.Segmenter("en", { granularity: "sentence" });

// A label ("The Echo Field.") or an aside ("Try Silver Tines.") says too little on its own.
const FEWEST_WORDS = 4;
const isBrief = (text: string): boolean =>
  text.trim().split(/\s+/u).length < FEWEST_WORDS;

// A passage's first sentence, as plain words, with the next one when the first is only a few words. A full stop
// inside code or brackets doesn't end it.
export const firstSentence = (markdown: string): string => {
  const spans: string[] = [];
  const kept = markdown.replaceAll(/`[^`]*`|\([^()]*\)/gu, (span) => {
    spans.push(span);
    return `\uE000${spans.length - 1}\uE001`;
  });
  let sentence = "";
  for (const { segment } of sentences.segment(kept)) {
    sentence += segment;
    if (!RUNS_ON.test(sentence) && !isBrief(sentence)) {
      break;
    }
  }
  return plain(
    sentence.replaceAll(
      /\uE000(?<index>\d+)\uE001/gu,
      (_span, index: string) => spans[Number(index)] ?? ""
    )
  );
};

const pointOf = (bullet: string): string => {
  const lead = LEAD.exec(bullet)?.groups?.lead;
  return lead === undefined || isBrief(lead)
    ? firstSentence(bullet)
    : plain(lead);
};

// The lines under the first heading `heading` matches, its own smaller headings included.
const sectionOf = (lines: readonly string[], heading: RegExp): string[] => {
  const start = lines.findIndex((line) => heading.test(line));
  if (start === -1) {
    return [];
  }
  const level = HEADING.exec(lines[start] ?? "")?.groups?.level.length ?? 0;
  const rest = lines.slice(start + 1);
  const end = rest.findIndex(
    (line) => (HEADING.exec(line)?.groups?.level.length ?? 7) <= level
  );
  return end === -1 ? rest : rest.slice(0, end);
};

// Top-level bullets, each with its wrapped lines joined. A nested list explains its bullet and is left out.
const bullets = (lines: readonly string[]): string[] => {
  const found: string[] = [];
  let open = false;
  for (const line of lines) {
    const text = BULLET.exec(line)?.groups?.text;
    if (text !== undefined) {
      found.push(text.trim());
      open = true;
    } else if (
      line.trim() === "" ||
      HEADING.test(line) ||
      BULLET.test(line.trim())
    ) {
      open = false;
    } else if (open) {
      found.push(`${found.pop() ?? ""} ${line.trim()}`);
    }
  }
  return found;
};

// The first sentence of the first paragraph before any heading, or nothing.
const opening = (lines: readonly string[]): string[] => {
  const start = lines.findIndex((line) => line.trim() !== "");
  const [first] = lines.slice(start);
  if (first === undefined || HEADING.test(first) || BULLET.test(first)) {
    return [];
  }
  const rest = lines.slice(start);
  const end = rest.findIndex(
    (line) => line.trim() === "" || HEADING.test(line) || BULLET.test(line)
  );
  return [
    firstSentence(
      (end === -1 ? rest : rest.slice(0, end))
        .map((line) => line.trim())
        .join(" ")
    ),
  ];
};

const NOTHING_CHANGED =
  /\b(?:sounds?|works?|opens?|loads?|plays?)\b[^.]*\bas (?:before|(?:it|they) (?:did|were)|\d+\.\d+\.\d+ did)\b|\b(?:is|are) unchanged$|^Otherwise\b|\b(?:stays?|stayed) (?:where|as) (?:it|they)\b/iu;
const news = (points: readonly string[]): string[] =>
  points.filter(
    (text) =>
      text !== "" && (/\bnot\b/u.test(text) || !NOTHING_CHANGED.test(text))
  );

const WHATS_NEW = /^#{2,3}\s+What[’']s new\b/iu;
const WHAT_IT_DOES = /^#{2,3}\s+What it does\b/iu;
const linesOf = (entry: ReleaseNoteEntry): string[] =>
  entry.body.split(/\r?\n/u);

// A release's headline points, in the note's order: what its "What's new" bullets say, each by its bold
// lead-in or its first sentence. Without any, the note's subtitle, else its other bullets, else what it opens with.
export const headlines = (entry: ReleaseNoteEntry): string[] => {
  const lines = linesOf(entry);
  const changed = sectionOf(lines, WHATS_NEW);
  const points = news(bullets(changed).map(pointOf));
  if (points.length > 0) {
    return points;
  }
  if (entry.subtitle !== undefined) {
    return [plain(entry.subtitle)];
  }
  const said = [
    opening(changed),
    bullets(lines).map(pointOf),
    opening(lines),
  ].find((found) => news(found).length > 0);
  return news(said ?? []);
};

// What a plug-in does: its note's "What it does" points, else the sentence the note opens with.
const abilities = (entry: ReleaseNoteEntry): string[] => {
  const lines = linesOf(entry);
  const points = bullets(sectionOf(lines, WHAT_IT_DOES)).map(pointOf);
  return points.length > 0 ? points : opening(lines);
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

const footer: readonly Inline[][] = [
  [
    `You get this email because you joined the ${STUDIO.publisher} email list on our site or at checkout. `,
    { href: UNSUBSCRIBE, text: "Unsubscribe" },
    ".",
  ],
  [`${STUDIO.publisher}, ${POSTAL_ADDRESS}`],
];

const P = 'style="margin:0 0 16px"';

const render = (letter: Letter): Mail => {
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
      ...(section.links.length > 0
        ? [
            `<p ${P}>${section.links.map((link) => inlineHtml([link])).join(" · ")}</p>`,
          ]
        : []),
    ]),
    ...letter.outro.map((parts) => `<p ${P}>${inlineHtml(parts)}</p>`),
    '<hr style="border:0;border-top:1px solid #d9d6e3;margin:24px 0">',
    ...footer.map(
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
    ...footer.map(inlineText),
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

const changelogLink = (slug: ProductSlug) => ({
  href: absolute(changelogPath(slug)),
  text: "Full release notes",
});

// New features before fixes: a patch release's notes come after those of the month's larger ones.
const isPatch = (entry: ReleaseNoteEntry): boolean =>
  !/^\d+\.\d+\.0(?:-|$)/u.test(entry.version);
const byInterest = (a: ReleaseNoteEntry, b: ReleaseNoteEntry): number =>
  Number(isPatch(a)) - Number(isPatch(b)) ||
  compareVersionsDesc(a.version, b.version);

// The points at least SHARED_BY of the plug-ins make, most widely made first.
const sharedPoints = (perPlugin: readonly (readonly string[])[]): string[] => {
  const makers = new Map<string, number>();
  for (const text of perPlugin.flat()) {
    makers.set(text, (makers.get(text) ?? 0) + 1);
  }
  return [...makers]
    .filter(([, count]) => count >= SHARED_BY)
    .toSorted(([, a], [, b]) => b - a)
    .map(([text]) => text);
};

// One "What's new" for the month's releases, or null when there were none.
export const composeDigest = (
  month: string,
  releases: readonly PublishedRelease[],
  notesOf: NotesOf
): Mail | null => {
  const updates: { slug: ProductSlug; versions: string[]; points: string[] }[] =
    [];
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
      const points = entries
        .toSorted(byInterest)
        .flatMap(headlines)
        .map((text) =>
          underCurrentName(slug, PRODUCTS_BY_SLUG[slug].name, text)
        );
      updates.push({ points: [...new Set(points)], slug, versions });
    }
  }
  const shared = sharedPoints(updates.map(({ points }) => points));
  const most = updates.length > MANY_PLUGINS ? MAX_POINTS_OF_MANY : MAX_POINTS;
  const sections = updates.map(({ points, slug, versions }): Section => {
    const { name } = PRODUCTS_BY_SLUG[slug];
    const own = points.filter((text) => !shared.includes(text));
    return {
      // A buyer's new version is in the portal (the outro); a free one is on its page.
      links: PAID.has(slug)
        ? [changelogLink(slug)]
        : [
            {
              href: absolute(pluginPath(slug)),
              text: `Download ${name}, free`,
            },
            changelogLink(slug),
          ],
      points: (own.length > 0 ? own : points.slice(0, 1)).slice(0, most),
      title: `${name} ${versions.length > 2 ? versions.at(-1) : andList.format(versions)}`,
    };
  });
  const paid = updates.filter(({ slug }) => PAID.has(slug)).length;
  if (sections.length === 0) {
    return null;
  }
  const label = monthLabel(month);
  const owners =
    paid === sections.length
      ? "Own one of these?"
      : "Own one of the paid plugins here?";
  return render({
    heading: `What's new: ${label}`,
    intro: [[`What changed in our plugins in ${label}.`]],
    outro:
      paid === 0
        ? []
        : [
            [
              `${owners} The new version is in your `,
              { href: PORTAL, text: "customer portal" },
              ": sign in with the email you bought with, download it and install it over the old one.",
            ],
          ],
    sections:
      shared.length > 0
        ? [
            {
              links: [],
              points: shared.slice(0, MAX_POINTS),
              title: "In several of them",
            },
            ...sections,
          ]
        : sections,
    subject: `What's new in ${STUDIO.publisher} plugins, ${label}`,
  });
};

// The launch mail for one plug-in, from its newest release note, or null without one.
export const composeLaunch = (
  slug: ProductSlug,
  notesOf: NotesOf
): Mail | null => {
  const [entry] = notesOf(slug);
  if (entry === undefined) {
    return null;
  }
  const product = PRODUCTS_BY_SLUG[slug];
  return render({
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
        points: abilities(entry).slice(0, MAX_POINTS),
        title: `What ${product.name} does`,
      },
    ],
    subject: `New from ${STUDIO.publisher}: ${product.name}`,
  });
};
