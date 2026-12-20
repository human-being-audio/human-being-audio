import Link from "next/link";

import { PRODUCTS, STUDIO } from "../../lib/catalog.ts";
import type {
  CollectionSlug,
  StockedCollection,
} from "../../lib/collections.ts";
import { collectionPath, STOCKED_COLLECTIONS } from "../../lib/collections.ts";
import { ALL_FORMATS } from "../../lib/requirements.ts";
import { newLaunches } from "../../lib/storefront.ts";
import {
  breadcrumbTrailJsonLd,
  collectionPageJsonLd,
} from "../../lib/structured-data.ts";
import { readReleasesForPage } from "../../server/releases.ts";
import { run } from "../../server/runtime.ts";
import JsonLd from "../json-ld.tsx";
import PluginCard from "../plugin-card.tsx";
import { StageWindow } from "../plugin-catalog.tsx";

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
  const now = new Date();
  const isNew = new Set(newLaunches(releases, now).map((r) => r.product));
  const path = collectionPath(collection.slug);
  const freeCount = collection.products.filter((p) => p.tier === "free").length;
  const tierSummary = tierSummaryOf(collection, freeCount);
  const [firstProduct] = collection.products;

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
      <section
        aria-labelledby="collection-title"
        className="section catalog catalog--page"
      >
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
            <p className="catalog__notice">
              <output>
                GitHub release data is unavailable.{" "}
                <a href={`${STUDIO.repository}/releases`}>
                  See releases on GitHub.
                </a>
              </output>
            </p>
          )}
          <div className="catalog__grid">
            <div className="catalog__list">
              {collection.products.map((product) => (
                <PluginCard
                  headingLevel="h2"
                  isNew={isNew.has(product.slug)}
                  key={product.slug}
                  product={product}
                  release={releases.find((r) => r.product === product.slug)}
                  showLinks
                  unavailable={unavailable || errors.has(product.slug)}
                />
              ))}
            </div>
            {firstProduct !== undefined && (
              <StageWindow firstProduct={firstProduct} />
            )}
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
