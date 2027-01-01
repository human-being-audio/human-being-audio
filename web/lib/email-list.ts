import { createHash, createHmac, timingSafeEqual } from "node:crypto";

import { EXPERIMENTS, isProductSlug } from "./catalog.ts";
import { escapeHtml } from "./digest.ts";
import { normalizeEmail } from "./email-input.ts";
import { SUPPORT_EMAIL } from "./store.ts";
import { isName } from "./utm.ts";

export { normalizeEmail } from "./email-input.ts";

// The email list lives in Resend: the site stores nothing. Resend sends the one mail the site
// sends by itself, the confirmation of a signup here. Every other mail is a draft broadcast that
// the owner reads and sends from Resend's dashboard. The programs that talk to Resend and Polar
// are in server/email-list.ts; what is here is plain.

// The slug of the unticked checkbox the owner adds to every product's checkout in Polar.
export const OPT_IN_FIELD = "email-updates";
export const SIGNING_SECRET_MIN = 32;
export const LINK_RECOVERY =
  "Check our latest email or sign up again. We send one link per inbox per day. If you already asked today, try again tomorrow.";

export const TOKEN_DAYS = 3;

export const DAY_MS = 86_400_000;
export const LOOK_BACK_DAYS = 3;

// Vercel calls each scheduled route with CRON_SECRET as a bearer token.
export const cronAuthorized = (request: Request, secret: string): boolean => {
  const given = Buffer.from(request.headers.get("authorization") ?? "");
  const expected = Buffer.from(`Bearer ${secret}`);
  return given.length === expected.length && timingSafeEqual(given, expected);
};

const sign = (payload: string, secret: string): string =>
  createHmac("sha256", secret).update(payload).digest("base64url");

// A confirmation token: the address and an expiry, signed with EMAIL_SIGNING_SECRET. The expiry
// falls at the end of a whole day, so asking twice on one day makes the same token and the same
// mail, which Resend's idempotency key then sends once.
export const signToken = (
  email: string,
  secret: string,
  now: number = Date.now()
): string => {
  const expires = (Math.floor(now / DAY_MS) + TOKEN_DAYS + 1) * DAY_MS;
  const payload = `${Buffer.from(email).toString("base64url")}.${expires / 1000}`;
  return `${payload}.${sign(payload, secret)}`;
};

export type TokenCheck =
  | { readonly kind: "ok"; readonly email: string }
  | { readonly kind: "expired" }
  | { readonly kind: "invalid" };

const TOKEN = /^(?<address>[\w-]+)\.(?<expires>\d{1,12})\.(?<mac>[\w-]{43})$/u;

export const verifyToken = (
  token: unknown,
  secret: string,
  now: number = Date.now()
): TokenCheck => {
  const groups =
    typeof token === "string" ? TOKEN.exec(token)?.groups : undefined;
  if (
    groups?.address === undefined ||
    groups.expires === undefined ||
    groups.mac === undefined
  ) {
    return { kind: "invalid" };
  }
  const given = Buffer.from(groups.mac);
  const expected = Buffer.from(
    sign(`${groups.address}.${groups.expires}`, secret)
  );
  if (given.length !== expected.length || !timingSafeEqual(given, expected)) {
    return { kind: "invalid" };
  }
  if (now >= Number(groups.expires) * 1000) {
    return { kind: "expired" };
  }
  const email = normalizeEmail(
    Buffer.from(groups.address, "base64url").toString("utf-8")
  );
  return email === null ? { kind: "invalid" } : { email, kind: "ok" };
};

export const SIGNUP_STATUSES = [
  "sent",
  "confirmed",
  "expired",
  "invalid",
  "address",
  "failed",
] as const;
export type SignupStatus = (typeof SIGNUP_STATUSES)[number];

export const isSignupStatus = (input: unknown): input is SignupStatus =>
  SIGNUP_STATUSES.some((status) => status === input);

// Where the signup and confirm routes send the visitor: /email, saying what happened.
export const statusPage = (url: URL, status: SignupStatus): Response =>
  Response.redirect(
    new URL(`/email?${new URLSearchParams({ status }).toString()}`, url),
    303
  );

// Where a request to join came from, for the count in server/analytics.ts: the plug-in whose page
// held the form and the visit's utm_source. They go no further than that count. The mail and its
// link carry neither, so nothing Resend keeps puts them beside an address.
export interface SignupTags {
  readonly product?: string;
  readonly source?: string;
}

const tagged = (input: unknown, allowed: (tag: string) => boolean) =>
  typeof input === "string" && allowed(input) ? input : undefined;

// The tags a form sent, each kept only if it is a plug-in the site shows or a source shaped like
// the scheme's (lib/utm.ts), so a forged post can't fill the counts with its own words.
export const signupTags = (product: unknown, source: unknown): SignupTags => {
  const slug = tagged(
    product,
    (tag) =>
      isProductSlug(tag) ||
      EXPERIMENTS.some((experiment) => experiment.slug === tag)
  );
  const from = tagged(source, isName);
  return {
    ...(slug === undefined ? {} : { product: slug }),
    ...(from === undefined ? {} : { source: from }),
  };
};

export const confirmLink = (origin: string, token: string): string =>
  `${origin}/email/confirm?${new URLSearchParams({ token }).toString()}`;

export interface Mail {
  readonly subject: string;
  readonly html: string;
  readonly text: string;
}

export interface Confirmation {
  readonly to: string;
  readonly mail: Mail;
  // Resend sends one mail a key, and an inbox has one key a day: asking twice for one address
  // makes the same mail, and asking under another plus-tag makes a mail Resend refuses.
  readonly idempotencyKey: string;
}

// An address without its plus-tag: mail to a+one@ and a+two@ lands in the inbox of a@.
const inboxOf = (email: string): string =>
  email.replace(/(?<=.)\+[^@]*(?=@)/u, "");

// The confirmation of a signup on the site: the only mail the site sends by itself.
export const confirmation = (
  email: string,
  origin: string,
  secret: string,
  now: number
): Confirmation => {
  const link = confirmLink(origin, signToken(email, secret, now));
  const lines = [
    "Someone, we hope you, asked for Human Being Audio's email at this address: about one a month on what changed in our plugins, plus one when a new plugin comes out.",
    `To join, open this link within ${TOKEN_DAYS} days and press Confirm:`,
    link,
    "If it wasn't you, ignore this email and you won't hear from us again.",
    `Questions: ${SUPPORT_EMAIL}`,
  ];
  return {
    idempotencyKey: `confirm/${createHash("sha256").update(inboxOf(email)).digest("hex")}/${Math.floor(now / DAY_MS)}`,
    mail: {
      html: lines
        .map((line) =>
          line === link
            ? `<p><a href="${escapeHtml(link)}">Confirm your email</a></p>`
            : `<p>${escapeHtml(line)}</p>`
        )
        .join("\n"),
      subject: "Confirm your email for Human Being Audio",
      text: lines.join("\n\n"),
    },
    to: email,
  };
};

// What the daily run reads of a Polar order (server/polar.ts).
export interface BuyerOrder {
  readonly status: string;
  readonly custom_field_data?: Readonly<Record<string, unknown>> | undefined;
  readonly customer: { readonly email?: string | null | undefined };
}

// The buyers to add from Polar's orders: paid, with the opt-in box ticked, each address once.
export const optedInEmails = (orders: readonly BuyerOrder[]): string[] => [
  ...new Set(
    orders.flatMap((order) => {
      const email =
        order.status === "paid" &&
        order.custom_field_data?.[OPT_IN_FIELD] === true
          ? normalizeEmail(order.customer.email)
          : null;
      return email === null ? [] : [email];
    })
  ),
];

const ANY_ADDRESS =
  /[^\s"'`<>()[\]{},;:/\\?#&=@]*(?:@|%40)[^\s"'`<>()[\]{},;:/\\?#&=@]*/giu;

// A vendor's words with every address in them, plain, inside a URL or cut short, taken out: what
// a log line may keep. A vendor's refusal can quote the request it refused.
export const withoutAddresses = (text: string): string =>
  text.replaceAll(ANY_ADDRESS, "<address>");
