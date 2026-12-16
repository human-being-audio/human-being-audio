import assert from "node:assert/strict";
import { existsSync, readdirSync, readFileSync } from "node:fs";
import path from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

import { Option, Result, Schema } from "effect";

// The files a script, a plug-in's test or a person writes and the site imports as JSON. lib/ reads
// them typed by inference, which takes "Paid" for a tier and a missing price for none, and it can't
// decode them itself: it loads no Effect. So each file's contract is held here, and a file that
// breaks it fails CI with every error in it before a page is built from it.
//
// lib/catalog.ts is imported inside the tests that need it: it throws on a tier or a price it can't
// read, and the decoding test should still list every error.

const repo = fileURLToPath(new URL("../..", import.meta.url));

const read = (file: string): unknown => {
  const parsed: unknown = JSON.parse(
    readFileSync(path.join(repo, file), "utf-8")
  );
  return parsed;
};

// Every error in the value at once, each at its path, or "" when it keeps the contract.
const breaches = (
  schema: Schema.ConstraintDecoder<unknown>,
  value: unknown
): string => {
  const decoded = Schema.decodeUnknownResult(schema, {
    errors: "all",
    reportInput: true,
  })(value);
  return Result.isFailure(decoded) ? decoded.failure.message : "";
};

const holds = (
  what: string,
  schema: Schema.ConstraintDecoder<unknown>,
  value: unknown,
  todo: string
) => {
  const found = breaches(schema, value);
  if (found !== "") {
    assert.fail(`${what} breaks its contract:\n${found}\n${todo}`);
  }
};

const Text = Schema.NonEmptyString;

// A file's entries, so each is checked by itself and one bad entry hides no error in another
// (a check on a whole object runs only once every field in it holds).
const entriesOf = (value: unknown): Readonly<Record<string, unknown>> =>
  Option.getOrElse(
    Schema.decodeUnknownOption(Schema.Record(Schema.String, Schema.Unknown))(
      value
    ),
    () => ({})
  );

// studio.json: written by hand, read by factory/catalog.py, factory/release/release.py and the site.
const StudioProduct = Schema.Struct({
  artifacts: Text,
  bundle: Text,
  firstEdition: Schema.optionalKey(Schema.Int),
  kind: Schema.optionalKey(Schema.Literals(["browser", "composer"])),
  license: Text,
  manufacturerCode: Text,
  name: Text,
  pluginCode: Text,
  price: Schema.optionalKey(Schema.Finite.check(Schema.isGreaterThan(0))),
  stage: Schema.optionalKey(Schema.Literals(["development", "experiment"])),
  tier: Schema.Literals(["free", "paid"]),
}).check(
  Schema.makeFilter(({ firstEdition, price, stage, tier }) => [
    ...(stage === undefined && tier === "paid" && price === undefined
      ? [
          {
            issue:
              'Missing: a released paid plug-in is sold at its price. Give it one, or a "stage" until it is sold',
            path: ["price"],
          },
        ]
      : []),
    ...(stage === undefined && tier === "paid" && firstEdition === undefined
      ? [
          {
            issue:
              "Missing: a released paid plug-in joins the bundle in an edition. Give it that edition's year",
            path: ["firstEdition"],
          },
        ]
      : []),
    ...(stage === "experiment" && tier !== "free"
      ? [
          {
            issue:
              'An experiment is free, as /lab says: set its tier to "free"',
            path: ["tier"],
          },
        ]
      : []),
  ])
);

const retired = (slug: string) =>
  Schema.Struct({
    bundle: Text,
    companions: Schema.optionalKey(
      Schema.Record(
        Schema.String,
        Schema.Struct({ bundle: Text, name: Text, pluginCode: Text })
      )
    ),
    finalRelease: Schema.String.check(
      Schema.isPattern(
        new RegExp(`^${RegExp.escape(slug)}/v\\d+\\.\\d+\\.\\d+$`, "u"),
        {
          message: `Expected ${slug}'s own last release's tag, ${slug}/vX.Y.Z`,
        }
      )
    ),
    license: Text,
    manufacturerCode: Text,
    name: Text,
    pluginCode: Text,
    retired: Schema.String.check(
      Schema.isPattern(/^\d{4}-\d{2}-\d{2}$/u, {
        message: "Expected the date it was retired, YYYY-MM-DD",
      })
    ),
  });

const studioFile = read("studio.json");

const Studio = Schema.Struct({
  archive: Schema.Struct(
    Object.fromEntries(
      Object.keys(entriesOf(entriesOf(studioFile).archive)).map((slug) => [
        slug,
        retired(slug),
      ])
    )
  ),
  products: Schema.Record(Schema.String, StudioProduct),
  store: Schema.Struct({
    bundle: Schema.Struct({
      edition: Schema.Int,
      name: Text,
      price: Schema.Finite.check(Schema.isGreaterThan(0)),
    }),
  }),
}).check(
  Schema.makeFilter(({ archive, products }) =>
    Object.keys(archive)
      .filter((slug) => Object.hasOwn(products, slug))
      .map((slug) => ({
        issue: `${slug} is retired and still a product: it is one or the other`,
        path: ["archive", slug],
      }))
  )
);

type StudioFile = typeof Studio.Type;

// What the site lists is studio.json's released products, each with its PRODUCT_DETAILS entry in
// lib/catalog.ts, which no product with a stage has.
const listed = (isProductSlug: (slug: string) => boolean) =>
  Schema.makeFilter(({ products }: StudioFile) =>
    Object.entries(products).flatMap(([slug, { stage }]) => {
      if (stage === undefined && !isProductSlug(slug)) {
        return [
          {
            issue: `${slug} is released but has no page: write its PRODUCT_DETAILS entry in web/lib/catalog.ts, or give it a "stage"`,
            path: ["products", slug],
          },
        ];
      }
      if (stage !== undefined && isProductSlug(slug)) {
        return [
          {
            issue: `${slug} has a page but its stage is "${stage}": remove its PRODUCT_DETAILS entry in web/lib/catalog.ts, or drop the stage once it is released`,
            path: ["products", slug],
          },
        ];
      }
      return [];
    })
  );

const STUDIO_TODO =
  "studio.json is written by hand and read by factory/catalog.py, factory/release/release.py and the site: fix each field named above.";

void test("studio.json keeps its contract", () => {
  holds("studio.json", Studio, studioFile, STUDIO_TODO);
});

void test("every released product in studio.json has a page, and nothing else does", async () => {
  const { isReleasedSlug } = await import("../lib/catalog.ts");
  holds(
    "studio.json",
    Studio.check(listed(isReleasedSlug)),
    studioFile,
    STUDIO_TODO
  );
});

void test("lib/catalog.ts stops on a tier or price it would have to guess at, naming the product and the field", async () => {
  const { termsOf } = await import("../lib/catalog.ts");
  const sold = { firstEdition: 2027, price: 19, tier: "paid" };
  assert.deepEqual(termsOf("tract-form", sold), sold);
  assert.deepEqual(termsOf("datum", { tier: "free" }), { tier: "free" });
  assert.throws(() => termsOf("tract-form", { ...sold, tier: "Paid" }), {
    message:
      'studio.json\'s products.tract-form.tier is "Paid": set it to "free" or "paid"',
  });
  assert.throws(
    () => termsOf("tract-form", { firstEdition: 2027, tier: "paid" }),
    {
      message:
        'studio.json\'s products.tract-form is released and paid but has no price, so it would sell for $0: give it a price, or a "stage" until it is sold',
    }
  );
  assert.throws(() => termsOf("tract-form", { price: 19, tier: "paid" }), {
    message:
      "studio.json's products.tract-form is released and paid but has no firstEdition: give it the year of the bundle edition it joins",
  });
});

void test("a paid product in development has no price, and the catalogue still loads", async () => {
  const { isReleasedSlug } = await import("../lib/catalog.ts");
  const unpriced = Object.entries(
    Schema.decodeUnknownSync(Studio)(studioFile).products
  ).filter(([, { stage, tier }]) => stage === "development" && tier === "paid");
  assert.ok(unpriced.length > 0);
  for (const [slug, { price }] of unpriced) {
    assert.equal(price, undefined, slug);
    assert.ok(!isReleasedSlug(slug), slug);
  }
});

const studioSlugs = (): string[] =>
  Object.keys(Schema.decodeUnknownSync(Studio)(studioFile).products);

const releasedSlugs = (): string[] =>
  Object.entries(Schema.decodeUnknownSync(Studio)(studioFile).products)
    .filter(([, { stage }]) => stage === undefined)
    .map(([slug]) => slug);

// web/app/audioManifest.json: written by factory/showcase/build_showcase.py.
const PEAK_BARS = 64;
const LOWEST_BAR = 8;

// These products' clips list bars under 8, which build_showcase.py never writes (it floors each
// bar at 8), so the script as it stands did not write them. Their bars are held to 0-100 until
// build_showcase.py --product <slug> renders them again; then take the product off this list.
const BARS_UNDER_8 = new Set([
  "aperture",
  "bench",
  "catenary",
  "coriolis",
  "crestline",
  "halide",
  "tessera",
  "valence",
]);

const Clip = Schema.Struct({
  bpm: Schema.Int.check(Schema.isGreaterThan(0)),
  duration: Schema.Finite.check(Schema.isGreaterThan(0)),
  id: Text,
  key: Text,
  note: Text,
  peaks: Schema.Array(
    Schema.Int.check(Schema.isBetween({ maximum: 100, minimum: 0 }))
  ).check(
    Schema.makeFilter(
      (peaks) =>
        peaks.length === PEAK_BARS ||
        `Expected the ${PEAK_BARS} bars build_showcase.py measures, got ${peaks.length}`
    )
  ),
  src: Text,
  tag: Text,
  title: Text,
});

const clipOf = (slug: string) =>
  Clip.check(
    Schema.makeFilter(({ id, peaks, src }) => [
      ...(src === `/audio/${slug}/${id}.mp3`
        ? []
        : [
            {
              issue: `Expected /audio/${slug}/${id}.mp3, where the clip is encoded, got ${src}`,
              path: ["src"],
            },
          ]),
      ...(BARS_UNDER_8.has(slug)
        ? []
        : peaks.flatMap((bar, at) =>
            bar < LOWEST_BAR
              ? [
                  {
                    issue: `Expected a bar of ${LOWEST_BAR} to 100, as build_showcase.py draws them, got ${bar}`,
                    path: ["peaks", at],
                  },
                ]
              : []
          )),
    ])
  );

const audioManifest = (manifest: unknown, products: readonly string[]) =>
  Schema.Struct(
    Object.fromEntries(
      Object.keys(entriesOf(manifest)).map((slug) => [
        slug,
        Schema.Array(clipOf(slug)).check(
          Schema.makeFilter(
            () =>
              products.includes(slug) ||
              `${slug} is not a product in studio.json: a retired product's clips leave with its code`
          )
        ),
      ])
    )
  );

void test("web/app/audioManifest.json keeps the contract build_showcase.py writes it to", () => {
  const manifest = read("web/app/audioManifest.json");
  holds(
    "web/app/audioManifest.json",
    audioManifest(manifest, studioSlugs()),
    manifest,
    "build_showcase.py writes it: fix the script and run python3 factory/showcase/build_showcase.py --product <slug>, rather than editing the file."
  );
  const clips = Schema.decodeUnknownSync(
    Schema.Record(Schema.String, Schema.Array(Clip))
  )(manifest);
  for (const slug of BARS_UNDER_8) {
    assert.ok(
      (clips[slug] ?? []).some(({ peaks }) =>
        peaks.some((bar) => bar < LOWEST_BAR)
      ),
      `${slug}'s clips draw no bar under ${LOWEST_BAR} now: take it off BARS_UNDER_8 in tests/contracts.test.ts`
    );
  }
});

// products/<slug>/docs/parameters.json: written by each product's parameter test from its table
// (modules/core/include/hba/core/param_reference.h).
const Parameter = Schema.Struct({
  automatable: Schema.Boolean,
  choices: Schema.optionalKey(Schema.Array(Text)),
  default: Text,
  description: Schema.optionalKey(Text),
  id: Text,
  kind: Schema.Literals(["continuous", "choice", "toggle"]),
  max: Schema.optionalKey(Text),
  min: Schema.optionalKey(Text),
  name: Text,
  section: Text,
  unit: Schema.optionalKey(Schema.String),
}).check(
  Schema.makeFilter(({ choices, kind, max, min, unit }) => {
    if (kind === "continuous") {
      return [
        ...(unit === undefined
          ? [
              {
                issue: "Missing: a continuous parameter names its unit",
                path: ["unit"],
              },
            ]
          : []),
        ...(min === undefined
          ? [
              {
                issue: "Missing: a continuous parameter has its min's text",
                path: ["min"],
              },
            ]
          : []),
        ...(max === undefined
          ? [
              {
                issue: "Missing: a continuous parameter has its max's text",
                path: ["max"],
              },
            ]
          : []),
      ];
    }
    return choices === undefined || choices.length === 0
      ? { issue: `Missing: a ${kind} lists its choices`, path: ["choices"] }
      : undefined;
  })
);

const parameterReference = (slug: string) =>
  Schema.Struct({
    parameters: Schema.Array(Parameter).check(
      Schema.makeFilter((parameters) => {
        const first = new Map<string, number>();
        return parameters.flatMap(({ id }, index) => {
          const earlier = first.get(id);
          first.set(id, earlier ?? index);
          return earlier === undefined
            ? []
            : [
                {
                  issue: `${id} is parameter ${earlier}'s id too: each has its own`,
                  path: [index, "id"],
                },
              ];
        });
      })
    ),
    product: Schema.Literal(slug),
  });

void test("every products/<slug>/docs/parameters.json keeps the contract its parameter test writes it to", () => {
  const files = readdirSync(path.join(repo, "products"))
    .map((slug) => ({ file: `products/${slug}/docs/parameters.json`, slug }))
    .filter(({ file }) => existsSync(path.join(repo, file)));
  assert.ok(files.length > 20, "the parameter references were not found");
  holds(
    "A parameter reference",
    Schema.Struct(
      Object.fromEntries(
        files.map(({ file, slug }) => [file, parameterReference(slug)])
      )
    ),
    Object.fromEntries(files.map(({ file }) => [file, read(file)])),
    "Each is written by its product's parameter test from its parameter table: fix the table, or modules/core/include/hba/core/param_reference.h, then run python3 factory/manuals/parameters.py <slug>."
  );
});

// web/lib/factory-presets.json: written by npm run presets:sync (scripts/sync-presets.ts).
const PresetBank = Schema.Struct({
  categories: Schema.Array(
    Schema.Struct({
      category: Text,
      presets: Schema.Array(Text).check(Schema.isMinLength(1)),
    })
  ),
  total: Schema.Int.check(Schema.isGreaterThanOrEqualTo(0)),
}).check(
  Schema.makeFilter(({ categories, total }) => {
    const listedTotal = categories.reduce(
      (sum, { presets }) => sum + presets.length,
      0
    );
    return listedTotal === total
      ? undefined
      : {
          issue: `Expected the ${listedTotal} presets its categories list, got ${total}`,
          path: ["total"],
        };
  })
);

const PRESETS_TODO =
  "npm run presets:sync in web/ writes it from products/*/presets: run it rather than editing the file.";

void test("web/lib/factory-presets.json keeps its contract, and lists every factory preset shipped in products/*/presets", async () => {
  holds(
    "web/lib/factory-presets.json",
    Schema.Record(Schema.String, PresetBank),
    read("web/lib/factory-presets.json"),
    PRESETS_TODO
  );
  const { RELEASED_SLUGS } = await import("../lib/catalog.ts");
  const { FACTORY_PRESETS } = await import("../lib/presets.ts");
  const { readBank } = await import("../scripts/preset-banks.ts");
  assert.deepEqual(
    Object.keys(FACTORY_PRESETS),
    RELEASED_SLUGS,
    `web/lib/factory-presets.json lists every released plug-in, listed or not: ${PRESETS_TODO}`
  );
  for (const slug of RELEASED_SLUGS) {
    assert.deepEqual(
      FACTORY_PRESETS[slug],
      readBank(slug),
      `${slug}'s factory presets are out of sync with products/${slug}/presets: ${PRESETS_TODO}`
    );
  }
});

// film/series: written by hand for the Product Sessions films (film/series/README.md), and checked
// by film/series/sessions.py's validate.
const Chapter = Schema.Struct({
  after: Schema.optionalKey(Text),
  before: Schema.optionalKey(Text),
  detail: Schema.String.check(Schema.isMinLength(1), Schema.isMaxLength(44)),
  source: Text,
  title: Schema.String.check(Schema.isMinLength(1), Schema.isMaxLength(26)),
}).check(
  Schema.makeFilter(
    ({ after, before }) =>
      (after === undefined) === (before === undefined) ||
      "A comparison labels both halves: give it a before and an after, or neither"
  )
);

const Chapters = Schema.Record(
  Schema.String,
  Schema.Array(Chapter).check(
    Schema.makeFilter(
      (chapters) =>
        chapters.length === 4 ||
        `Expected four chapters, one for each section of the film, got ${chapters.length}`
    )
  )
);

const DIRECTION = "film/series/direction.json";
const CHAPTER_FILES = [
  "film/series/instruments/chapters.json",
  "film/series/effects/chapters.json",
] as const;

const filmSeries = (released: readonly string[]) =>
  Schema.Struct({
    [CHAPTER_FILES[0]]: Chapters,
    [CHAPTER_FILES[1]]: Chapters,
    [DIRECTION]: Schema.Record(
      Schema.String,
      Schema.Struct({
        metal: Text,
        role: Text,
        say: Text,
        tint: Schema.String.check(
          Schema.isPattern(/^#[0-9a-f]{6}$/iu, {
            message: "Expected a colour, #rrggbb",
          })
        ),
        trimDb: Schema.optionalKey(Schema.Finite),
      })
    ),
  }).check(
    Schema.makeFilter((series) => {
      const films = Object.keys(series[DIRECTION]);
      const chaptered = CHAPTER_FILES.flatMap((file) =>
        Object.keys(series[file]).map((slug) => ({ file, slug }))
      );
      return [
        ...films
          .filter((slug) => !released.includes(slug))
          .map((slug) => ({
            issue: `${slug} is not a released product in studio.json`,
            path: [DIRECTION, slug],
          })),
        ...films
          .filter((slug) => !chaptered.some((item) => item.slug === slug))
          .map((slug) => ({
            issue: `${slug}'s film has no chapters: write them in ${CHAPTER_FILES.join(" or ")}`,
            path: [DIRECTION, slug],
          })),
        ...chaptered
          .filter(
            ({ slug }, index) =>
              !films.includes(slug) ||
              chaptered.findIndex((item) => item.slug === slug) !== index
          )
          .map(({ file, slug }) => ({
            issue: films.includes(slug)
              ? `${slug}'s chapters are written twice: keep one set`
              : `${slug} has chapters but no film in ${DIRECTION}`,
            path: [file, slug],
          })),
      ];
    })
  );

void test("film/series keeps the contract its films are cut to", () => {
  holds(
    "film/series",
    filmSeries(releasedSlugs()),
    Object.fromEntries(
      [DIRECTION, ...CHAPTER_FILES].map((file) => [file, read(file)])
    ),
    "film/series is written by hand for the Product Sessions films: see film/series/README.md."
  );
});
