import { createHash, createHmac, timingSafeEqual } from "node:crypto";
import { setTimeout as wait } from "node:timers/promises";

import { EXPERIMENTS, isProductSlug } from "./catalog.ts";
import type { FetchLike } from "./checkout.ts";
import { polarHeaders } from "./checkout.ts";
import { escapeHtml } from "./digest.ts";
import type { StoreEnv } from "./store.ts";
import { polarApi, SUPPORT_EMAIL } from "./store.ts";
import { isName } from "./utm.ts";

// The email list lives in Resend: the site stores nothing. Resend sends the one mail the site
// sends by itself, the confirmation of a signup here. Every other mail is a draft broadcast that
// the owner reads and sends from Resend's dashboard, so nothing here calls a broadcast's send.
export interface EmailListConfig {
  readonly apiKey: string;
  readonly segmentId: string;
  readonly from: string;
  readonly postalAddress: string;
  readonly signingSecret: string;
  readonly cronSecret: string;
}

// The slug of the unticked checkbox the owner adds to every product's checkout in Polar.
export const OPT_IN_FIELD = "email-updates";
export const SIGNING_SECRET_MIN = 32;
export const TOKEN_DAYS = 3;

const DAY_MS = 86_400_000;
const RESEND = "https://api.resend.com";

const isRecord = (input: unknown): input is Record<string, unknown> =>
  typeof input === "object" && input !== null;

const field = (input: unknown, key: string): unknown =>
  isRecord(input) ? input[key] : undefined;

const value = (env: StoreEnv, name: string): string | null => {
  const raw = env[name]?.trim() ?? "";
  return raw.length > 0 ? raw : null;
};

// The one gate. Null until every variable the list needs is set: then no form shows, the privacy
// and support pages say nothing about a list, and the scheduled routes do nothing.
export const emailList = (
  env: StoreEnv = process.env
): EmailListConfig | null => {
  const apiKey = value(env, "RESEND_API_KEY");
  const segmentId = value(env, "RESEND_SEGMENT_ID");
  const from = value(env, "EMAIL_FROM");
  const postalAddress = value(env, "EMAIL_POSTAL_ADDRESS");
  const signingSecret = value(env, "EMAIL_SIGNING_SECRET");
  const cronSecret = value(env, "CRON_SECRET");
  const polarToken = value(env, "POLAR_ACCESS_TOKEN");
  if (
    apiKey === null ||
    segmentId === null ||
    from === null ||
    postalAddress === null ||
    signingSecret === null ||
    signingSecret.length < SIGNING_SECRET_MIN ||
    cronSecret === null ||
    polarToken === null
  ) {
    return null;
  }
  return {
    apiKey,
    cronSecret,
    from,
    postalAddress,
    segmentId,
    signingSecret,
  };
};

// Vercel calls each scheduled route with CRON_SECRET as a bearer token.
export const cronAuthorized = (
  request: Request,
  config: EmailListConfig
): boolean => {
  const given = Buffer.from(request.headers.get("authorization") ?? "");
  const expected = Buffer.from(`Bearer ${config.cronSecret}`);
  return given.length === expected.length && timingSafeEqual(given, expected);
};

const ADDRESS = /^[^\s@<>"',;]+@[^\s@<>"',;]+\.[^\s@<>"',;]+$/u;

// A lower-cased address, or null for anything that isn't one.
export const normalizeEmail = (input: unknown): string | null => {
  if (typeof input !== "string") {
    return null;
  }
  const email = input.trim().toLowerCase();
  return email.length <= 254 && ADDRESS.test(email) ? email : null;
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

// One call to Resend's API. Resend allows a few requests a second, so a 429 waits and tries again.
const resend = async (
  config: EmailListConfig,
  path: string,
  init: { method: string; body?: unknown; headers?: Record<string, string> },
  send: FetchLike
): Promise<Response> => {
  for (let attempt = 1; ; attempt += 1) {
    // oxlint-disable-next-line no-await-in-loop -- a retry must wait for the answer before it
    const response = await send(`${RESEND}${path}`, {
      ...(init.body === undefined ? {} : { body: JSON.stringify(init.body) }),
      headers: {
        Authorization: `Bearer ${config.apiKey}`,
        "Content-Type": "application/json",
        ...init.headers,
      },
      method: init.method,
      signal: AbortSignal.timeout(8000),
    });
    if (response.status !== 429 || attempt === 3) {
      return response;
    }
    // oxlint-disable-next-line no-await-in-loop -- the wait is the retry's point
    await wait(1100);
  }
};

const expectOk = async (response: Response, what: string): Promise<void> => {
  if (response.ok) {
    return;
  }
  let detail = "";
  try {
    detail = await response.text();
  } catch {
    detail = "";
  }
  throw new Error(
    `Resend ${what} returned ${response.status}: ${detail.slice(0, 300)}`
  );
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

// The confirmation of a signup on the site: the only mail the site sends by itself.
export const sendConfirmation = async (
  config: EmailListConfig,
  email: string,
  origin: string,
  send: FetchLike = fetch,
  now: number = Date.now()
): Promise<void> => {
  const link = confirmLink(origin, signToken(email, config.signingSecret, now));
  const lines = [
    "Someone, we hope you, asked for Human Being Audio's email at this address: about one a month on what changed in our plugins, plus one when a new plugin comes out.",
    `To join, open this link within ${TOKEN_DAYS} days and press Confirm:`,
    link,
    "If it wasn't you, ignore this email and you won't hear from us again.",
    `Questions: ${SUPPORT_EMAIL}`,
  ];
  const response = await resend(
    config,
    "/emails",
    {
      body: {
        from: config.from,
        html: lines
          .map((line) =>
            line === link
              ? `<p><a href="${escapeHtml(link)}">Confirm your email</a></p>`
              : `<p>${escapeHtml(line)}</p>`
          )
          .join("\n"),
        subject: "Confirm your email for Human Being Audio",
        text: lines.join("\n\n"),
        to: [email],
      },
      headers: {
        "Idempotency-Key": `confirm/${createHash("sha256").update(email).digest("hex")}/${Math.floor(now / DAY_MS)}`,
      },
      method: "POST",
    },
    send
  );
  // 409: the same request is still running.
  if (response.status !== 409) {
    await expectOk(response, "email");
  }
};

// Adds an address to the list's segment, creating the contact if Resend has none. `resubscribe`
// is for an address confirmed on the site; a buyer's checkbox never undoes an unsubscribe. True
// when the call put the address on the list, false when it was there and subscribed already.
export const upsertContact = async (
  config: EmailListConfig,
  email: string,
  { resubscribe }: { resubscribe: boolean },
  send: FetchLike = fetch
): Promise<boolean> => {
  const path = `/contacts/${encodeURIComponent(email)}`;
  let existing = await resend(config, path, { method: "GET" }, send);
  if (existing.status === 404) {
    const created = await resend(
      config,
      "/contacts",
      {
        body: {
          email,
          segments: [{ id: config.segmentId }],
          unsubscribed: false,
        },
        method: "POST",
      },
      send
    );
    if (created.ok) {
      return true;
    }
    // A second press of Confirm may have created the contact meanwhile: then carry on with it.
    existing = await resend(config, path, { method: "GET" }, send);
    if (existing.status === 404) {
      await expectOk(created, "contact create");
    }
  }
  await expectOk(existing, "contact read");
  const contact: unknown = await existing.json();
  const id = isRecord(contact) ? contact.id : undefined;
  if (typeof id !== "string" || id.length === 0) {
    throw new Error("Resend contact read answered without an id");
  }
  const contactPath = `/contacts/${encodeURIComponent(id)}`;
  const rejoined = resubscribe && field(contact, "unsubscribed") === true;
  if (resubscribe) {
    await expectOk(
      await resend(
        config,
        contactPath,
        { body: { unsubscribed: false }, method: "PATCH" },
        send
      ),
      "contact update"
    );
  }
  // A buyer is read again on each of the days the daily run looks back over: add them once.
  const memberships = await resend(
    config,
    `${contactPath}/segments`,
    { method: "GET" },
    send
  );
  await expectOk(memberships, "segment list");
  const found: unknown = await memberships.json();
  const segments =
    isRecord(found) && Array.isArray(found.data) ? found.data : [];
  if (segments.some((segment) => field(segment, "id") === config.segmentId)) {
    return rejoined;
  }
  await expectOk(
    await resend(
      config,
      `${contactPath}/segments/${encodeURIComponent(config.segmentId)}`,
      { method: "POST" },
      send
    ),
    "segment add"
  );
  return true;
};

export interface Mail {
  readonly subject: string;
  readonly html: string;
  readonly text: string;
}

// Creates a broadcast to the list and leaves it a draft: the owner reviews and sends it in
// Resend's dashboard. Returns the draft's id.
export const createDraft = async (
  config: EmailListConfig,
  mail: Mail,
  send: FetchLike = fetch
): Promise<string> => {
  const response = await resend(
    config,
    "/broadcasts",
    {
      body: {
        from: config.from,
        html: mail.html,
        segment_id: config.segmentId,
        subject: mail.subject,
        text: mail.text,
      },
      method: "POST",
    },
    send
  );
  await expectOk(response, "broadcast create");
  const created: unknown = await response.json();
  const id =
    typeof created === "object" && created !== null && "id" in created
      ? created.id
      : undefined;
  return typeof id === "string" ? id : "";
};

// The buyers to add from Polar's orders: paid, with the opt-in box ticked, each address once.
export const optedInEmails = (orders: readonly unknown[]): string[] => {
  const emails = new Set<string>();
  for (const order of orders) {
    if (
      isRecord(order) &&
      order.status === "paid" &&
      isRecord(order.custom_field_data) &&
      order.custom_field_data[OPT_IN_FIELD] === true &&
      isRecord(order.customer)
    ) {
      const email = normalizeEmail(order.customer.email);
      if (email !== null) {
        emails.add(email);
      }
    }
  }
  return [...emails];
};

const MAX_PAGES = 50;

// Paid orders created since `since`, every page of them.
export const paidOrdersSince = async (
  since: Date,
  env: StoreEnv = process.env,
  send: FetchLike = fetch
): Promise<unknown[]> => {
  const orders: unknown[] = [];
  for (let page = 1; page <= MAX_PAGES; page += 1) {
    const query = new URLSearchParams({
      created_after: since.toISOString(),
      limit: "100",
      page: String(page),
      status: "paid",
    });
    // oxlint-disable-next-line no-await-in-loop -- each page says whether there is another
    const response = await send(`${polarApi(env)}/orders/?${query}`, {
      headers: polarHeaders(env),
      method: "GET",
      signal: AbortSignal.timeout(8000),
    });
    if (!response.ok) {
      throw new Error(`Polar orders returned ${response.status}`);
    }
    // oxlint-disable-next-line no-await-in-loop -- as above
    const payload: unknown = await response.json();
    if (!isRecord(payload) || !Array.isArray(payload.items)) {
      throw new Error("Polar orders answered without items");
    }
    const items: readonly unknown[] = payload.items;
    orders.push(...items);
    const maxPage = isRecord(payload.pagination)
      ? payload.pagination.max_page
      : undefined;
    if (typeof maxPage !== "number" || page >= maxPage) {
      return orders;
    }
  }
  return orders;
};

export const LOOK_BACK_DAYS = 3;

// The daily run: every buyer who ticked the box in the last few days goes on the list. Running
// over days already done changes nothing, so a missed day is caught up by the next.
export const addOptedInBuyers = async (
  config: EmailListConfig,
  env: StoreEnv = process.env,
  send: FetchLike = fetch,
  now: number = Date.now()
): Promise<{ listed: number; failed: number }> => {
  const orders = await paidOrdersSince(
    new Date(now - LOOK_BACK_DAYS * DAY_MS),
    env,
    send
  );
  let listed = 0;
  let failed = 0;
  for (const email of optedInEmails(orders)) {
    try {
      // oxlint-disable-next-line no-await-in-loop -- one at a time keeps under Resend's rate limit
      await upsertContact(config, email, { resubscribe: false }, send);
      listed += 1;
    } catch (error) {
      failed += 1;
      console.error(error instanceof Error ? error.message : String(error));
    }
  }
  return { listed, failed };
};
