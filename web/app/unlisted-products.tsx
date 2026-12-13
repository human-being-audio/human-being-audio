import type { ReactNode } from "react";

import { PLATFORMS, STUDIO } from "../lib/catalog.ts";
import type { ProductMediaEntry } from "../lib/media.ts";
import type { Release } from "../lib/releases.ts";
import { ProductGallery, ProductVideo } from "./product-media.tsx";

export interface UnlistedProduct {
  slug: string;
  name: string;
  media?: ProductMediaEntry;
  notes: readonly string[];
  release: Release<string> | null;
  // Where to send a visitor when no installer on GitHub can be linked: its release.
  fallback?: string;
  // The source tree it was built from.
  source: string;
  license: string;
}

export interface UnlistedProductsProps {
  eyebrow: string;
  title: string;
  lede: string;
  products: readonly UnlistedProduct[];
  // Shown after the products: /lab's email signup.
  after?: ReactNode;
}

// GitHub's release list, searched for the product: every version it published.
export const releasesOf = (slug: string): string =>
  `${STUDIO.repository}/releases?${new URLSearchParams({ expanded: "true", q: slug }).toString()}`;

const Downloads = ({ fallback, name, release, slug }: UnlistedProduct) => {
  const downloads =
    release?.downloads.filter(
      (asset) => typeof asset.url === "string" && asset.url.length > 0
    ) ?? [];
  if (release === null || downloads.length === 0) {
    if (fallback === undefined) {
      return <p>It has no release to download: build it from its source.</p>;
    }
    return (
      <div className="studio-actions">
        <a className="btn" href={fallback}>
          {release === null
            ? `${name} on GitHub ↗`
            : `${name} ${release.version} on GitHub ↗`}
        </a>
      </div>
    );
  }
  return (
    <>
      <div className="studio-actions">
        {downloads.map((asset) => (
          <a
            className="btn btn--primary"
            data-os={asset.os}
            data-product={slug}
            data-track="download"
            href={asset.url}
            key={asset.os}
          >
            {PLATFORMS[asset.os]}
          </a>
        ))}
      </div>
      <details className="files">
        <summary>
          {name} {release.version}: files and checksums
        </summary>
        <dl>
          {downloads.map((asset) => (
            <div key={asset.os}>
              <dt>
                {asset.file} · {(asset.bytes / 1_000_000).toFixed(1)} MB
              </dt>
              <dd>
                <code>{asset.sha256}</code>
              </dd>
            </div>
          ))}
        </dl>
      </details>
    </>
  );
};

// /archive and /lab: one section per product, its id the slug, so /archive#ligature lands on it.
// Both pages are unlisted: their metadata says noindex, the sitemap leaves them out and no listed
// page links to them (tests/lifecycle.test.ts). robots.txt must not disallow them, or a crawler
// that finds them never reads the noindex.
const UnlistedProducts = ({
  eyebrow,
  title,
  lede,
  products,
  after,
}: UnlistedProductsProps) => (
  <main className="page" id="main">
    <div className="wrap">
      <div className="prose">
        <header className="page__head">
          <p className="page__eyebrow mono">{eyebrow}</p>
          <h1>{title}</h1>
          <p className="page__lede">{lede}</p>
        </header>
        {products.map((product) => (
          <section
            aria-labelledby={`${product.slug}-title`}
            id={product.slug}
            key={product.slug}
          >
            <h2 id={`${product.slug}-title`}>{product.name}</h2>
            {product.notes.map((note) => (
              <p key={note}>{note}</p>
            ))}
            {product.media?.video && (
              <ProductVideo
                slug={product.slug}
                name={product.name}
                video={product.media.video}
              />
            )}
            <Downloads {...product} />
            {product.media?.gallery && (
              <ProductGallery
                name={product.name}
                items={product.media.gallery}
              />
            )}
            {/* oxlint-disable-next-line jsx-a11y/no-redundant-roles -- globals.css resets list-style via [role="list"] for Safari VoiceOver */}
            <ul className="product-links" role="list">
              {product.fallback !== undefined && (
                <li>
                  <a href={releasesOf(product.slug)}>
                    Every version on GitHub ↗
                  </a>
                </li>
              )}
              <li>
                <a href={product.source}>Source, {product.license} ↗</a>
              </li>
            </ul>
          </section>
        ))}
        {after}
      </div>
    </div>
  </main>
);

export default UnlistedProducts;
