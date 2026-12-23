// Where a visit came from, as the link that brought it says: the five utm_* parameters, the names
// Polar's own checkout links save on an order (https://polar.sh/docs/features/checkout/links.md).
// The site carries them from the page a visitor lands on to the checkout it opens, so the order
// records the post, video or email that sent it. Nothing here imports the catalogue: the browser
// loads this module.

export const UTM_KEYS = [
  "utm_source",
  "utm_medium",
  "utm_campaign",
  "utm_content",
  "utm_term",
] as const;

export type UtmKey = (typeof UTM_KEYS)[number];
export type Utm = Partial<Record<UtmKey, string>>;

// Long enough for any campaign name an ad platform writes, short of Polar's 500-character metadata
// values and Vercel's 255-character event properties.
export const UTM_MAX_LENGTH = 100;

// The studio's own links. A source names the place, a medium the kind of place, a campaign what
// the link promotes: by default the plugin's slug or "bundle", or a launch or newsletter issue.
export const MEDIUMS = [
  "email",
  "video",
  "social",
  "press",
  "listing",
  "paid",
  "referral",
] as const;
export type Medium = (typeof MEDIUMS)[number];

export const SOURCES = {
  bpb: "press",
  discord: "social",
  instagram: "social",
  kvr: "listing",
  meta: "paid",
  newsletter: "email",
  reddit: "social",
  tiktok: "social",
  youtube: "video",
} as const satisfies Record<string, Medium>;
export type Source = keyof typeof SOURCES;

// A creator's own link: source creator-<their name>, medium referral.
export const CREATOR_PREFIX = "creator-";

const NAME = /^[a-z0-9]+(?:-[a-z0-9]+)*$/u;
const NAME_MAX_LENGTH = 40;

export const isName = (value: string): boolean =>
  value.length <= NAME_MAX_LENGTH && NAME.test(value);

const isSource = (value: string): value is Source =>
  Object.hasOwn(SOURCES, value);

// The medium a source's links use, or null for a source outside the scheme.
export const mediumOf = (source: string): Medium | null => {
  if (isSource(source)) {
    return SOURCES[source];
  }
  return source.startsWith(CREATOR_PREFIX) &&
    isName(source.slice(CREATOR_PREFIX.length))
    ? "referral"
    : null;
};

export interface TrackedLinkInput {
  // A path on the site, with its fragment if any: "/plugins/nitride", "/#buy".
  path: string;
  source: string;
  campaign: string;
  content?: string;
}

// The link one channel posts. Throws on a source outside the scheme or a name that isn't
// lower-case words joined by hyphens, so a typo never splits a channel's orders in two.
export const trackedLink = (
  { campaign, content, path, source }: TrackedLinkInput,
  origin: string
): string => {
  const medium = mediumOf(source);
  if (medium === null) {
    throw new Error(
      `utm_source "${source}" is not in the scheme: use one of ${Object.keys(SOURCES).join(", ")} or ${CREATOR_PREFIX}<name>`
    );
  }
  for (const [key, value] of [
    ["utm_campaign", campaign],
    ["utm_content", content],
  ] as const) {
    if (value !== undefined && !isName(value)) {
      throw new Error(
        `${key} "${value}" must be lower-case letters and digits joined by hyphens, at most ${NAME_MAX_LENGTH} characters`
      );
    }
  }
  const url = new URL(path, origin);
  url.searchParams.set("utm_source", source);
  url.searchParams.set("utm_medium", medium);
  url.searchParams.set("utm_campaign", campaign);
  if (content !== undefined) {
    url.searchParams.set("utm_content", content);
  }
  return url.href;
};

// The utm_* values a query string carries, or null when it carries none. A value is kept as sent,
// trimmed; one that is empty or longer than UTM_MAX_LENGTH is dropped.
export const readUtm = (params: URLSearchParams): Utm | null => {
  const utm: Utm = {};
  for (const key of UTM_KEYS) {
    const value = params.get(key)?.trim() ?? "";
    if (value.length > 0 && value.length <= UTM_MAX_LENGTH) {
      utm[key] = value;
    }
  }
  return Object.keys(utm).length > 0 ? utm : null;
};

// `href` with the visit's utm_* added, unless the link already names its own.
export const withUtm = (href: string, utm: Utm): string => {
  const url = new URL(href);
  if (UTM_KEYS.some((key) => url.searchParams.has(key))) {
    return href;
  }
  for (const key of UTM_KEYS) {
    const value = utm[key];
    if (value !== undefined) {
      url.searchParams.set(key, value);
    }
  }
  return url.href;
};

// The tab's session storage holds the landing page's utm_* until the tab closes, so a visitor
// who reads three pages before buying still buys from the link that brought them. A later
// landing with its own utm_* replaces them; a page without any keeps them.
export const UTM_STORAGE_KEY = "hba_utm";

type SessionStore = Pick<Storage, "getItem" | "setItem">;

export const rememberUtm = (search: string, store: SessionStore): void => {
  const utm = readUtm(new URLSearchParams(search));
  if (utm !== null) {
    store.setItem(UTM_STORAGE_KEY, JSON.stringify(utm));
  }
};

export const recallUtm = (store: SessionStore): Utm | null => {
  const raw = store.getItem(UTM_STORAGE_KEY);
  if (raw === null) {
    return null;
  }
  try {
    const parsed: unknown = JSON.parse(raw);
    if (typeof parsed !== "object" || parsed === null) {
      return null;
    }
    const params = new URLSearchParams();
    for (const [key, value] of Object.entries(parsed)) {
      if (typeof value === "string") {
        params.set(key, value);
      }
    }
    return readUtm(params);
  } catch {
    return null;
  }
};
