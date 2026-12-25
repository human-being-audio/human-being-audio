// Browser-safe email input contract shared by the subscribe form and server/email-list.ts.
// Keeping validation, masking, typo rescue and wire replies here keeps client and server on one rule.

export const EMAIL_MAX_LENGTH = 254;
export const EMAIL_LOCAL_MAX_LENGTH = 64;
export const EMAIL_PLACEHOLDER = "you@example.com";

export const SUBSCRIBE_ALREADY_MESSAGE = "This inbox already has today’s link.";
export const SUBSCRIBE_FAILED_MESSAGE = "Couldn’t send right now. Try again.";

export const EMAIL_ISSUES = [
  "empty",
  "missing-at",
  "missing-local",
  "missing-domain",
  "missing-tld",
  "invalid-domain",
  "too-long",
  "invalid-chars",
] as const;

export type EmailIssue = (typeof EMAIL_ISSUES)[number];

export const EMAIL_ISSUE_MESSAGES = {
  empty: "Enter your email address.",
  "invalid-chars": "Remove spaces or invalid symbols.",
  "invalid-domain": "Check the domain after @.",
  "missing-at": "Add an @ and domain name.",
  "missing-domain": "Add a domain after @.",
  "missing-local": "Add your name before @.",
  "missing-tld": "Add a domain ending, like .com.",
  "too-long": "Email address is too long.",
} as const satisfies Record<EmailIssue, string>;

export type EmailCheck =
  | { readonly kind: "ok"; readonly email: string }
  | {
      readonly kind: "error";
      readonly issue: EmailIssue;
      readonly message: string;
    };

const DISALLOWED_CHARS = /[\s<>"',;\p{Cc}\p{Cf}]/u;
const DOMAIN_LABEL = /^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$/u;
const TLD_LABEL = /^(?:[a-z]{2,63}|xn--[a-z0-9-]{2,59})$/u;
const ENCLOSED_ADDRESS = /<(?<inner>[^<>]+)>/u;
const MAILTO_PREFIX = /^\s*mailto:/iu;
// Strip whitespace, control/format characters and delimiters that never belong in a bare address.
const MASK_DROP = /[\s<>"',;\p{Cc}\p{Cf}]/u;
// HTML5 pattern mirror for no-JS constraint validation before hydration enables custom errors.
export const EMAIL_HTML_PATTERN =
  "[^\\s@<>\"',;]+@[^\\s@<>\"',;]+\\.[^\\s@<>\"',;]{2,}";

const invalid = (issue: EmailIssue): EmailCheck => ({
  issue,
  kind: "error",
  message: EMAIL_ISSUE_MESSAGES[issue],
});

const validDomain = (domain: string): EmailIssue | null => {
  if (domain.length === 0) {
    return "missing-domain";
  }
  if (!domain.includes(".")) {
    return "missing-tld";
  }
  const labels = domain.split(".");
  if (labels.some((label) => !DOMAIN_LABEL.test(label))) {
    return "invalid-domain";
  }
  const tld = labels.at(-1) ?? "";
  return TLD_LABEL.test(tld) ? null : "invalid-domain";
};

// One canonical check for both the browser and server/email-list.ts.
export const classifyEmail = (input: unknown): EmailCheck => {
  if (typeof input !== "string") {
    return invalid("empty");
  }
  const email = input.trim().toLowerCase();
  if (email.length === 0) {
    return invalid("empty");
  }
  if (email.length > EMAIL_MAX_LENGTH) {
    return invalid("too-long");
  }
  if (DISALLOWED_CHARS.test(email)) {
    return invalid("invalid-chars");
  }
  const at = email.indexOf("@");
  if (at === -1) {
    return invalid("missing-at");
  }
  if (email.includes("@", at + 1)) {
    return invalid("invalid-chars");
  }
  const local = email.slice(0, at);
  if (local.length === 0) {
    return invalid("missing-local");
  }
  if (
    local.length > EMAIL_LOCAL_MAX_LENGTH ||
    local.startsWith(".") ||
    local.endsWith(".") ||
    local.includes("..")
  ) {
    return invalid("invalid-chars");
  }
  const domain = email.slice(at + 1);
  const domainIssue = validDomain(domain);
  if (domainIssue !== null) {
    return invalid(domainIssue);
  }
  return { email, kind: "ok" };
};

// A lower-cased address, or null for anything that isn't one.
export const normalizeEmail = (input: unknown): string | null => {
  const checked = classifyEmail(input);
  return checked.kind === "ok" ? checked.email : null;
};

export interface MaskedEmail {
  readonly caret: number | null;
  readonly stripped: boolean;
  readonly value: string;
}

// Extract the address from clipboard forms like "Name <a@b.com>" or "mailto:a@b.com".
const unwrapClipboardAddress = (
  raw: string,
  caret: number | null
): { readonly caret: number | null; readonly text: string } => {
  const inner = ENCLOSED_ADDRESS.exec(raw)?.groups?.inner;
  if (inner !== undefined && inner.includes("@")) {
    return { caret: caret === null ? null : inner.length, text: inner };
  }
  const mailto = MAILTO_PREFIX.exec(raw);
  if (mailto !== null) {
    const rest = raw.slice(mailto[0].length);
    const query = rest.indexOf("?");
    const stripped = query === -1 ? rest : rest.slice(0, query);
    return {
      caret:
        caret === null
          ? null
          : Math.min(stripped.length, Math.max(0, caret - mailto[0].length)),
      text: stripped,
    };
  }
  return { caret, text: raw };
};

// Live input mask: strips spaces and disallowed punctuation, prevents a second @ or doubled dots in
// the domain, lowercases the domain as you type, caps at 254 chars, and preserves the caret index.
export const maskEmailInput = (
  raw: string,
  caret: number | null = null
): MaskedEmail => {
  const unwrapped = unwrapClipboardAddress(raw, caret);
  const source = unwrapped.text;
  const sourceCaret =
    unwrapped.caret === null
      ? null
      : Math.max(0, Math.min(unwrapped.caret, source.length));

  let out = "";
  let seenAt = false;
  let nextCaret = sourceCaret === null ? null : 0;
  let utf16Index = 0;

  for (const char of source) {
    let kept = "";
    if (!MASK_DROP.test(char) && out.length + char.length <= EMAIL_MAX_LENGTH) {
      if (char === "@") {
        if (!seenAt) {
          seenAt = true;
          kept = "@";
        }
      } else if (seenAt) {
        const lower = char.toLowerCase();
        // Domain labels never start with a dot immediately after @ or contain consecutive dots.
        const badDot =
          lower === "." && (out.endsWith("@") || out.endsWith("."));
        if (!badDot) {
          kept = lower;
        }
      } else {
        kept = char;
      }
    }
    out += kept;
    if (
      sourceCaret !== null &&
      nextCaret !== null &&
      utf16Index < sourceCaret &&
      kept.length > 0
    ) {
      nextCaret += kept.length;
    }
    utf16Index += char.length;
  }

  return {
    caret: nextCaret,
    stripped: out !== raw,
    value: out,
  };
};

// Ordered by common personal-email frequency so short prefixes resolve to the likeliest host.
const COMMON_DOMAINS = [
  "gmail.com",
  "icloud.com",
  "outlook.com",
  "proton.me",
  "protonmail.com",
  "yahoo.com",
  "hotmail.com",
  "fastmail.com",
  "live.com",
  "me.com",
  "hey.com",
  "pm.me",
] as const;

export interface EmailGhost {
  // True when Tab / ArrowRight / tap can commit a real provider domain; false for structural guides.
  readonly acceptable: boolean;
  readonly domain: string;
  readonly full: string;
  readonly suffix: string;
}

// Inline ghost mask shown immediately after the caret while typing.
export const emailGhostSuffix = (value: string): EmailGhost | null => {
  if (value.length === 0 || value.length >= EMAIL_MAX_LENGTH) {
    return null;
  }
  const at = value.indexOf("@");
  if (at === -1) {
    return {
      acceptable: false,
      domain: "example.com",
      full: `${value}@example.com`,
      suffix: "@example.com",
    };
  }
  const local = value.slice(0, at);
  if (local.length === 0) {
    return null;
  }
  const domain = value.slice(at + 1).toLowerCase();
  if (domain.length === 0) {
    return {
      acceptable: false,
      domain: "example.com",
      full: `${local}@example.com`,
      suffix: "example.com",
    };
  }
  const match = COMMON_DOMAINS.find(
    (candidate) =>
      candidate.startsWith(domain) && candidate.length > domain.length
  );
  if (match === undefined) {
    return null;
  }
  const full = `${local}@${match}`;
  if (full.length > EMAIL_MAX_LENGTH) {
    return null;
  }
  return {
    acceptable: true,
    domain: match,
    full,
    suffix: match.slice(domain.length),
  };
};

const DOMAIN_TYPOS: Readonly<Record<string, string>> = {
  "fastmail.co": "fastmail.com",
  "fastmial.com": "fastmail.com",
  "gamil.com": "gmail.com",
  "gmal.com": "gmail.com",
  "gmaill.com": "gmail.com",
  "gmail.cm": "gmail.com",
  "gmail.co": "gmail.com",
  "gmail.con": "gmail.com",
  "gmail.cmo": "gmail.com",
  "gmail.ocm": "gmail.com",
  "gmail.om": "gmail.com",
  "gmial.com": "gmail.com",
  "gnail.com": "gmail.com",
  "hotmal.com": "hotmail.com",
  "hotmial.com": "hotmail.com",
  "hotmail.co": "hotmail.com",
  "hotmail.con": "hotmail.com",
  "iclod.com": "icloud.com",
  "icloud.co": "icloud.com",
  "icloud.con": "icloud.com",
  "icloud.cm": "icloud.com",
  "outllok.com": "outlook.com",
  "outlok.com": "outlook.com",
  "outlook.co": "outlook.com",
  "outlook.con": "outlook.com",
  "proton.cm": "proton.me",
  "proton.co": "proton.me",
  "protonmail.co": "protonmail.com",
  "protonmail.con": "protonmail.com",
  "protonmial.com": "protonmail.com",
  "yaho.com": "yahoo.com",
  "yahoo.co": "yahoo.com",
  "yahoo.con": "yahoo.com",
};

export interface EmailSuggestion {
  readonly domain: string;
  readonly suggested: string;
}

// Non-blocking domain typo suggestion for an otherwise syntactically valid email address.
export const suggestEmailCorrection = (
  input: string
): EmailSuggestion | null => {
  const checked = classifyEmail(input);
  if (checked.kind !== "ok") {
    return null;
  }
  const at = checked.email.indexOf("@");
  const local = checked.email.slice(0, at);
  const domain = checked.email.slice(at + 1);
  const replacement = Object.hasOwn(DOMAIN_TYPOS, domain)
    ? DOMAIN_TYPOS[domain]
    : undefined;
  if (replacement === undefined) {
    return null;
  }
  const suggested = `${local}@${replacement}`;
  return suggested.length <= EMAIL_MAX_LENGTH
    ? { domain: replacement, suggested }
    : null;
};

export type SubscribeReply =
  | { readonly status: "sent" }
  | {
      readonly status: "address";
      readonly issue: EmailIssue;
      readonly message: string;
    }
  // Today's confirmation went to this inbox under another form of the address: none was sent.
  | { readonly status: "already"; readonly message: string }
  | { readonly status: "failed"; readonly message: string };

const isEmailIssue = (value: unknown): value is EmailIssue =>
  EMAIL_ISSUES.some((issue) => issue === value);

// Reads the JSON body of POST /api/email/subscribe without trusting the wire payload.
export const parseSubscribeReply = (input: unknown): SubscribeReply | null => {
  if (typeof input !== "object" || input === null || !("status" in input)) {
    return null;
  }
  const status: unknown = Reflect.get(input, "status");
  if (status === "sent") {
    return { status: "sent" };
  }
  const message: unknown = Reflect.get(input, "message");
  if (
    (status === "already" || status === "failed") &&
    typeof message === "string" &&
    message.length > 0
  ) {
    return { message, status };
  }
  const issue: unknown = Reflect.get(input, "issue");
  if (
    status === "address" &&
    isEmailIssue(issue) &&
    typeof message === "string" &&
    message.length > 0
  ) {
    return { issue, message, status: "address" };
  }
  return null;
};
