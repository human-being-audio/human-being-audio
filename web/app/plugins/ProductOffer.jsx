import { PLATFORMS } from "../../lib/catalog.mjs";
import { PORTAL, formatPrice, productOffer } from "../../lib/store.mjs";
import SaleTerms from "../SaleTerms";

// What a plug-in page offers at the top: Buy when this deployment's store sells it, and every
// download its GitHub release links. Buy links are GETs that open a checkout, so crawlers must not
// follow them (rel="nofollow"; robots.txt also keeps them off /api/).
export function ProductOffer({ product, release, unavailable }) {
  const { slug, name } = product;
  const { buy, linked } = productOffer(product);
  const downloads = release?.downloads.filter(linked) ?? [];
  // The release check (web/release/downloads.spec.ts) finds a new version by this heading.
  const verb = product.tier === "paid" ? "Get" : "Download";
  return (
    <div className="offer">
      <h2 className="offer__title">
        {verb} {name}
        {release && ` ${release.version}`}
      </h2>
      <div className="studio-actions">
        {buy && (
          <a className="btn btn--primary" href={buy} rel="nofollow" data-track="buy" data-product={slug}>
            Buy for macOS, Windows and Linux · {formatPrice(product.price)}
          </a>
        )}
        {downloads.map((asset) => (
          <a
            key={asset.os}
            className={buy ? "btn" : "btn btn--primary"}
            href={asset.url}
            data-track="download"
            data-product={slug}
            data-os={asset.os}
          >
            {PLATFORMS[asset.os]}
          </a>
        ))}
      </div>
      {offerNotes({ buy, release, unavailable }).map((note) => (
        <p key={note} className="offer__note muted">
          {note}
        </p>
      ))}
      {buy && (
        <p className="offer__note">
          Already a buyer? <a href={PORTAL}>Get your downloads ↗</a>
        </p>
      )}
      {product.tier === "paid" && <SaleTerms className="offer__note" />}
    </div>
  );
}

function offerNotes({ buy, release, unavailable }) {
  const notes = [];
  if (buy) {
    notes.push(
      "The source is free on GitHub. Buying gets the signed installers, every update in your store library, and support.",
    );
  } else if (release?.downloads.some((asset) => !asset.url)) {
    notes.push(
      "The signed macOS, Windows and Linux installers of this version are sold through the store, which isn’t open yet. The source is free on GitHub.",
    );
  }
  if (release) notes.push(`Released ${release.date}. The files and their checksums are below.`);
  else if (unavailable) notes.push("Download status is temporarily unavailable.");
  else notes.push("A packaged studio release has yet to be published.");
  return notes;
}

// Every file of the release, with its size and SHA-256, including the ones the store delivers.
export function ProductFiles({ product, release }) {
  if (!release) return null;
  const { linked } = productOffer(product);
  return (
    <details className="files">
      <summary>Files and checksums</summary>
      <dl>
        {release.downloads.map((asset) => (
          <div key={asset.os}>
            <dt>
              {asset.file} · {(asset.bytes / 1e6).toFixed(1)} MB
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
}
