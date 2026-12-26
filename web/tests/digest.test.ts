import assert from "node:assert/strict";
import { test } from "node:test";

import type { ProductSlug } from "../lib/catalog.ts";
import { PRODUCT_SLUGS, PRODUCTS_BY_SLUG, STUDIO } from "../lib/catalog.ts";
import { readProductChangelog } from "../lib/changelog-fs.ts";
import { changelogPath, parseReleaseNote } from "../lib/changelog.ts";
import type { ReleaseNoteEntry } from "../lib/changelog.ts";
import {
  composeDigest,
  composeLaunch,
  headlines,
  previousMonth,
  UNSUBSCRIBE,
} from "../lib/digest.ts";
import { underCurrentName } from "../lib/former-names.ts";
import { POSTAL_ADDRESS } from "../lib/legal.ts";
import { PAID_SLUGS, PORTAL } from "../lib/store.ts";
import { pluginPath } from "../lib/structured-data.ts";
import { PAID_ONLY } from "./listing.ts";

// Two listed plug-ins, paid ones first while any is listed.
const [FIRST, SECOND] = [
  ...PAID_SLUGS,
  ...PRODUCT_SLUGS.filter((slug) => !PAID_SLUGS.includes(slug)),
];

const note = (
  slug: ProductSlug,
  version: string,
  body: string
): ReleaseNoteEntry =>
  parseReleaseNote(
    slug,
    version,
    `# ${PRODUCTS_BY_SLUG[slug].name} ${version}\n\n${body}`,
    ""
  );

const NOTES: Record<string, ReleaseNoteEntry[]> = {
  [FIRST]: [
    note(
      FIRST,
      "1.2.0",
      [
        "Intro paragraph.",
        "## What it does",
        "- **Not news:** what it always did.",
        "## What’s new in 1.2.0",
        "- **A size menu in the top bar.** Pick 70 to 200%.",
        "- **Tone & <script>alert(1)</script> {{{contact.email}}}:** escaped.",
        "- Otherwise it works as before.",
        "## Coming from 1.0",
        "- **Not this either.**",
      ].join("\n")
    ),
    note(
      FIRST,
      "1.1.9",
      "## What's new in 1.1.9\n- **A size menu in the top bar.** Again.\n- **Older fix.**"
    ),
  ],
  [SECOND]: [note(SECOND, "0.2.0", "No list in this one.")],
};
const notesOf = (slug: ProductSlug): ReleaseNoteEntry[] => NOTES[slug] ?? [];

void test("a release's headlines are the bold lead-ins under What's new, as plain words", () => {
  assert.deepEqual(headlines(NOTES[FIRST][0]), [
    "A size menu in the top bar",
    "Tone & <script>alert(1)</script> { {{contact.email} }}",
  ]);
  const subtitled = parseReleaseNote(
    FIRST,
    "2.0.0",
    "# Name 2.0.0 — A new engine\n\nText.",
    ""
  );
  assert.deepEqual(headlines(subtitled), ["A new engine"]);
  assert.deepEqual(headlines(NOTES[SECOND][0]), ["No list in this one"]);
});

const saying = (...lines: string[]): string[] =>
  headlines(note(FIRST, "1.0.1", ["## What's new", ...lines].join("\n")));

void test("a bullet without a bold lead-in is told by its first sentence, however it is wrapped", () => {
  assert.deepEqual(
    saying(
      "- Pitch is held to 1.5 cents, e.g. Live's own Tuner agrees. It used to drift.",
      "- Press Ctrl+. to stop every",
      "  note. Press it again to start.",
      "- The files land in `Music/A. B/Presets` (see v1.2. Notes), as [the manual](https://example.com/a.b) says. More.",
      "  - A nested point.",
      "- **Check keys** names a missing hit. It is new.",
      "- **The Echo Field.** Time and feedback share one handle. It bends.",
      "* The last one",
      "",
      "A paragraph after the list."
    ),
    [
      "Pitch is held to 1.5 cents, e.g. Live's own Tuner agrees",
      "Press Ctrl+. to stop every note",
      "The files land in Music/A. B/Presets (see v1.2. Notes), as the manual says",
      "Check keys names a missing hit",
      "The Echo Field. Time and feedback share one handle",
      "The last one",
    ]
  );
});

void test("bullets under a smaller heading of What's new count, and those of the next section don't", () => {
  assert.deepEqual(
    saying(
      "### Sound",
      "- The filter opens further.",
      "## Known faults",
      "- It has one."
    ),
    ["The filter opens further"]
  );
});

void test("a point that says nothing changed is left out, unless it says something did", () => {
  assert.deepEqual(
    saying(
      "- A new thing to hear.",
      "- All 100 factory presets sound as they did.",
      "- At 44.1 and 48 kHz, all 100 factory presets sound as they did.",
      "- With the macros where they rest, all 100 factory presets sound as they did.",
      "- All 16 factory presets are unchanged.",
      "- Sessions you saved with 0.15.0 open as before.",
      "- Otherwise it sounds and works as 1.0.1 did, and sessions saved with 1.0.1 open as they were.",
      "- Sessions saved with 1.x may not play as they did."
    ),
    ["A new thing to hear", "Sessions saved with 1.x may not play as they did"]
  );
});

void test("every plug-in's newest note gives the digest and the launch mail something to say", () => {
  for (const slug of PRODUCT_SLUGS) {
    const [entry] = readProductChangelog(slug);
    assert.ok(entry !== undefined, slug);
    const month = composeDigest(
      "2026-12",
      [{ slug, version: entry.version }],
      readProductChangelog
    );
    for (const mail of [month, composeLaunch(slug, readProductChangelog)]) {
      const points = mail?.text.match(/^- .+$/gmu) ?? [];
      assert.ok(points.length > 0, `${slug} ${entry.version}: ${mail?.text}`);
      for (const text of points) {
        assert.ok(text.split(" ").length > 4, `${slug}: "${text}"`);
        assert.doesNotMatch(text, /[*`\]]|sound as they did/u, slug);
      }
    }
  }
});

void test("a launch mail says what the plug-in does, not what its last release mended", () => {
  const body = (does: string): string =>
    `${PRODUCTS_BY_SLUG[FIRST].name} is a filter\nyou play. It has two.\n\n${does}## What's new in 1.2.0\n- A fix nobody new has heard of.`;
  const launch = (does: string): string =>
    composeLaunch(FIRST, () => [note(FIRST, "1.2.0", body(does))])?.text ?? "";
  assert.ok(
    launch("").includes(
      `- ${PRODUCTS_BY_SLUG[FIRST].name} is a filter you play\n`
    )
  );
  assert.ok(
    launch("## What it does\n- It opens and closes in time.\n\n").includes(
      "- It opens and closes in time\n"
    )
  );
  assert.ok(!launch("").includes("A fix nobody"));
});

void test("what several plug-ins share is said once, above them, and new features come before fixes", () => {
  const slugs = PRODUCT_SLUGS.slice(0, 3);
  const versions = ["1.1.0", "1.1.1", "1.1.2"];
  const mail = composeDigest(
    "2026-11",
    slugs.flatMap((slug) => versions.map((version) => ({ slug, version }))),
    (slug) =>
      versions.map((version) =>
        note(
          slug,
          version,
          `## What's new\n- Presets now save on exFAT disks.\n- ${slug} is better in ${version}.`
        )
      )
  );
  assert.ok(mail !== null);
  assert.equal(mail.text.split("Presets now save on exFAT disks").length, 2);
  for (const slug of slugs) {
    const { name } = PRODUCTS_BY_SLUG[slug];
    assert.ok(
      mail.text.includes(
        `\n${name} 1.1.2\n- ${slug} is better in 1.1.0\n- ${slug} is better in 1.1.2\n- ${slug} is better in 1.1.1\n`
      ),
      mail.text
    );
  }
  assert.ok(mail.text.indexOf("exFAT") < mail.text.indexOf(slugs[0]));
  assert.ok(!mail.html.includes('<p style="margin:0 0 16px"></p>'));
});

void test("a note written under a former name is told under today's", () => {
  assert.equal(
    underCurrentName(
      "kick-stencil",
      "Kick Stencil",
      "What Datum takes, and Datum's tail"
    ),
    "What Kick Stencil takes, and Kick Stencil's tail"
  );
  const renamed = "Datum is called Kick Stencil now";
  assert.equal(
    underCurrentName("kick-stencil", "Kick Stencil", renamed),
    renamed
  );
});

void test("a month without releases makes no digest", () => {
  assert.equal(composeDigest("2026-11", [], notesOf), null);
});

void test("one product's digest names its versions, its headlines, its notes and, for a paid one, the portal", () => {
  const mail = composeDigest(
    "2026-11",
    [
      { slug: FIRST, version: "1.2.0" },
      { slug: FIRST, version: "1.1.9" },
    ],
    notesOf
  );
  assert.ok(mail !== null);
  const { name } = PRODUCTS_BY_SLUG[FIRST];
  assert.match(mail.subject, /November 2026/u);
  assert.ok(mail.text.includes(`${name} 1.1.9 and 1.2.0`), mail.text);
  assert.ok(
    mail.text.includes("- A size menu in the top bar\n- Tone"),
    mail.text
  );
  assert.equal(
    mail.text.split("A size menu in the top bar").length,
    2,
    "each point once"
  );
  assert.ok(mail.text.includes("- Older fix"));
  assert.ok(!mail.text.includes("Not news"));
  for (const part of [mail.html, mail.text]) {
    assert.ok(part.includes(`${STUDIO.website}${changelogPath(FIRST)}`));
    assert.equal(part.includes(PORTAL), PAID_SLUGS.includes(FIRST));
    assert.ok(
      part.includes(UNSUBSCRIBE),
      "every mail carries Resend's unsubscribe link"
    );
    assert.ok(
      part.includes(POSTAL_ADDRESS),
      "every mail carries the postal address"
    );
  }
});

const FREE = PRODUCT_SLUGS.find((slug) => !PAID_SLUGS.includes(slug));
const freeNotes = (slug: ProductSlug): ReleaseNoteEntry[] =>
  slug === FREE ? [note(FREE, "1.0.1", "Fixes.")] : notesOf(slug);

void test("a free plug-in's release links its download, and sends no one to the portal", () => {
  const free = FREE;
  assert.ok(free !== undefined);
  const { name } = PRODUCTS_BY_SLUG[free];
  const notes = freeNotes;
  const alone = composeDigest(
    "2026-11",
    [{ slug: free, version: "1.0.1" }],
    notes
  );
  assert.ok(alone !== null);
  assert.ok(
    alone.text.includes(
      `Download ${name}, free: ${STUDIO.website}${pluginPath(free)}`
    ),
    alone.text
  );
  assert.ok(!alone.text.includes(PORTAL), "nothing free is in the portal");
});

void test(
  "a paid plug-in's release beside a free one sends its owners to the portal",
  PAID_ONLY,
  () => {
    assert.ok(FREE !== undefined);
    const mixed = composeDigest(
      "2026-11",
      [
        { slug: FREE, version: "1.0.1" },
        { slug: FIRST, version: "1.2.0" },
      ],
      freeNotes
    );
    assert.ok(mixed !== null);
    assert.ok(mixed.text.includes("Own one of the paid plugins here?"));
    assert.ok(mixed.text.includes(PORTAL));
  }
);

void test("note text is escaped in the HTML and can't become a Resend variable", () => {
  const mail = composeDigest(
    "2026-11",
    [{ slug: FIRST, version: "1.2.0" }],
    notesOf
  );
  assert.ok(mail !== null);
  assert.ok(!mail.html.includes("<script>"));
  assert.ok(
    mail.html.includes("Tone &amp; &lt;script&gt;alert(1)&lt;/script&gt;")
  );
  assert.ok(!mail.html.includes("{{{contact"));
  assert.ok(!mail.text.includes("{{{contact"));
  const variables = mail.html.match(/\{\{\{[^}]*\}\}\}/gu) ?? [];
  assert.deepEqual(variables, [UNSUBSCRIBE]);
});

void test("a released version without its note makes no digest rather than an empty one", () => {
  assert.throws(
    () =>
      composeDigest("2026-11", [{ slug: FIRST, version: "9.9.9" }], notesOf),
    /No release note/u
  );
});

void test("several products appear in the catalogue's order, each with its own notes", () => {
  const mail = composeDigest(
    "2026-11",
    [
      { slug: SECOND, version: "0.2.0" },
      { slug: FIRST, version: "1.2.0" },
    ],
    notesOf
  );
  assert.ok(mail !== null);
  const first = mail.text.indexOf(`${PRODUCTS_BY_SLUG[FIRST].name} 1.2.0`);
  const second = mail.text.indexOf(`${PRODUCTS_BY_SLUG[SECOND].name} 0.2.0`);
  assert.ok(first !== -1 && second !== -1 && first < second, mail.text);
  assert.ok(mail.html.includes(`${STUDIO.website}${changelogPath(SECOND)}`));
});

void test("the digest covers the calendar month before the run, across a year's turn", () => {
  assert.equal(previousMonth(Date.UTC(2026, 11, 1, 9)), "2026-11");
  assert.equal(previousMonth(Date.UTC(2027, 0, 1, 0, 5)), "2026-12");
});

void test("a launch mail comes from the plug-in's newest release note in the repository", () => {
  const slug = PRODUCT_SLUGS.find(
    (candidate) => readProductChangelog(candidate).length > 0
  );
  assert.ok(slug !== undefined);
  const mail = composeLaunch(slug, readProductChangelog);
  assert.ok(mail !== null);
  const product = PRODUCTS_BY_SLUG[slug];
  assert.ok(mail.subject.includes(product.name));
  assert.ok(mail.text.includes(`${STUDIO.website}${pluginPath(slug)}`));
  assert.ok(mail.html.includes(UNSUBSCRIBE));
  assert.equal(
    composeLaunch(slug, () => []),
    null
  );
});
