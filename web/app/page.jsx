import Image from "next/image";
import Link from "next/link";
import { ViewTransition } from "react";
import { FAMILIES, PRODUCTS, PRODUCTS_BY_SLUG, STUDIO } from "../lib/catalog.mjs";
import { PRODUCT_MEDIA } from "../lib/media.mjs";
import { PRODUCT_IMAGES } from "../lib/productImages.mjs";
import { readReleasesForPage } from "../lib/releases.mjs";
import {
  BUNDLE,
  EDITION,
  PAID_SLUGS,
  PORTAL,
  checkoutHref,
  formatPrice,
  nameOf,
  priceOf,
  sellsHere,
  storeKey,
} from "../lib/store.mjs";
import { catalogueJsonLd, pluginPath } from "../lib/structuredData.mjs";
import FormGlyph from "./FormGlyph";
import Hero from "./Hero";
import InstallNotes from "./InstallNotes";
import JsonLd from "./JsonLd";
import SaleTerms from "./SaleTerms";

export const revalidate = 60;

// The card's picture: the demo video's poster, or the interface screenshot of a plug-in without one.
function cardPicture(slug) {
  const video = PRODUCT_MEDIA[slug]?.video;
  return video ? { src: video.poster, width: video.width, height: video.height } : PRODUCT_IMAGES[slug];
}

// One plug-in in the catalogue: a link to its page. Hovering, focusing or scrolling to it shows its
// sculpture on the stage (app/sculpture.js reads the data attributes).
function Card({ product, release, unavailable }) {
  const { slug } = product;
  return (
    <article
      id={slug}
      className="card plugin"
      data-plugin={slug}
      data-kind={product.kind}
      data-form={product.form}
      data-hue={product.hue}
      data-bpm={product.bpm}
      data-family={product.family}
      style={{ "--hue": product.hue }}
    >
      <Image className="card__shot" src={cardPicture(slug)} alt="" sizes="(max-width: 46rem) 92vw, (max-width: 72rem) 46vw, 26rem" />
      <div className="card__body">
        <p className="card__kind mono">
          <FormGlyph form={product.form} />
          <span>{product.kind}</span>
        </p>
        <h3 className="card__name">
          <Link className="card__link" href={pluginPath(slug)} transitionTypes={["nav-forward"]}>
            <ViewTransition name={`plugin-${slug}`} share="morph" default="none">
              <span>{product.name}</span>
            </ViewTransition>
          </Link>
        </h3>
        <p className="card__tagline">{product.tagline}</p>
        <p className="card__meta mono">
          <span className="badge" data-tier={product.tier}>
            {product.tier === "free" ? "Free" : formatPrice(product.price)}
          </span>
          <span className="muted">
            {release ? `v${release.version}` : unavailable ? "Status unavailable" : "Coming soon"}
          </span>
        </p>
      </div>
    </article>
  );
}

export default async function Page() {
  const { releases, errors, unavailable } = await readReleasesForPage();
  const free = PRODUCTS.filter((p) => p.tier === "free").map((p) => p.name);
  return (
    <main id="main">
      <JsonLd data={catalogueJsonLd(PRODUCTS)} />
      <Hero />
      <section className="section catalog" id="plugins" aria-labelledby="plugins-title">
        <div className="wrap">
          <div className="section__head">
            <h2 id="plugins-title">The plugins</h2>
            <fieldset className="filter" aria-label="Show">
              <label className="chip">
                <input type="radio" name="family" value="all" defaultChecked />
                All {PRODUCTS.length}
              </label>
              {FAMILIES.map(({ id, label }) => (
                <label className="chip" key={id}>
                  <input type="radio" name="family" value={id} />
                  {label}
                </label>
              ))}
            </fieldset>
          </div>
          {unavailable && (
            <p role="status">
              GitHub release data is unavailable. <a href={STUDIO.repository + "/releases"}>See releases on GitHub.</a>
            </p>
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
              className="stage-window grab"
              data-grab=""
              data-shot=""
              data-zoom="1.08"
              data-az="0.65"
              data-elv="0.3"
              aria-hidden="true"
            >
              <p className="window-label">
                <b data-window-name="">{PRODUCTS[0].name}</b>
                <span className="mono muted" data-window-kind="" />
              </p>
            </div>
          </div>
        </div>
      </section>
      {sellsHere(BUNDLE) && (
        <section className="section" id="buy" aria-labelledby="buy-title">
          <div className="wrap bundle">
            <div className="section__head">
              <h2 id="buy-title">{nameOf(BUNDLE)}</h2>
            </div>
            <p>
              {new Intl.ListFormat("en").format(free)} are free. The other {PAID_SLUGS.length} are{" "}
              {formatPrice(priceOf(PAID_SLUGS[0]))} each, updates included.
            </p>
            <p>
              {nameOf(BUNDLE)} is {formatPrice(priceOf(BUNDLE))}, paid once: every paid plugin so far and
              every one released in {EDITION}, with one installer per platform where you tick the plugins
              you want. You keep it, and updates to every plugin in it, for good.
            </p>
            <div className="studio-actions">
              <a
                className="btn btn--primary"
                href={checkoutHref(BUNDLE)}
                rel="nofollow"
                data-track="buy"
                data-product={storeKey(BUNDLE)}
              >
                Buy {nameOf(BUNDLE)} · {formatPrice(priceOf(BUNDLE))}
              </a>
              <a className="btn" href={PORTAL}>
                Already bought? Get your downloads ↗
              </a>
            </div>
            <h3 className="bundle__how">How you get it</h3>
            <ol className="bundle__steps">
              <li>After checkout, your receipt email has a button to your downloads.</li>
              <li>
                Download the {nameOf(BUNDLE)} installer for macOS, Windows or Ubuntu and pick the plugins
                you want, or install them one at a time.
              </li>
              <li>
                Come back any time: <a href={PORTAL}>sign in to your downloads ↗</a> with the email you
                bought with. New versions are waiting there. <Link href="/support#all-plugins">More help</Link>
              </li>
            </ol>
            <p className="studio-facts muted">
              Polar sells on our behalf: it takes the payment, handles sales tax and keeps your downloads,
              so your receipt comes from Polar.
            </p>
            <SaleTerms className="studio-facts muted" />
          </div>
        </section>
      )}
      <section className="section notes" id="notes" aria-labelledby="notes-title">
        <div className="wrap notes__grid">
          <div>
            <div className="section__head">
              <h2 id="notes-title">Release notes</h2>
              <a className="btn" href={STUDIO.repository + "/releases.atom"}>
                Atom feed
              </a>
            </div>
            {releases.length ? (
              <ul className="notes__list" role="list">
                {releases.map((r) => (
                  <li key={r.product}>
                    <Link href={pluginPath(r.product)}>{PRODUCTS_BY_SLUG[r.product].name}</Link>{" "}
                    <a className="mono" href={r.url}>
                      {r.version}
                    </a>{" "}
                    · <time dateTime={r.date}>{r.date}</time>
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
          </div>
          <div className="stage-window" data-shot="" data-zoom="1.3" data-az="1.5" data-elv="0.75" aria-hidden="true" />
        </div>
      </section>
      <section className="section install" id="install" aria-labelledby="install-title">
        <div className="wrap">
          <div className="section__head">
            <h2 id="install-title">Install notes</h2>
          </div>
          <InstallNotes />
        </div>
      </section>
    </main>
  );
}
