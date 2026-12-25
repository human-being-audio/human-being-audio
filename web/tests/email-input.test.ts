import assert from "node:assert/strict";
import { test } from "node:test";

import {
  classifyEmail,
  EMAIL_ISSUE_MESSAGES,
  EMAIL_ISSUES,
  EMAIL_MAX_LENGTH,
  emailGhostSuffix,
  maskEmailInput,
  normalizeEmail,
  parseSubscribeReply,
  suggestEmailCorrection,
} from "../lib/email-input.ts";

void test("classifyEmail distinguishes empty, structural and format issues, and normalizes valid addresses", () => {
  assert.deepEqual(classifyEmail("  Someone+Tag@Sub.Example.TEST "), {
    email: "someone+tag@sub.example.test",
    kind: "ok",
  });
  assert.equal(
    normalizeEmail("user@xn--d1acpjx3f.xn--p1ai"),
    "user@xn--d1acpjx3f.xn--p1ai"
  );

  const cases: readonly [unknown, (typeof EMAIL_ISSUES)[number]][] = [
    ["", "empty"],
    ["   \t\n ", "empty"],
    [null, "empty"],
    [42, "empty"],
    ["no-at", "missing-at"],
    ["@example.com", "missing-local"],
    ["user@", "missing-domain"],
    ["user@localhost", "missing-tld"],
    ["user@.example.com", "invalid-domain"],
    ["user@example..com", "invalid-domain"],
    ["user@-example.com", "invalid-domain"],
    ["user@example-.com", "invalid-domain"],
    ["user@example.c", "invalid-domain"],
    ["a b@c.de", "invalid-chars"],
    ["a@b@c.de", "invalid-chars"],
    ["a@b.cd, e@f.gh", "invalid-chars"],
    ["<a@b.cd>", "invalid-chars"],
    [".a@b.cd", "invalid-chars"],
    ["a.@b.cd", "invalid-chars"],
    ["a..b@c.de", "invalid-chars"],
    [`${"a".repeat(65)}@b.cd`, "invalid-chars"],
    [`${"a".repeat(60)}@${"b".repeat(195)}.cd`, "too-long"],
  ];

  for (const [input, expectedIssue] of cases) {
    const result = classifyEmail(input);
    assert.equal(result.kind, "error", String(input));
    assert.equal(result.issue, expectedIssue, String(input));
    assert.equal(result.message, EMAIL_ISSUE_MESSAGES[expectedIssue]);
    assert.equal(normalizeEmail(input), null, String(input));
  }

  // Every status message stays concise so the fixed single-line status rail never wraps on mobile.
  for (const issue of EMAIL_ISSUES) {
    assert.ok(
      EMAIL_ISSUE_MESSAGES[issue].length <= 38,
      `${issue}: "${EMAIL_ISSUE_MESSAGES[issue]}" is too long for a single-line mobile status rail`
    );
  }
});

void test("maskEmailInput strips invalid characters, unwraps clipboard formats, normalizes domains and preserves the caret", () => {
  assert.deepEqual(maskEmailInput("alex@example.com", 4), {
    caret: 4,
    stripped: false,
    value: "alex@example.com",
  });

  // Stripping a space typed in the middle leaves the caret right where the user edited.
  assert.deepEqual(maskEmailInput("al ex@example.com", 3), {
    caret: 2,
    stripped: true,
    value: "alex@example.com",
  });

  // Duplicate @, leading/doubled domain dots, quotes and uppercase domain letters are masked live.
  assert.deepEqual(maskEmailInput("Alex@@.GMAIL..COM", 17), {
    caret: 14,
    stripped: true,
    value: "Alex@gmail.com",
  });

  // Clipboard paste formats from mail clients unwrap cleanly.
  assert.deepEqual(maskEmailInput("Sean Dearnaley <Sean@Example.COM>", 33), {
    caret: 16,
    stripped: true,
    value: "Sean@example.com",
  });
  assert.deepEqual(
    maskEmailInput("  mailto:News@Example.TEST?subject=Hello  ", 26),
    {
      caret: 17,
      stripped: true,
      value: "News@example.test",
    }
  );

  // Zero-width spaces and disallowed punctuation drop without shifting the caret past the remaining text.
  assert.deepEqual(maskEmailInput("a\u200Bb,c;@d.com", 6), {
    caret: 3,
    stripped: true,
    value: "abc@d.com",
  });

  // Respects the RFC 254-character cap.
  const long = `${"a".repeat(250)}@example.com`;
  const capped = maskEmailInput(long, long.length);
  assert.equal(capped.value.length, EMAIL_MAX_LENGTH);
  assert.equal(capped.caret, EMAIL_MAX_LENGTH);
});

void test("emailGhostSuffix offers structural guides before the domain and completable provider suffixes after @", () => {
  assert.equal(emailGhostSuffix(""), null);
  assert.equal(emailGhostSuffix("@gmail"), null);

  assert.deepEqual(emailGhostSuffix("alex"), {
    acceptable: false,
    domain: "example.com",
    full: "alex@example.com",
    suffix: "@example.com",
  });
  assert.deepEqual(emailGhostSuffix("alex@"), {
    acceptable: false,
    domain: "example.com",
    full: "alex@example.com",
    suffix: "example.com",
  });
  assert.deepEqual(emailGhostSuffix("alex@gm"), {
    acceptable: true,
    domain: "gmail.com",
    full: "alex@gmail.com",
    suffix: "ail.com",
  });
  assert.deepEqual(emailGhostSuffix("alex@pr"), {
    acceptable: true,
    domain: "proton.me",
    full: "alex@proton.me",
    suffix: "oton.me",
  });
  assert.deepEqual(emailGhostSuffix("alex@protonm"), {
    acceptable: true,
    domain: "protonmail.com",
    full: "alex@protonmail.com",
    suffix: "ail.com",
  });
  assert.equal(emailGhostSuffix("alex@gmail.com"), null);
  assert.equal(emailGhostSuffix("alex@humanbeingaudio"), null);
});

void test("suggestEmailCorrection flags common domain typos without blocking custom hosts", () => {
  assert.deepEqual(suggestEmailCorrection("alex@gmial.com"), {
    domain: "gmail.com",
    suggested: "alex@gmail.com",
  });
  assert.deepEqual(suggestEmailCorrection("Alex@OUTLOK.COM"), {
    domain: "outlook.com",
    suggested: "alex@outlook.com",
  });
  assert.deepEqual(suggestEmailCorrection("alex@proton.co"), {
    domain: "proton.me",
    suggested: "alex@proton.me",
  });
  assert.deepEqual(suggestEmailCorrection("alex@gmail.con"), {
    domain: "gmail.com",
    suggested: "alex@gmail.com",
  });
  assert.equal(suggestEmailCorrection("alex@gmail.com"), null);
  assert.equal(suggestEmailCorrection("alex@example.test"), null);
  assert.equal(suggestEmailCorrection("alex@toString.com"), null);
  assert.equal(suggestEmailCorrection("not-an-email"), null);
});

void test("parseSubscribeReply accepts only the wire shapes POST /api/email/subscribe emits", () => {
  assert.deepEqual(parseSubscribeReply({ status: "sent" }), { status: "sent" });
  assert.deepEqual(
    parseSubscribeReply({
      issue: "empty",
      message: "Enter your email address.",
      status: "address",
    }),
    {
      issue: "empty",
      message: "Enter your email address.",
      status: "address",
    }
  );
  assert.deepEqual(
    parseSubscribeReply({ message: "Try again.", status: "failed" }),
    { message: "Try again.", status: "failed" }
  );
  assert.deepEqual(
    parseSubscribeReply({ message: "Sent earlier.", status: "already" }),
    { message: "Sent earlier.", status: "already" }
  );

  for (const invalid of [
    null,
    undefined,
    "sent",
    [],
    {},
    { status: "confirmed" },
    { issue: "unknown", message: "Bad", status: "address" },
    { issue: "empty", message: "", status: "address" },
    { message: "", status: "failed" },
    { status: "already" },
  ]) {
    assert.equal(parseSubscribeReply(invalid), null, JSON.stringify(invalid));
  }
});
