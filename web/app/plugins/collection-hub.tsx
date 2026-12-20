import Image from "next/image";
import Link from "next/link";
import type { CSSProperties } from "react";

import type { Product } from "../../lib/catalog.ts";
import { PRODUCTS, STUDIO } from "../../lib/catalog.ts";
import type {
  CollectionSlug,
  StockedCollection,
} from "../../lib/collections.ts";
import { collectionPath, STOCKED_COLLECTIONS } from "../../lib/collections.ts";
import { manualPath } from "../../lib/manuals.ts";
import { cardPicture } from "../../lib/product-images.ts";
import type { ProductRelease } from "../../lib/releases.ts";
import { ALL_FORMATS } from "../../lib/requirements.ts";
import { formatPrice } from "../../lib/store.ts";
import {
  breadcrumbTrailJsonLd,
  collectionPageJsonLd,
  pluginPath,
} from "../../lib/structured-data.ts";
import { readReleasesForPage } from "../../server/releases.ts";
import { run } from "../../server/runtime.ts";
import FormGlyph from "../form-glyph.tsx";
import JsonLd from "../json-ld.tsx";

type HueStyle = CSSProperties & { "--hue": number };
const hueStyle = (hue: number): HueStyle => ({ "--hue": hue });

const priceLabel = (product: Product): string =>
  product.tier === "free" ? "Free" : formatPrice(product.price);

const versionLabel = (
  release: ProductRelease | undefined,
  unavailable: boolean
): string => {
  if (release !== undefined) {
    return `v${release.version}`;
  }
  return unavailable ? "Status unavailable" : "Coming soon";
};

export interface CollectionNavProps {
  readonly current?: CollectionSlug | "all";
}

export const CollectionNav = ({ current = "all" }: CollectionNavProps) => (
  <nav aria-label="Plugin collections" className="collection-nav">
    <Link
      aria-current={current === "all" ? "page" : undefined}
      className="chip"
      href="/plugins"
    >
      All <span className="chip__count">{PRODUCTS.length}</span>
    </Link>
    {STOCKED_COLLECTIONS.map(({ products, shortLabel, slug }) => (
      <Link
        aria-current={current === slug ? "page" : undefined}
        className="chip"
        href={collectionPath(slug)}
        key={slug}
      >
        {shortLabel} <span className="chip__count">{products.length}</span>
      </Link>
    ))}
  </nav>
);

export interface CollectionHubProps {
  readonly collection: StockedCollection;
}

const tierSummaryOf = (
  collection: StockedCollection,
  freeCount: number
): string => {
  const countLine =
    collection.products.length === 1
      ? "1 plugin"
      : `${collection.products.length} plugins`;
  if (collection.slug === "free" || freeCount === collection.products.length) {
    return `${countLine} · all free & source-available`;
  }
  if (freeCount > 0) {
    return `${countLine} (${freeCount} free) · source-available`;
  }
  return `${countLine} · source-available`;
};

const CollectionHub = async ({ collection }: CollectionHubProps) => {
  const { releases, errors, unavailable } = await run(readReleasesForPage);
  const path = collectionPath(collection.slug);
  const freeCount = collection.products.filter((p) => p.tier === "free").length;
  const tierSummary = tierSummaryOf(collection, freeCount);

  return (
    <main id="main">
      <JsonLd
        data={[
          collectionPageJsonLd({
            description: collection.description,
            name: collection.name,
            path,
            products: collection.products,
          }),
          breadcrumbTrailJsonLd([
            { name: "Home", path: "/" },
            { name: "Plugins", path: "/plugins" },
            { name: collection.name, path },
          ]),
        ]}
      />
      <section aria-labelledby="collection-title" className="section catalog">
        <div className="wrap">
          <nav aria-label="Breadcrumb" className="crumbs mono">
            <Link href="/plugins">Plugins</Link>
            <span aria-hidden="true">/</span>
            <span aria-current="page">{collection.shortLabel}</span>
          </nav>
          <div className="section__head">
            <header className="page__head">
              <p className="page__eyebrow mono">{collection.eyebrow}</p>
              <h1 id="collection-title">{collection.name}</h1>
              <p className="page__lede">{collection.intro}</p>
              <p className="collection-meta mono muted">
                {tierSummary} · macOS, Windows &amp; Linux ·{" "}
                {ALL_FORMATS.join(" · ")}
              </p>
            </header>
            <Link className="btn btn--quiet" href="/#guide">
              Which one should I get? →
            </Link>
          </div>
          <CollectionNav current={collection.slug} />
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
          <div className="collection-grid">
            {collection.products.map((product) => {
              const release = releases.find((r) => r.product === product.slug);
              return (
                <article
                  className="collection-card"
                  data-plugin={product.slug}
                  key={product.slug}
                  style={hueStyle(product.hue)}
                >
                  <div className="card__frame">
                    <Image
                      alt={`${product.name} ${product.kind} plugin interface`}
                      className="card__shot"
                      sizes="(max-width: 46rem) 92vw, (max-width: 72rem) 46vw, 28rem"
                      src={cardPicture(product.slug)}
                    />
                  </div>
                  <div className="collection-card__body">
                    <p className="card__kind mono">
                      <FormGlyph form={product.form} />
                      <span>{product.kind}</span>
                    </p>
                    <h2 className="collection-card__name">
                      <Link href={pluginPath(product.slug)}>
                        {product.name}
                      </Link>
                    </h2>
                    <p className="collection-card__tagline">
                      {product.tagline}
                    </p>
                    <p className="card__meta mono">
                      <span className="badge" data-tier={product.tier}>
                        {priceLabel(product)}
                      </span>
                      <span className="muted">
                        {versionLabel(
                          release,
                          unavailable || errors.has(product.slug)
                        )}
                      </span>
                    </p>
                    <div className="collection-card__links mono">
                      <Link href={pluginPath(product.slug)}>Plugin page →</Link>
                      <Link href={manualPath(product.slug)}>Manual</Link>
                      {product.learnHref !== undefined && (
                        <Link href={product.learnHref}>Field Guide</Link>
                      )}
                    </div>
                  </div>
                </article>
              );
            })}
          </div>
          <nav aria-label="Explore more" className="collection-foot">
            <Link className="btn btn--quiet" href="/plugins">
              ← All {PRODUCTS.length} plugins
            </Link>
            <Link className="btn btn--quiet" href="/learn">
              Interactive Field Guides →
            </Link>
          </nav>
        </div>
      </section>
    </main>
  );
};

export default CollectionHub;
