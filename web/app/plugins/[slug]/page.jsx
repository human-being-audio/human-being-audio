import Image from "next/image";
import Link from "next/link";
import { notFound } from "next/navigation";
import { ViewTransition } from "react";
import { PLATFORMS, PRODUCTS, PRODUCTS_BY_SLUG, PRODUCT_SLUGS, STUDIO } from "../../../lib/catalog.mjs";
import { PRODUCT_MEDIA } from "../../../lib/media.mjs";
import { PRODUCT_IMAGES } from "../../../lib/productImages.mjs";
import { manualPath } from "../../../lib/manuals.mjs";
import { readReleasesForPage } from "../../../lib/releases.mjs";
import { BUNDLE, EDITION, formatPrice, nameOf, priceOf, productOffer, sellsHere } from "../../../lib/store.mjs";
import { breadcrumbJsonLd, pluginPath, productJsonLd } from "../../../lib/structuredData.mjs";
import FormGlyph from "../../FormGlyph";
import InstallNotes from "../../InstallNotes";
import JsonLd from "../../JsonLd";
import { CARD_SIZES, ProductGallery, ProductVideo } from "../../ProductMedia";
import ShowcasePlayer from "../../ShowcasePlayer";
import { ProductFiles, ProductOffer } from "../ProductOffer";
import { pageMeta, pluginCard, priceTag } from "../../../lib/metadata.mjs";

// Every page is built ahead from the catalogue and refreshed with the release feed.
export const revalidate = 60;
export const dynamicParams = false;
export const generateStaticParams = () => PRODUCT_SLUGS.map((slug) => ({ slug }));

const presetCount = (product) => /(\d+) factory (presets|songs)/.exec(product.credits)?.slice(1).join(" factory ");

export async function generateMetadata({ params }) {
  const product = PRODUCTS_BY_SLUG[(await params).slug];
  if (!product) return {};
  return {
    title: `${product.name} · ${product.kind}`,
    description: `${product.tagline} ${priceTag(product)}, open source: VST3, Audio Unit and standalone for macOS, Windows and Ubuntu.`,
    ...pageMeta(pluginPath(product.slug), pluginCard(product)),
  };
}

export default async function PluginPage({ params }) {
  const { slug } = await params;
  const product = PRODUCTS_BY_SLUG[slug];
  if (!product) notFound();
  const { releases, errors, unavailable } = await readReleasesForPage();
  const release = releases.find((r) => r.product === slug);
  const media = PRODUCT_MEDIA[slug];
  const picture = media?.video?.poster ?? PRODUCT_IMAGES[slug]?.src;
  const at = PRODUCT_SLUGS.indexOf(slug);
  const previous = PRODUCTS.at(at - 1);
  const next = PRODUCTS[(at + 1) % PRODUCTS.length];
  const { buy } = productOffer(product);
  const presets = presetCount(product);

  return (
    <main id="main">
      <JsonLd data={[productJsonLd(product, release, picture), breadcrumbJsonLd(product)]} />
      <article
        className="product"
        data-plugin={slug}
        data-kind={product.kind}
        data-form={product.form}
        data-hue={product.hue}
        data-bpm={product.bpm}
        data-stage-plugin=""
        style={{ "--hue": product.hue }}
      >
        <header className="product-hero wrap">
          <div className="product-hero__copy">
            <nav className="crumbs mono" aria-label="Breadcrumb">
              <Link href="/#plugins" transitionTypes={["nav-back"]}>
                Plugins
              </Link>
              <span aria-hidden="true">/</span>
              <span aria-current="page">{product.name}</span>
            </nav>
            <p className="product-hero__kind mono">
              <FormGlyph form={product.form} />
              {product.kind}
            </p>
            <h1 className="product-hero__name">
              <ViewTransition name={`plugin-${slug}`} share="morph" default="none">
                <span>{product.name}</span>
              </ViewTransition>
            </h1>
            <p className="product-hero__lede">{product.tagline}</p>
            <div id="offer">
              <ProductOffer product={product} release={release} unavailable={unavailable || errors.has(slug)} />
            </div>
            <dl className="facts">
              <div>
                <dt>Price</dt>
                <dd>
                  {priceTag(product)}
                  {product.tier === "paid" && (
                    <span className="muted"> · or in {nameOf(BUNDLE)}, {formatPrice(priceOf(BUNDLE))}</span>
                  )}
                </dd>
              </div>
              <div>
                <dt>Formats</dt>
                <dd>VST3 · Audio Unit · Standalone</dd>
              </div>
              <div>
                <dt>Runs on</dt>
                <dd>{Object.values(PLATFORMS).join(" · ")}</dd>
              </div>
              <div>
                <dt>Source</dt>
                <dd>
                  <a href={`${STUDIO.repository}/tree/main/products/${slug}`}>{product.license} ↗</a>
                </dd>
              </div>
              {presets && (
                <div>
                  <dt>Sounds</dt>
                  <dd>{presets}</dd>
                </div>
              )}
            </dl>
          </div>
          <div className="product-hero__stage grab" data-grab="" data-shot="" data-zoom="1" aria-hidden="true">
            <span className="grab__hint">drag to twist · tap to hit</span>
          </div>
        </header>

        <section className="product-section wrap" aria-label={`${product.name} demo and screenshots`}>
          {media?.video ? (
            <ProductVideo slug={slug} name={product.name} video={media.video} posterAlt={product.alt} />
          ) : (
            <Image src={PRODUCT_IMAGES[slug]} alt={product.alt} sizes={CARD_SIZES} className="studio-interface" loading="eager" fetchPriority="high" />
          )}
          {media?.gallery && <ProductGallery name={product.name} items={media.gallery} />}
        </section>

        <section className="product-section product-intro wrap" aria-labelledby="listen-title">
          <div className="product-intro__text">
            <h2 id="listen-title">What it does</h2>
            <p className="product-intro__body">{product.body}</p>
            <p className="muted">{product.credits}</p>
          </div>
          <ShowcasePlayer slug={slug} productName={product.name} hue={product.hue} />
        </section>

        <section className="product-section wrap" aria-labelledby="inside-title">
          <h2 id="inside-title">Inside {product.name}</h2>
          <ul className="features" role="list">
            {product.features.map(([title, text]) => (
              <li key={title}>
                <h3>{title}</h3>
                <p>{text}</p>
              </li>
            ))}
          </ul>
        </section>

        <section className="product-section product-get wrap" id="get" aria-labelledby="get-title">
          <div>
            <h2 id="get-title">Install and verify</h2>
            <ProductFiles product={product} release={release} />
            <InstallNotes product={product} />
          </div>
          <ul className="product-links" role="list">
            <li>
              <Link href={manualPath(slug)}>User manual and parameter reference →</Link>
            </li>
            <li>
              <a href={`${STUDIO.repository}/tree/main/products/${slug}`}>Source and build instructions ↗</a>
            </li>
            {release && (
              <li>
                <a href={release.url}>Release notes for {release.version} ↗</a>
              </li>
            )}
            {product.learnHref && (
              <li>
                <Link href={product.learnHref}>Interactive DSP Field Guide →</Link>
              </li>
            )}
            {product.tier === "paid" && sellsHere(BUNDLE) && (
              <li>
                <Link href="/#buy">
                  {nameOf(BUNDLE)}: every paid plugin so far and every one released in {EDITION},{" "}
                  {formatPrice(priceOf(BUNDLE))} →
                </Link>
              </li>
            )}
          </ul>
        </section>

        <nav className="pager wrap" aria-label="More plugins">
          <Link href={pluginPath(previous.slug)} rel="prev" transitionTypes={["nav-back"]}>
            <span className="mono muted">Previous</span>
            <span>← {previous.name}</span>
          </Link>
          <Link href="/#plugins" transitionTypes={["nav-back"]}>
            <span className="mono muted">Catalogue</span>
            <span>All {PRODUCTS.length} plugins</span>
          </Link>
          <Link href={pluginPath(next.slug)} rel="next" transitionTypes={["nav-forward"]}>
            <span className="mono muted">Next</span>
            <span>{next.name} →</span>
          </Link>
        </nav>

        <aside className="buybar" aria-label={`Get ${product.name}`}>
          <div className="buybar__inner wrap">
            <p>
              <b>{product.name}</b> <span className="muted">· {priceTag(product)}</span>
            </p>
            {buy ? (
              <a className="btn btn--primary" href={buy} rel="nofollow" data-track="buy" data-product={slug}>
                Buy · {formatPrice(product.price)}
              </a>
            ) : (
              <a className="btn btn--primary" href="#offer">
                {product.tier === "free" ? "Download free" : "Get it"}
              </a>
            )}
          </div>
        </aside>
      </article>
    </main>
  );
}
