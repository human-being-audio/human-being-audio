import Image from "next/image";
import Link from "next/link";
import type { CSSProperties } from "react";
import { ViewTransition } from "react";

import type { Product, ProductFamily } from "../lib/catalog.ts";
import {
  FAMILIES,
  PRODUCTS,
  PRODUCTS_BY_SLUG,
  STUDIO,
} from "../lib/catalog.ts";
import { changelogPath } from "../lib/changelog.ts";
import { FAQ_CREDIT_PATH } from "../lib/faq.ts";
import { PICKER_GUIDE } from "../lib/guide.ts";
import {
  INTRO_PRICE,
  INTRO_PRICE_KEEPS,
  NEXT_EDITION_PROMISE,
} from "../lib/legal.ts";
import { cardPicture } from "../lib/product-images.ts";
import type { ProductRelease } from "../lib/releases.ts";
import {
  BUNDLE,
  bundleSummary,
  bundleValue,
  checkoutHref,
  EDITION,
  formatPrice,
  nameOf,
  PAID_SLUGS,
  PORTAL,
  priceOf,
  sellsHere,
  storeKey,
} from "../lib/store.ts";
import type { SpotlightList } from "../lib/storefront.ts";
import {
  featuredOn,
  newLaunches,
  spotlightList,
  STOCKED_SHELVES,
} from "../lib/storefront.ts";
import {
  catalogueJsonLd,
  organizationJsonLd,
  pluginPath,
} from "../lib/structured-data.ts";
import { readReleasesForPage } from "../server/releases.ts";
import { run } from "../server/runtime.ts";
import { readSales } from "../server/sales.ts";
import EmailSignup from "./email-signup.tsx";
import FaqLink from "./faq-link.tsx";
import FormGlyph from "./form-glyph.tsx";
import Hero from "./hero.tsx";
import InstallNotes from "./install-notes.tsx";
import JsonLd from "./json-ld.tsx";
import SaleTerms from "./sale-terms.tsx";

export const revalidate = 60;

type HueStyle = CSSProperties & { "--hue": number };
const hueStyle = (hue: number): HueStyle => ({ "--hue": hue });

const releaseLabel = (
  release: ProductRelease | undefined,
  unavailable: boolean
): string => {
  if (release !== undefined) {
    return `v${release.version}`;
  }
  return unavailable ? "Status unavailable" : "Coming soon";
};

const priceLabel = (product: Product): string =>
  product.tier === "free" ? "Free" : formatPrice(product.price);

const shortDate = new Intl.DateTimeFormat("en-GB", {
  day: "numeric",
  month: "short",
  timeZone: "UTC",
});

interface CardProps {
  product: Product;
  release: ProductRelease | undefined;
  unavailable: boolean;
  isNew: boolean;
}

// One plug-in in the catalogue: a link to its page. Hovering, focusing or scrolling to it shows its
// sculpture on the stage (app/sculpture.ts reads the data attributes).
const Card = ({ product, release, unavailable, isNew }: CardProps) => {
  const { slug } = product;
  return (
    <article
      className="card plugin"
      data-bpm={product.bpm}
      data-family={product.family}
      data-form={product.form}
      data-hue={product.hue}
      data-kind={product.kind}
      data-plugin={slug}
      data-tier={product.tier}
      id={slug}
      style={hueStyle(product.hue)}
    >
      <div className="card__frame">
        <Image
          alt=""
          className="card__shot"
          sizes="(max-width: 46rem) 92vw, (max-width: 72rem) 46vw, 26rem"
          src={cardPicture(slug)}
        />
        {isNew && <span className="flag mono">New</span>}
      </div>
      <div className="card__body">
        <p className="card__kind mono">
          <FormGlyph form={product.form} />
          <span>{product.kind}</span>
        </p>
        <h4 className="card__name">
          <Link
            className="card__link"
            href={pluginPath(slug)}
            transitionTypes={["nav-forward"]}
          >
            <ViewTransition
              default="none"
              name={`plugin-${slug}`}
              share="morph"
            >
              <span>{product.name}</span>
            </ViewTransition>
          </Link>
        </h4>
        <p className="card__tagline">{product.tagline}</p>
        <p className="card__meta mono">
          <span className="badge" data-tier={product.tier}>
            {priceLabel(product)}
          </span>
          <span className="muted">{releaseLabel(release, unavailable)}</span>
        </p>
      </div>
    </article>
  );
};

interface SpotlightProps {
  featured: Product | undefined;
  list: SpotlightList;
}

// Above the shelves: the plug-in featured this week beside the newest launches. Each is in the
// catalogue below as well, so these are plain links and the stage does not follow them.
const Spotlight = ({ featured, list }: SpotlightProps) => (
  <div className="spotlight">
    {featured !== undefined && (
      <article
        className="spotlight__lead plugin"
        style={hueStyle(featured.hue)}
      >
        <div className="spotlight__frame">
          <Image
            alt=""
            className="card__shot"
            sizes="(max-width: 40rem) 92vw, (max-width: 64rem) 52vw, 28rem"
            src={cardPicture(featured.slug)}
          />
        </div>
        <div className="spotlight__copy">
          <p className="spotlight__tag mono">Featured</p>
          <h3>
            <Link className="spotlight__link" href={pluginPath(featured.slug)}>
              {featured.name}
            </Link>
          </h3>
          <p className="card__kind mono">
            <FormGlyph form={featured.form} />
            <span>{featured.kind}</span>
          </p>
          <p className="card__tagline">{featured.tagline}</p>
          <p className="card__meta mono">
            <span className="badge" data-tier={featured.tier}>
              {priceLabel(featured)}
            </span>
          </p>
        </div>
      </article>
    )}
    {list.releases.length > 0 && (
      <section aria-labelledby="spotlight-list" className="spotlight__list">
        <h3 className="spotlight__title mono" id="spotlight-list">
          {list.title}
        </h3>
        {/* oxlint-disable-next-line jsx-a11y/no-redundant-roles -- globals.css resets list-style via [role="list"] for Safari VoiceOver */}
        <ul className="spotlight__rows" role="list">
          {list.releases.map((release) => {
            const product = PRODUCTS_BY_SLUG[release.product];
            const day = list.kind === "new" ? release.firstDate : release.date;
            return (
              <li key={product.slug} style={hueStyle(product.hue)}>
                <Link
                  className="spotlight__row"
                  href={pluginPath(product.slug)}
                >
                  <span className="spotlight__thumb">
                    <Image
                      alt=""
                      sizes="8rem"
                      src={cardPicture(product.slug)}
                    />
                  </span>
                  <span className="spotlight__row-copy">
                    <b>{product.name}</b>
                    <span className="muted">{product.kind}</span>
                    <span className="mono muted">
                      {list.kind === "new"
                        ? "Released "
                        : `v${release.version} · `}
                      <time dateTime={day}>
                        {shortDate.format(new Date(day))}
                      </time>
                    </span>
                  </span>
                  <span className="badge mono" data-tier={product.tier}>
                    {priceLabel(product)}
                  </span>
                </Link>
              </li>
            );
          })}
        </ul>
      </section>
    )}
  </div>
);

// What the Show chips offer besides everything: each family, then the free plug-ins.
const FILTERS: readonly { id: ProductFamily | "free"; label: string }[] = [
  ...FAMILIES,
  { id: "free", label: "Free" },
];

const countIn = (filter: ProductFamily | "free"): number =>
  PRODUCTS.filter(({ family, tier }) => family === filter || tier === filter)
    .length;

const Page = async () => {
  const [{ releases, errors, unavailable }, sales] = await Promise.all([
    run(readReleasesForPage),
    run(readSales),
  ]);
  const now = new Date();
  const isNew = new Set(newLaunches(releases, now).map((r) => r.product));
  const list = spotlightList(releases, now);
  const featured = featuredOn(
    now,
    list.releases.map((r) => r.product)
  );
  const free = PRODUCTS.filter((p) => p.tier === "free").map((p) => p.name);
  const edition = bundleSummary();
  return (
    <main id="main">
      <JsonLd data={[organizationJsonLd(), catalogueJsonLd(PRODUCTS)]} />
      <Hero sales={sales} />
      <section
        aria-labelledby="plugins-title"
        className="section catalog"
        id="plugins"
      >
        <div className="wrap">
          <div className="section__head">
            <h2 id="plugins-title">The plugins</h2>
            <a className="btn btn--quiet" href="#guide">
              Which one should I get? ↓
            </a>
          </div>
          {unavailable && (
            <p>
              <output>
                GitHub release data is unavailable.{" "}
                <a href={`${STUDIO.repository}/releases`}>
                  See releases on GitHub.
                </a>
              </output>
            </p>
          )}
          <Spotlight
            featured={
              featured === undefined ? undefined : PRODUCTS_BY_SLUG[featured]
            }
            list={list}
          />
          {sellsHere(BUNDLE, sales) && (
            <div className="bundle-banner">
              <div className="bundle-banner__copy">
                <p className="bundle-banner__title">
                  {nameOf(BUNDLE)} · {formatPrice(priceOf(BUNDLE))}
                </p>
                <p className="bundle-banner__meta">
                  {bundleValue()}, plus every {EDITION} release. {INTRO_PRICE}{" "}
                  Paid once, yours forever. <FaqLink />.
                </p>
              </div>
              <div className="bundle-banner__actions">
                <a
                  className="btn btn--primary btn--bundle"
                  data-product={storeKey(BUNDLE)}
                  data-track="buy"
                  href={checkoutHref(BUNDLE)}
                  rel="nofollow"
                >
                  Buy {nameOf(BUNDLE)} · {formatPrice(priceOf(BUNDLE))}
                </a>
                <a className="btn btn--quiet" href="#buy">
                  Details
                </a>
              </div>
            </div>
          )}
          <fieldset aria-label="Show" className="filter">
            <label className="chip">
              <input defaultChecked name="show" type="radio" value="all" />
              All <span className="chip__count">{PRODUCTS.length}</span>
            </label>
            {FILTERS.map(({ id, label }) => (
              <label className="chip" key={id}>
                <input name="show" type="radio" value={id} />
                {label} <span className="chip__count">{countIn(id)}</span>
              </label>
            ))}
          </fieldset>
          <div className="catalog__grid">
            <div className="catalog__list">
              {STOCKED_SHELVES.map(({ shelf, products }) => (
                <div
                  className="shelf"
                  data-family={shelf.family}
                  key={shelf.id}
                >
                  <div className="shelf__head">
                    <h3 className="shelf__title">{shelf.label}</h3>
                    <p className="shelf__meta mono">
                      {FAMILIES.find(({ id }) => id === shelf.family)?.label}
                      <span className="shelf__count"> · {products.length}</span>
                    </p>
                  </div>
                  {products.map((product) => (
                    <Card
                      isNew={isNew.has(product.slug)}
                      key={product.slug}
                      product={product}
                      release={releases.find((r) => r.product === product.slug)}
                      unavailable={unavailable || errors.has(product.slug)}
                    />
                  ))}
                </div>
              ))}
            </div>
            <div
              aria-hidden="true"
              className="stage-window grab"
              data-az="0.65"
              data-elv="0.3"
              data-grab=""
              data-shot=""
              data-zoom="1.08"
            >
              <p className="window-label">
                <b data-window-name="">{PRODUCTS[0].name}</b>
                <span className="mono muted" data-window-kind="" />
              </p>
            </div>
          </div>
        </div>
      </section>
      <section aria-labelledby="guide-title" className="section" id="guide">
        <div className="wrap picker">
          <div className="section__head">
            <h2 id="guide-title">Which one should I get?</h2>
            <p className="muted">
              A quick guide by what you want to make — free plug-ins included.
            </p>
          </div>
          <div className="picker-grid">
            {PICKER_GUIDE.map((group) => (
              <section
                aria-labelledby={`guide-${group.id}`}
                className="picker-card"
                key={group.id}
              >
                <header className="picker-card__head">
                  <h3 id={`guide-${group.id}`}>{group.title}</h3>
                  <p className="muted">{group.summary}</p>
                </header>
                {/* oxlint-disable-next-line jsx-a11y/no-redundant-roles -- globals.css resets list-style via [role="list"] for Safari VoiceOver */}
                <ul className="picker-list" role="list">
                  {group.picks.map(({ slug, why }) => {
                    const product = PRODUCTS_BY_SLUG[slug];
                    return (
                      <li key={slug} style={hueStyle(product.hue)}>
                        <Link className="picker-item" href={pluginPath(slug)}>
                          <span className="picker-item__head">
                            <FormGlyph form={product.form} />
                            <b>{product.name}</b>
                            <span className="picker-item__price mono muted">
                              {product.tier === "free"
                                ? "Free"
                                : formatPrice(priceOf(slug))}
                            </span>
                          </span>
                          <span className="picker-item__why muted">{why}</span>
                        </Link>
                      </li>
                    );
                  })}
                </ul>
              </section>
            ))}
          </div>
        </div>
      </section>
      {sellsHere(BUNDLE, sales) && (
        <section aria-labelledby="buy-title" className="section" id="buy">
          <div className="wrap bundle">
            <div className="section__head">
              <h2 id="buy-title">{nameOf(BUNDLE)}</h2>
              <p className="bundle__saving mono">{bundleValue()}</p>
            </div>
            <p>
              {new Intl.ListFormat("en").format(free)} are free. The other{" "}
              {edition.count} paid plug-ins are{" "}
              {formatPrice(priceOf(PAID_SLUGS[0]))} each (
              {formatPrice(edition.separateTotal)} bought separately), updates
              included.
            </p>
            <p>
              {nameOf(BUNDLE)} is every paid plugin so far and every one
              released in {EDITION}, paid once, with one installer per platform
              where you tick the plugins you want. You keep it, and every update
              we release to the plugins in it, for good. {NEXT_EDITION_PROMISE}
            </p>
            <p>
              {INTRO_PRICE} {INTRO_PRICE_KEEPS}
            </p>
            <p>
              Bought single plugins already? What you paid for them counts in
              full towards {nameOf(BUNDLE)}, up to its price: ask us and we send
              you a code that works once.{" "}
              <Link href={FAQ_CREDIT_PATH}>How the credit works</Link>.
            </p>
            <ul
              aria-label={`${nameOf(BUNDLE)} included plug-ins`}
              className="bundle__list"
            >
              {edition.slugs.map((slug) => {
                const product = PRODUCTS_BY_SLUG[slug];
                return (
                  <li key={slug} style={hueStyle(product.hue)}>
                    <Link className="bundle__item" href={pluginPath(slug)}>
                      <FormGlyph form={product.form} />
                      <span className="bundle__item-copy">
                        <b>{product.name}</b>
                        <span className="muted">{product.kind}</span>
                      </span>
                      <span className="bundle__item-price mono muted">
                        {formatPrice(priceOf(slug))}
                      </span>
                    </Link>
                  </li>
                );
              })}
            </ul>
            <div className="studio-actions">
              <a
                className="btn btn--primary"
                data-product={storeKey(BUNDLE)}
                data-track="buy"
                href={checkoutHref(BUNDLE)}
                rel="nofollow"
              >
                Buy {nameOf(BUNDLE)} · {formatPrice(priceOf(BUNDLE))}
              </a>
              <a className="btn" href={PORTAL}>
                Already bought? Get your downloads ↗
              </a>
            </div>
            <h3 className="bundle__how">How you get it</h3>
            <ol className="bundle__steps">
              <li>
                After checkout, your receipt email has a button to your
                downloads.
              </li>
              <li>
                Download the {nameOf(BUNDLE)} installer for macOS, Windows or
                Ubuntu and pick the plugins you want, or install them one at a
                time.
              </li>
              <li>
                Come back any time:{" "}
                <a href={PORTAL}>sign in to your downloads ↗</a> with the email
                you bought with. New versions are waiting there.{" "}
                <Link href="/support#all-plugins">More help</Link>
              </li>
            </ol>
            <p className="studio-facts muted">
              Polar sells on our behalf: it takes the payment, handles sales tax
              and keeps your downloads, so your receipt comes from Polar.
            </p>
            <SaleTerms className="studio-facts muted" />
          </div>
        </section>
      )}
      <section
        aria-labelledby="notes-title"
        className="section notes"
        id="notes"
      >
        <div className="wrap notes__grid">
          <div>
            <div className="section__head">
              <h2 id="notes-title">Release notes</h2>
              <a className="btn" href={`${STUDIO.repository}/releases.atom`}>
                Atom feed
              </a>
            </div>
            {releases.length > 0 ? (
              // oxlint-disable-next-line jsx-a11y/no-redundant-roles -- globals.css resets list-style via [role="list"] for Safari VoiceOver
              <ul className="notes__list" role="list">
                {releases.map((r) => (
                  <li key={r.product}>
                    <Link href={pluginPath(r.product)}>
                      {PRODUCTS_BY_SLUG[r.product].name}
                    </Link>{" "}
                    <a className="mono" href={r.url}>
                      {r.version}
                    </a>{" "}
                    · <time dateTime={r.date}>{r.date}</time> ·{" "}
                    <Link href={changelogPath(r.product)}>Version history</Link>
                  </li>
                ))}
              </ul>
            ) : (
              <p>
                {unavailable || errors.size > 0
                  ? "Check GitHub for release notes."
                  : "The first studio releases will appear here when published."}
              </p>
            )}
            <EmailSignup id="notes-signup" />
          </div>
          <div
            aria-hidden="true"
            className="stage-window"
            data-az="1.5"
            data-elv="0.75"
            data-shot=""
            data-zoom="1.3"
          />
        </div>
      </section>
      <section
        aria-labelledby="install-title"
        className="section install"
        id="install"
      >
        <div className="wrap">
          <div className="section__head">
            <h2 id="install-title">Install notes</h2>
          </div>
          <InstallNotes />
        </div>
      </section>
    </main>
  );
};

export default Page;
