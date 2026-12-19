import Link from "next/link";

import type { Product } from "../../lib/catalog.ts";
import { PLATFORMS, STUDIO } from "../../lib/catalog.ts";
import { FAQ_CREDIT_PATH } from "../../lib/faq.ts";
import type { ProductRelease } from "../../lib/releases.ts";
import { SYSTEMS } from "../../lib/requirements.ts";
import {
  BUNDLE,
  bundleValue,
  formatPrice,
  inEdition,
  nameOf,
  PORTAL,
  priceOf,
  productOffer,
  sellsHere,
  storeKey,
} from "../../lib/store.ts";
import type { Sales } from "../../lib/store.ts";
import EmailSignup from "../email-signup.tsx";
import SaleTerms from "../sale-terms.tsx";

interface OfferNotesInput {
  bundle: string | null;
  buy: string | null;
  paid: boolean;
  release: ProductRelease | undefined;
  unavailable: boolean;
}

const offerNotes = ({
  bundle,
  buy,
  paid,
  release,
  unavailable,
}: OfferNotesInput): string[] => {
  const notes: string[] = [];
  if (buy !== null || bundle !== null) {
    notes.push(
      `The source is public on GitHub for personal, non-commercial use. Buying gets the signed ${SYSTEMS} installers, commercial audio production rights, every update we release in your store library, and support.`
    );
  } else if (
    release?.downloads.some(
      (asset) => asset.url === undefined || asset.url.length === 0
    ) === true
  ) {
    notes.push(
      `The signed ${SYSTEMS} installers of this version are sold through the store, which isn’t open yet. The source is public on GitHub for non-commercial use.`
    );
  }
  if (release !== undefined) {
    notes.push(
      `Released ${release.date}. The files and their checksums are below.`
    );
  } else if (unavailable) {
    notes.push("Download status is temporarily unavailable.");
  } else if (paid) {
    notes.push(
      "A packaged studio release has yet to be published. Signed installers go on sale here with its first release; the source is public on GitHub for non-commercial use."
    );
  } else {
    notes.push("A packaged studio release has yet to be published.");
  }
  return notes;
};

interface BundleNotesProps {
  buy: boolean;
  product: Product;
}

// Beside Buy buttons that offer the bundle: a single bought now counts towards it later (the
// FAQ's credit answer), and what it is worth against its plug-ins bought one by one.
const BundleNotes = ({ buy, product }: BundleNotesProps) => (
  <>
    {buy && product.tier === "paid" && (
      <p className="offer__note">
        Buy {product.name} now and its {formatPrice(product.price)} counts
        towards {nameOf(BUNDLE)} later.{" "}
        <Link href={FAQ_CREDIT_PATH}>How the credit works</Link>
      </p>
    )}
    <p className="offer__note muted">
      {nameOf(BUNDLE)}: {bundleValue()}.
    </p>
  </>
);

export interface ProductOfferProps {
  product: Product;
  release: ProductRelease | undefined;
  sales: Sales;
  unavailable: boolean;
}

// What a plug-in page offers at the top: Buy when this deployment's store sells it and a release
// exists (or the feed is temporarily unavailable), and every download its GitHub release links.
// Under a free plug-in's downloads sits the email list's form, which the download never waits on.
// Buy links are GETs that open a checkout, so crawlers must not follow them (rel="nofollow";
// robots.txt also keeps them off /api/).
export const ProductOffer = ({
  product,
  release,
  sales,
  unavailable,
}: ProductOfferProps) => {
  const { slug, name } = product;
  const { buy, bundle, linked } = productOffer(product, sales, {
    hasRelease: release !== undefined,
    unavailable,
  });
  const downloads = release?.downloads.filter(linked) ?? [];
  // The release check (web/release/downloads.spec.ts) finds a new version by this heading.
  const verb = product.tier === "paid" ? "Get" : "Download";
  const hasPrimaryAction =
    buy !== null || bundle !== null || downloads.length > 0;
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
            Buy {nameOf(BUNDLE)} · {formatPrice(priceOf(BUNDLE))}
          </a>
        )}
        {downloads.map((asset) => (
          <a
            className={
              buy === null && bundle === null ? "btn btn--primary" : "btn"
            }
            data-os={asset.os}
            data-product={slug}
            data-track="download"
            href={asset.url}
            key={asset.os}
          >
            {PLATFORMS[asset.os]}
          </a>
        ))}
        {!hasPrimaryAction && (
          <>
            <a
              className="btn"
              href={`${STUDIO.repository}/tree/main/products/${slug}`}
            >
              Source on GitHub ↗
            </a>
            {inEdition(slug) && sellsHere(BUNDLE, sales) && (
              <Link className="btn btn--quiet" href="/#buy">
                Included in {nameOf(BUNDLE)} →
              </Link>
            )}
          </>
        )}
      </div>
      {bundle !== null && <BundleNotes buy={buy !== null} product={product} />}
      {offerNotes({
        bundle,
        buy,
        paid: product.tier === "paid",
        release,
        unavailable,
      }).map((note) => (
        <p className="offer__note muted" key={note}>
          {note}
        </p>
      ))}
      {(buy !== null || bundle !== null) && (
        <p className="offer__note">
          Already a buyer? <a href={PORTAL}>Get your downloads ↗</a>
        </p>
      )}
      {product.tier === "paid" && <SaleTerms className="offer__note" />}
      {product.tier === "free" && downloads.length > 0 && (
        <EmailSignup id="download-signup" product={{ name, slug }} />
      )}
    </div>
  );
};

export interface ProductFilesProps {
  product: Product;
  release: ProductRelease | undefined;
  sales: Sales;
}

// Every file of the release, with its size and SHA-256, including the ones the store delivers.
export const ProductFiles = ({
  product,
  release,
  sales,
}: ProductFilesProps) => {
  if (release === undefined) {
    return null;
  }
  const { linked } = productOffer(product, sales);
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
