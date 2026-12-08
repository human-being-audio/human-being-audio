import type { StaticImageData } from "next/image";
import Image from "next/image";
import Link from "next/link";
import type { CSSProperties } from "react";
import { ViewTransition } from "react";

import type { Product, ProductSlug } from "../lib/catalog.ts";
import {
  FAMILIES,
  PRODUCTS,
  PRODUCTS_BY_SLUG,
  STUDIO,
} from "../lib/catalog.ts";
import { changelogPath } from "../lib/changelog.ts";
import { FAQ_CREDIT_PATH } from "../lib/faq.ts";
import { PICKER_GUIDE } from "../lib/guide.ts";
import { NEXT_EDITION_PROMISE } from "../lib/legal.ts";
import { PRODUCT_MEDIA } from "../lib/media.ts";
import { PRODUCT_IMAGES } from "../lib/product-images.ts";
import type { ProductRelease } from "../lib/releases.ts";
import { readReleasesForPage } from "../lib/releases.ts";
import {
  BUNDLE,
  bundleSummary,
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
import {
  catalogueJsonLd,
  organizationJsonLd,
  pluginPath,
} from "../lib/structured-data.ts";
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

// The card's picture: the demo video's poster, or the interface screenshot of a plug-in without one.
const cardPicture = (slug: ProductSlug): StaticImageData | undefined => {
  const video = PRODUCT_MEDIA[slug]?.video;
  if (video !== undefined) {
    return { height: video.height, src: video.poster, width: video.width };
  }
  return PRODUCT_IMAGES[slug];
};

const releaseLabel = (
  release: ProductRelease | undefined,
  unavailable: boolean
): string => {
  if (release !== undefined) {
    return `v${release.version}`;
  }
  return unavailable ? "Status unavailable" : "Coming soon";
};

interface CardProps {
  product: Product;
  release: ProductRelease | undefined;
  unavailable: boolean;
}

// One plug-in in the catalogue: a link to its page. Hovering, focusing or scrolling to it shows its
// sculpture on the stage (app/sculpture.ts reads the data attributes).
const Card = ({ product, release, unavailable }: CardProps) => {
  const { slug } = product;
  const picture = cardPicture(slug);
  return (
    <article
      className="card plugin"
      data-bpm={product.bpm}
      data-family={product.family}
      data-form={product.form}
      data-hue={product.hue}
      data-kind={product.kind}
      data-plugin={slug}
      id={slug}
      style={hueStyle(product.hue)}
    >
      {picture !== undefined && (
        <Image
          alt=""
          className="card__shot"
          sizes="(max-width: 46rem) 92vw, (max-width: 72rem) 46vw, 26rem"
          src={picture}
        />
      )}
      <div className="card__body">
        <p className="card__kind mono">
          <FormGlyph form={product.form} />
          <span>{product.kind}</span>
        </p>
        <h3 className="card__name">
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
        </h3>
        <p className="card__tagline">{product.tagline}</p>
        <p className="card__meta mono">
          <span className="badge" data-tier={product.tier}>
            {product.tier === "free" ? "Free" : formatPrice(product.price)}
          </span>
          <span className="muted">{releaseLabel(release, unavailable)}</span>
        </p>
      </div>
    </article>
  );
};

const Page = async () => {
  const { releases, errors, unavailable } = await readReleasesForPage();
  const free = PRODUCTS.filter((p) => p.tier === "free").map((p) => p.name);
  const edition = bundleSummary();
  return (
    <main id="main">
      <JsonLd data={[organizationJsonLd(), catalogueJsonLd(PRODUCTS)]} />
      <Hero />
      <section
        aria-labelledby="plugins-title"
        className="section catalog"
        id="plugins"
      >
        <div className="wrap">
          <div className="section__head">
            <h2 id="plugins-title">The plugins</h2>
            <fieldset aria-label="Show" className="filter">
              <label className="chip">
                <input defaultChecked name="family" type="radio" value="all" />
                All {PRODUCTS.length}
              </label>
              {FAMILIES.map(({ id, label }) => (
                <label className="chip" key={id}>
                  <input name="family" type="radio" value={id} />
                  {label}
                </label>
              ))}
            </fieldset>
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
          {sellsHere(BUNDLE) && (
            <div className="bundle-banner">
              <div className="bundle-banner__copy">
                <p className="bundle-banner__title">
                  {nameOf(BUNDLE)} · {formatPrice(priceOf(BUNDLE))}
                </p>
                <p className="bundle-banner__meta">
                  {edition.count} plug-ins, {formatPrice(edition.separateTotal)}{" "}
                  separately, {formatPrice(edition.price)} together (save{" "}
                  {formatPrice(edition.savings)}), plus every {EDITION} release.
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
          <div className="catalog__grid">
            <div className="catalog__list">
              {PRODUCTS.map((product) => (
                <Card
                  key={product.slug}
                  product={product}
                  release={releases.find((r) => r.product === product.slug)}
                  unavailable={unavailable || errors.has(product.slug)}
                />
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
      {sellsHere(BUNDLE) && (
        <section aria-labelledby="buy-title" className="section" id="buy">
          <div className="wrap bundle">
            <div className="section__head">
              <h2 id="buy-title">{nameOf(BUNDLE)}</h2>
              <p className="bundle__saving mono">
                {edition.count} plug-ins · {formatPrice(edition.separateTotal)}{" "}
                separately · {formatPrice(edition.price)} together · save{" "}
                {formatPrice(edition.savings)}
              </p>
            </div>
            <p>
              {new Intl.ListFormat("en").format(free)} are free. The other{" "}
              {edition.count} paid plug-ins are{" "}
              {formatPrice(priceOf(PAID_SLUGS[0]))} each (
              {formatPrice(edition.separateTotal)} bought separately), updates
              included.
            </p>
            <p>
              {nameOf(BUNDLE)} is {formatPrice(edition.price)}, paid once —{" "}
              {edition.count} plug-ins, {formatPrice(edition.separateTotal)}{" "}
              separately, {formatPrice(edition.price)} together, plus every paid
              plug-in released in {EDITION}, with one installer per platform
              where you tick the plugins you want. You keep it, and updates to
              every plugin in it, for good. {NEXT_EDITION_PROMISE}
            </p>
            <p>
              Bought single plugins already? What you paid for them counts in
              full towards {nameOf(BUNDLE)}, up to its price: ask us and we send
              you a code that works once.{" "}
              <Link href={FAQ_CREDIT_PATH}>How the credit works</Link>.
            </p>
            {}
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
