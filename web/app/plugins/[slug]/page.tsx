import type { Metadata } from "next";
import type { StaticImageData } from "next/image";
import Image from "next/image";
import Link from "next/link";
import { notFound } from "next/navigation";
import type { CSSProperties } from "react";
import { ViewTransition } from "react";

import type { Product } from "../../../lib/catalog.ts";
import {
  PRODUCT_SLUGS,
  PRODUCTS,
  PRODUCTS_BY_SLUG,
  productUrlSlug,
  resolveProductSlug,
  STUDIO,
} from "../../../lib/catalog.ts";
import { changelogPath, compareVersionsDesc } from "../../../lib/changelog.ts";
import {
  collectionPath,
  familyCollectionSlug,
  relatedProducts,
  resolveCollection,
  shelfCollectionSlug,
  shelfLabelOf,
  STOCKED_COLLECTIONS,
} from "../../../lib/collections.ts";
import type { KnownIssue } from "../../../lib/known-issues.ts";
import { INTRO_PRICE_NOTE } from "../../../lib/legal.ts";
import { manualPath } from "../../../lib/manuals.ts";
import type { ProductMediaEntry } from "../../../lib/media.ts";
import { PRODUCT_MEDIA } from "../../../lib/media.ts";
import {
  pageMeta,
  pluginCard,
  priceTag,
  productPageDescription,
  productPageTitle,
} from "../../../lib/metadata.ts";
import type { ProductPresetBank } from "../../../lib/presets.ts";
import { FACTORY_PRESETS } from "../../../lib/presets.ts";
import { PRODUCT_IMAGES } from "../../../lib/product-images.ts";
import type { ProductRelease } from "../../../lib/releases.ts";
import {
  ALL_FORMATS,
  formatNames,
  SYSTEM_NAMES,
} from "../../../lib/requirements.ts";
import {
  BUNDLE,
  EDITION,
  formatPrice,
  inEdition,
  nameOf,
  priceOf,
  productOffer,
  sellsHere,
  storeKey,
} from "../../../lib/store.ts";
import type { Sales } from "../../../lib/store.ts";
import {
  breadcrumbJsonLd,
  pluginPath,
  productJsonLd,
  videoJsonLd,
} from "../../../lib/structured-data.ts";
import { chaptersForProduct } from "../../../lib/youtube-fs.ts";
import { readKnownIssues } from "../../../server/known-issues.ts";
import { readProductReleaseForPage } from "../../../server/releases.ts";
import { run } from "../../../server/runtime.ts";
import { readSales } from "../../../server/sales.ts";
import manifest from "../../audioManifest.json" with { type: "json" };
import FaqLink from "../../faq-link.tsx";
import FormGlyph from "../../form-glyph.tsx";
import InstallNotes from "../../install-notes.tsx";
import JsonLd from "../../json-ld.tsx";
import {
  CARD_SIZES,
  ProductGallery,
  ProductVideo,
} from "../../product-media.tsx";
import { gestureHint } from "../../sculpture/gestures.ts";
import ShowcasePlayer from "../../showcase-player.tsx";
import CollectionHub from "../collection-hub.tsx";
import { ProductFiles, ProductOffer } from "../product-offer.tsx";
import SystemRequirements from "../system-requirements.tsx";

// Every page is built ahead from the catalogue and refreshed with the release feed.
export const revalidate = 60;
export const dynamicParams = false;
export const generateStaticParams = () => [
  ...PRODUCT_SLUGS.map((slug) => ({ slug: productUrlSlug(slug) })),
  ...STOCKED_COLLECTIONS.map(({ slug }) => ({ slug })),
];

type HueStyle = CSSProperties & { "--hue": number };
const hueStyle = (hue: number): HueStyle => ({ "--hue": hue });

const PRESET_COUNT = /(?<count>\d+) factory presets/u;

const presetCount = (product: Product): string | undefined => {
  const count = PRESET_COUNT.exec(product.credits)?.groups?.count;
  return count === undefined ? undefined : `${count} factory presets`;
};

interface PluginPageProps {
  params: Promise<{ slug: string }>;
}

export const generateMetadata = async ({
  params,
}: PluginPageProps): Promise<Metadata> => {
  const { slug: rawSlug } = await params;
  const slug = resolveProductSlug(rawSlug);
  if (slug !== undefined) {
    const product = PRODUCTS_BY_SLUG[slug];
    return {
      ...pageMeta(pluginPath(product.slug), pluginCard(product)),
      description: productPageDescription(product),
      title: productPageTitle(product),
    };
  }
  const collection = resolveCollection(rawSlug);
  if (collection !== undefined) {
    return {
      ...pageMeta(collectionPath(collection.slug)),
      description: collection.description,
      title: collection.title,
    };
  }
  return {};
};

interface ProductHeroProps {
  product: Product;
  release: ProductRelease | undefined;
  unavailable: boolean;
  knownIssues: KnownIssue[] | null;
  sales: Sales;
}

const FORMATS = formatNames(ALL_FORMATS).replace(
  "Audio Unit",
  "Audio Unit (macOS)"
);

const ProductHero = ({
  product,
  release,
  unavailable,
  knownIssues,
  sales,
}: ProductHeroProps) => {
  const { slug } = product;
  const presets = presetCount(product);
  return (
    <header className="product-hero wrap">
      <div className="product-hero__copy">
        <nav aria-label="Breadcrumb" className="crumbs mono">
          <Link href="/plugins" transitionTypes={["nav-back"]}>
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
          <ViewTransition default="none" name={`plugin-${slug}`} share="morph">
            <span>{product.name}</span>
          </ViewTransition>
        </h1>
        <p className="product-hero__lede">{product.tagline}</p>
        {slug === "tract-form" &&
          release &&
          compareVersionsDesc(release.version, "4.0.0") > 0 && (
            <p className="product-hero__notice">
              <strong>Version 4 preview.</strong> The film, demos and 100
              presets on this page use the new engine. The current download is
              version {release.version} and includes the earlier engine and
              presets.
            </p>
          )}
        {slug === "afterbar" && (
          <p className="product-hero__notice">
            <strong>Experimental.</strong> Features and presets may change at
            any time. Saved projects may stop opening. There’s no guarantee it
            will work. Keep your originals and export the MIDI. Try the example
            offline. Analysis and generation send the selected music and brief
            to OpenAI. You supply an API key and pay for API usage.
          </p>
        )}
        <div id="offer">
          <ProductOffer
            product={product}
            release={release}
            sales={sales}
            unavailable={unavailable}
          />
        </div>
        <dl className="facts">
          <div>
            <dt>Price</dt>
            <dd>
              {priceTag(product)}
              {inEdition(slug) && (
                <span className="muted">
                  {" "}
                  · or in{" "}
                  {sellsHere(BUNDLE, sales) ? (
                    <Link href="/#buy">
                      {nameOf(BUNDLE)}, {formatPrice(priceOf(BUNDLE))}
                    </Link>
                  ) : (
                    `${nameOf(BUNDLE)}, ${formatPrice(priceOf(BUNDLE))}`
                  )}
                  , {INTRO_PRICE_NOTE}
                </span>
              )}
            </dd>
          </div>
          <div>
            <dt>Formats</dt>
            <dd>{FORMATS}</dd>
          </div>
          <div>
            <dt>Runs on</dt>
            <dd>
              <a href="#requirements">{SYSTEM_NAMES.join(" · ")}</a>
            </dd>
          </div>
          <div>
            <dt>Source</dt>
            <dd>
              <a href={`${STUDIO.repository}/tree/main/products/${slug}`}>
                {product.license} ↗
              </a>
            </dd>
          </div>
          {presets !== undefined && (
            <div>
              <dt>Sounds</dt>
              <dd>
                <a href="#presets">{presets}</a>
              </dd>
            </div>
          )}
          {knownIssues !== null && knownIssues.length > 0 && (
            <div>
              <dt>Known issues</dt>
              <dd>
                <a href="#requirements">{knownIssues.length} open</a>
              </dd>
            </div>
          )}
        </dl>
      </div>
      <div
        className="product-hero__stage grab"
        data-grab=""
        data-shot=""
        data-zoom="1"
      >
        <div className="grab__bar">
          <span aria-hidden="true" className="grab__hint" data-grab-hint="">
            {gestureHint(product.form)}
          </span>
          <button
            className="btn btn--quiet grab__enable"
            data-enable-scene=""
            hidden
            type="button"
          >
            Enable 3D
          </button>
        </div>
      </div>
    </header>
  );
};

interface ProductMediaSectionProps {
  product: Product;
  media: ProductMediaEntry | undefined;
  fallbackImage: StaticImageData | undefined;
}

const ProductMediaSection = ({
  product,
  media,
  fallbackImage,
}: ProductMediaSectionProps) => (
  <section
    aria-label={`${product.name} demo and screenshots`}
    className="product-section product-media wrap"
  >
    {media?.video !== undefined && (
      <ProductVideo
        name={product.name}
        slug={product.slug}
        video={media.video}
      />
    )}
    {media?.video === undefined && fallbackImage !== undefined && (
      <Image
        alt={product.alt}
        className="studio-interface"
        fetchPriority="high"
        loading="eager"
        sizes={CARD_SIZES}
        src={fallbackImage}
      />
    )}
    {media?.gallery !== undefined && (
      <ProductGallery items={media.gallery} name={product.name} />
    )}
  </section>
);

interface ProductPresetsSectionProps {
  bank: ProductPresetBank;
  product: Product;
}

const ProductPresetsSection = ({
  bank,
  product,
}: ProductPresetsSectionProps) => (
  <section
    aria-labelledby="presets-title"
    className="product-section wrap"
    id="presets"
  >
    <div className="section__head">
      <h2 id="presets-title">Factory presets in {product.name}</h2>
      <p className="mono muted">
        {bank.total} presets · {bank.categories.length} categories ·{" "}
        <Link href={`${manualPath(product.slug)}#examples`}>
          Track examples →
        </Link>
      </p>
    </div>
    <div className="preset-grid">
      {bank.categories.map(({ category, presets }) => (
        <section
          aria-label={`${category} (${presets.length})`}
          className="preset-group"
          key={category}
        >
          <header className="preset-group__head">
            <h3>{category}</h3>
            <span className="mono muted">{presets.length}</span>
          </header>
          {/* oxlint-disable-next-line jsx-a11y/no-redundant-roles -- globals.css resets list-style via [role="list"] for Safari VoiceOver */}
          <ul className="preset-group__list" role="list">
            {presets.map((preset) => (
              <li key={preset}>{preset}</li>
            ))}
          </ul>
        </section>
      ))}
    </div>
  </section>
);

interface ProductInstallSectionProps {
  knownIssues: KnownIssue[] | null;
  product: Product;
  release: ProductRelease | undefined;
  sales: Sales;
}

const ProductInstallSection = ({
  knownIssues,
  product,
  release,
  sales,
}: ProductInstallSectionProps) => {
  const { slug } = product;
  return (
    <section
      aria-labelledby="get-title"
      className="product-section product-get wrap"
      id="get"
    >
      <div>
        <h2 id="get-title">Install and verify</h2>
        <SystemRequirements knownIssues={knownIssues} product={product} />
        <ProductFiles product={product} release={release} sales={sales} />
        <InstallNotes product={product} />
      </div>
      {/* oxlint-disable-next-line jsx-a11y/no-redundant-roles -- globals.css resets list-style via [role="list"] for Safari VoiceOver */}
      <ul className="product-links" role="list">
        <li>
          <Link href={manualPath(slug)}>
            User manual and parameter reference →
          </Link>
        </li>
        <li>
          <Link href={changelogPath(slug)}>
            Version history and release notes →
          </Link>
        </li>
        <li>
          <a href={`${STUDIO.repository}/tree/main/products/${slug}`}>
            Source and build instructions ↗
          </a>
        </li>
        {release !== undefined && (
          <li>
            <a href={release.url}>Release notes for {release.version} ↗</a>
          </li>
        )}
        {product.learnHref !== undefined && (
          <li>
            <Link href={product.learnHref}>Interactive field guide →</Link>
          </li>
        )}
        {inEdition(slug) && sellsHere(BUNDLE, sales) && (
          <li>
            <Link href="/#buy">
              {nameOf(BUNDLE)}: every paid plugin so far and every one released
              in {EDITION}, {formatPrice(priceOf(BUNDLE))} →
            </Link>
          </li>
        )}
      </ul>
    </section>
  );
};

interface BuyBarProps {
  bundle: string | null;
  buy: string | null;
  product: Product;
}

const BuyBarActions = ({ bundle, buy, product }: BuyBarProps) => {
  if (product.tier === "paid" && (buy !== null || bundle !== null)) {
    return (
      <>
        {buy !== null && (
          <a
            className="btn btn--primary"
            data-product={product.slug}
            data-track="buy"
            href={buy}
            rel="nofollow"
          >
            Buy · {formatPrice(product.price)}
          </a>
        )}
        {bundle !== null && (
          <a
            className={
              buy === null ? "btn btn--primary btn--bundle" : "btn btn--bundle"
            }
            data-product={storeKey(BUNDLE)}
            data-track="buy"
            href={bundle}
            rel="nofollow"
          >
            {nameOf(BUNDLE)} · {formatPrice(priceOf(BUNDLE))}
          </a>
        )}
      </>
    );
  }
  if (product.tier === "free") {
    return (
      <a className="btn btn--primary" href="#offer">
        Download free
      </a>
    );
  }
  return (
    <a
      className="btn btn--primary"
      href={`${STUDIO.repository}/tree/main/products/${product.slug}`}
    >
      Source ↗
    </a>
  );
};

const BuyBar = ({ bundle, buy, product }: BuyBarProps) => (
  <aside aria-label={`Get ${product.name}`} className="buybar">
    <div className="buybar__inner wrap">
      <p>
        <b>{product.name}</b>{" "}
        <span className="muted">· {priceTag(product)}</span>
        {product.tier === "paid" && (
          <span>
            {" "}
            · <FaqLink />
          </span>
        )}
      </p>
      <div className="buybar__actions">
        <BuyBarActions bundle={bundle} buy={buy} product={product} />
      </div>
    </div>
  </aside>
);

const RelatedPluginsSection = ({ product }: { product: Product }) => {
  const related = relatedProducts(product.slug, 4);
  const shelfSlug = shelfCollectionSlug(product.shelf);
  const familySlug = familyCollectionSlug(product.family);
  return (
    <section
      aria-labelledby="related-title"
      className="product-section related wrap"
    >
      <div className="section__head">
        <h2 id="related-title">Related plugins</h2>
        <nav aria-label="Browse plugin categories" className="related__hubs">
          <Link className="btn btn--quiet" href={collectionPath(shelfSlug)}>
            {shelfLabelOf(product.shelf)}
          </Link>
          {familySlug !== shelfSlug && (
            <Link className="btn btn--quiet" href={collectionPath(familySlug)}>
              All {familySlug}
            </Link>
          )}
          {product.tier === "free" && (
            <Link className="btn btn--quiet" href="/plugins/free">
              Free plugins
            </Link>
          )}
          <Link className="btn btn--quiet" href="/plugins">
            All {PRODUCTS.length} plugins
          </Link>
        </nav>
      </div>
      {/* oxlint-disable-next-line jsx-a11y/no-redundant-roles -- globals.css resets list-style via [role="list"] for Safari VoiceOver */}
      <ul className="related__grid" role="list">
        {related.map(({ product: item, reason }) => (
          <li key={item.slug}>
            <Link
              className="related__card plugin"
              href={pluginPath(item.slug)}
              style={hueStyle(item.hue)}
              transitionTypes={["nav-forward"]}
            >
              <span className="related__meta mono">
                <FormGlyph form={item.form} />
                <span>{reason}</span>
                <span className="related__price">
                  {item.tier === "free" ? "Free" : formatPrice(item.price)}
                </span>
              </span>
              <strong className="related__name">{item.name}</strong>
              <span className="related__kind muted">{item.kind}</span>
              <span className="related__tagline muted">{item.tagline}</span>
            </Link>
          </li>
        ))}
      </ul>
    </section>
  );
};

const PluginPage = async ({ params }: PluginPageProps) => {
  const { slug: rawSlug } = await params;
  const slug = resolveProductSlug(rawSlug);
  if (slug === undefined) {
    const collection = resolveCollection(rawSlug);
    if (collection !== undefined) {
      return <CollectionHub collection={collection} />;
    }
    notFound();
  }
  const product = PRODUCTS_BY_SLUG[slug];
  const [{ release, unavailable: productUnavailable }, knownIssues, sales] =
    await Promise.all([
      run(readProductReleaseForPage(slug)),
      run(readKnownIssues(product)),
      run(readSales),
    ]);
  const media = PRODUCT_MEDIA[slug];
  const fallbackImage = PRODUCT_IMAGES[slug];
  const picture = media?.video?.poster ?? fallbackImage?.src;
  const { buy, bundle } = productOffer(product, sales, {
    hasRelease: release !== undefined,
    unavailable: productUnavailable,
  });

  const demoVideo = media?.video;
  const demoSource =
    demoVideo?.sources.find(({ src }) => src.endsWith(".mp4")) ??
    demoVideo?.sources[0];

  return (
    <main id="main">
      <JsonLd
        data={[
          productJsonLd(product, release, picture, {
            screenshots: media?.gallery?.map(({ src }) => src),
            sold: sellsHere(slug, sales),
            unavailable: productUnavailable,
          }),
          breadcrumbJsonLd(product),
          ...(demoVideo !== undefined && demoSource !== undefined
            ? [
                videoJsonLd({
                  chapters: chaptersForProduct(slug),
                  contentUrl: demoSource.src,
                  description: demoVideo.caption,
                  durationSeconds: demoVideo.seconds,
                  name: demoVideo.title,
                  pageUrl: pluginPath(slug),
                  thumbnailUrl: demoVideo.poster,
                  uploadDate: demoVideo.uploadDate,
                }),
              ]
            : []),
        ]}
      />
      <article
        className="product"
        data-bpm={product.bpm}
        data-form={product.form}
        data-href={pluginPath(slug)}
        data-hue={product.hue}
        data-kind={product.kind}
        data-plugin={slug}
        data-stage-plugin=""
        style={hueStyle(product.hue)}
      >
        <ProductHero
          knownIssues={knownIssues}
          product={product}
          release={release}
          sales={sales}
          unavailable={productUnavailable}
        />
        <ProductMediaSection
          fallbackImage={fallbackImage}
          media={media}
          product={product}
        />

        <section
          aria-labelledby="listen-title"
          className="product-section product-intro wrap"
        >
          <div className="product-intro__text">
            <h2 id="listen-title">What it does</h2>
            <p className="product-intro__body">{product.body}</p>
            <p className="muted">{product.credits}</p>
          </div>
          <ShowcasePlayer
            hue={product.hue}
            productName={product.name}
            slug={slug}
            tracks={manifest[slug]}
          />
        </section>

        <section
          aria-labelledby="inside-title"
          className="product-section wrap"
        >
          <h2 id="inside-title">Inside {product.name}</h2>
          {/* oxlint-disable-next-line jsx-a11y/no-redundant-roles -- globals.css resets list-style via [role="list"] for Safari VoiceOver */}
          <ul className="features" role="list">
            {product.features.map(([title, text]) => (
              <li key={title}>
                <h3>{title}</h3>
                <p>{text}</p>
              </li>
            ))}
          </ul>
        </section>

        {FACTORY_PRESETS[slug].total > 0 && (
          <ProductPresetsSection
            bank={FACTORY_PRESETS[slug]}
            product={product}
          />
        )}

        <ProductInstallSection
          knownIssues={knownIssues}
          product={product}
          release={release}
          sales={sales}
        />

        <RelatedPluginsSection product={product} />

        <BuyBar bundle={bundle} buy={buy} product={product} />
      </article>
    </main>
  );
};

export default PluginPage;
