import type { Product } from "../../lib/catalog.ts";
import { PLATFORMS } from "../../lib/catalog.ts";
import type { ProductRelease } from "../../lib/releases.ts";
import { SYSTEMS } from "../../lib/requirements.ts";
import {
  BUNDLE,
  checkoutHref,
  formatPrice,
  nameOf,
  PORTAL,
  priceOf,
  productOffer,
  sellsHere,
  storeKey,
} from "../../lib/store.ts";
import SaleTerms from "../sale-terms.tsx";

interface OfferNotesInput {
  bundle: boolean;
  buy: string | null;
  release: ProductRelease | undefined;
  unavailable: boolean;
}

const offerNotes = ({
  bundle,
  buy,
  release,
  unavailable,
}: OfferNotesInput): string[] => {
  const notes: string[] = [];
  if (buy !== null || bundle) {
    notes.push(
      `The source is free on GitHub. Buying gets the signed ${SYSTEMS} installers, every update in your store library, and support.`
    );
  } else if (
    release?.downloads.some(
      (asset) => asset.url === undefined || asset.url.length === 0
    ) === true
  ) {
    notes.push(
      `The signed ${SYSTEMS} installers of this version are sold through the store, which isn’t open yet. The source is free on GitHub.`
    );
  }
  if (release !== undefined) {
    notes.push(
      `Released ${release.date}. The files and their checksums are below.`
    );
  } else if (unavailable) {
    notes.push("Download status is temporarily unavailable.");
  } else {
    notes.push("A packaged studio release has yet to be published.");
  }
  return notes;
};

export interface ProductOfferProps {
  product: Product;
  release: ProductRelease | undefined;
  unavailable: boolean;
}

// What a plug-in page offers at the top: Buy when this deployment's store sells it, and every
// download its GitHub release links. Buy links are GETs that open a checkout, so crawlers must not
// follow them (rel="nofollow"; robots.txt also keeps them off /api/).
export const ProductOffer = ({
  product,
  release,
  unavailable,
}: ProductOfferProps) => {
  const { slug, name } = product;
  const { buy, linked } = productOffer(product);
  const bundle = product.tier === "paid" && sellsHere(BUNDLE);
  const downloads = release?.downloads.filter(linked) ?? [];
  // The release check (web/release/downloads.spec.ts) finds a new version by this heading.
  const verb = product.tier === "paid" ? "Get" : "Download";
  return (
    <div className="offer">
      <h2 className="offer__title">
        {verb} {name}
        {release !== undefined && ` ${release.version}`}
      </h2>
      <div className="studio-actions">
        {/* The release check (web/release/downloads.spec.ts) finds this link by its label. */}
        {buy !== null && product.tier === "paid" && (
          <a
            className="btn btn--primary"
            data-product={slug}
            data-track="buy"
            href={buy}
            rel="nofollow"
          >
            Buy {name} · {formatPrice(product.price)}
          </a>
        )}
        {bundle && (
          <a
            className={
              buy === null ? "btn btn--primary btn--bundle" : "btn btn--bundle"
            }
            data-product={storeKey(BUNDLE)}
            data-track="buy"
            href={checkoutHref(BUNDLE)}
            rel="nofollow"
          >
            Buy {nameOf(BUNDLE)} · {formatPrice(priceOf(BUNDLE))}
          </a>
        )}
        {downloads.map((asset) => (
          <a
            className={buy === null && !bundle ? "btn btn--primary" : "btn"}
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
      {offerNotes({ bundle, buy, release, unavailable }).map((note) => (
        <p className="offer__note muted" key={note}>
          {note}
        </p>
      ))}
      {(buy !== null || bundle) && (
        <p className="offer__note">
          Already a buyer? <a href={PORTAL}>Get your downloads ↗</a>
        </p>
      )}
      {product.tier === "paid" && <SaleTerms className="offer__note" />}
    </div>
  );
};

export interface ProductFilesProps {
  product: Product;
  release: ProductRelease | undefined;
}

// Every file of the release, with its size and SHA-256, including the ones the store delivers.
export const ProductFiles = ({ product, release }: ProductFilesProps) => {
  if (release === undefined) {
    return null;
  }
  const { linked } = productOffer(product);
  return (
    <details className="files">
      <summary>Files and checksums</summary>
      <dl>
        {release.downloads.map((asset) => (
          <div key={asset.os}>
            <dt>
              {asset.file} · {(asset.bytes / 1_000_000).toFixed(1)} MB
              {!linked(asset) && " · delivered by the store"}
            </dt>
            <dd>
              <code>{asset.sha256}</code>
            </dd>
          </div>
        ))}
      </dl>
    </details>
  );
};
