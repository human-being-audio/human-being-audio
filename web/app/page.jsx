import Image from "next/image";
import Link from "next/link";
import { PLATFORMS, PRODUCTS, PRODUCTS_BY_SLUG, STUDIO } from "../lib/catalog.mjs";
import { PRODUCT_MEDIA } from "../lib/media.mjs";
import { PRODUCT_IMAGES } from "../lib/productImages.mjs";
import { readCatalog } from "../lib/releases.mjs";
import {
  BUNDLE,
  EDITION,
  PAID_SLUGS,
  checkoutHref,
  formatPrice,
  nameOf,
  priceOf,
  productOffer,
  sellsHere,
  storeKey,
} from "../lib/store.mjs";
import Hero from "./Hero";
import { CARD_SIZES, ProductGallery, ProductVideo } from "./ProductMedia";
import ShowcasePlayer from "./ShowcasePlayer";

export const revalidate = 60;

const REPOSITORY_SLUG = new URL(STUDIO.repository).pathname.slice(1);

function Product({ product, release, unavailable }) {
  const { slug } = product;
  const media = PRODUCT_MEDIA[slug];
  // Sold here: this deployment's store has the product, so Buy shows with or without a GitHub
  // release. Otherwise a paid product's installers still on its GitHub release stay linked, as
  // before the store. Buy links are GETs that open a checkout, so crawlers must not follow them.
  const { buy, linked } = productOffer(product);
  const buyLink = buy && (
    <a className="btn" href={buy} rel="nofollow" data-track="buy" data-product={slug}>
      Buy for macOS and Windows · {formatPrice(product.price)}
    </a>
  );
  const storeNote = buy && (
    <p className="muted" style={{ marginTop: "0.75rem" }}>
      The source is free on GitHub. Buying gets the signed installers, every update
      in your store library, and support.
    </p>
  );
  return (
    <article
      id={slug}
      className="plugin studio-product"
      data-plugin={slug}
      data-kind={product.kind}
      data-form={product.form}
      data-hue={product.hue}
      data-bpm={product.bpm}
      style={{ "--hue": product.hue }}
    >
      <div className="studio-product__body">
        <p className="mono muted">{product.kind}</p>
        <h3>{product.name}</h3>
        <p>{product.body}</p>
        {media?.video ? (
          <ProductVideo slug={slug} name={product.name} video={media.video} posterAlt={product.alt} />
        ) : (
          <Image
            src={PRODUCT_IMAGES[slug]}
            alt={product.alt}
            sizes={CARD_SIZES}
            className="studio-interface"
          />
        )}
        {media?.gallery && <ProductGallery name={product.name} items={media.gallery} />}
        <ShowcasePlayer slug={slug} productName={product.name} hue={product.hue} />
        <p className="studio-facts">{product.credits}</p>
        <p className="mono studio-facts">
          {product.license} · VST3 · Audio Unit on Mac · Standalone
        </p>
        <details>
          <summary>Inside {product.name}</summary>
          <dl>
            {product.features.map(([title, text]) => (
              <div key={title}>
                <dt>
                  <strong>{title}</strong>
                </dt>
                <dd>{text}</dd>
              </div>
            ))}
          </dl>
        </details>
        {release ? (
          <>
            <h4>
              {product.tier === "paid" ? "Get" : "Download"} {product.name} {release.version}
            </h4>
            <div className="studio-actions">
              {buyLink}
              {release.downloads
                .filter(linked)
                .map((asset) => (
                  <a
                    key={asset.os}
                    className="btn"
                    href={asset.url}
                    data-track="download"
                    data-product={slug}
                    data-os={asset.os}
                  >
                    {PLATFORMS[asset.os]}
                  </a>
                ))}
            </div>
            {storeNote}
            {!buy && release.downloads.some((asset) => !asset.url) && (
              <p className="muted" style={{ marginTop: "0.75rem" }}>
                The signed macOS and Windows installers of this version are sold through the
                store, which isn&apos;t open yet. The source is free on GitHub.
              </p>
            )}
            <details>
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
          </>
        ) : (
          <>
            {buy && (
              <>
                <h4>Get {product.name}</h4>
                <div className="studio-actions">{buyLink}</div>
                {storeNote}
              </>
            )}
            <p>
              {unavailable
                ? "Download status is temporarily unavailable."
                : "A packaged studio release has yet to be published."}
            </p>
          </>
        )}
        <div className="studio-actions" style={{ gap: "0.75rem 1.25rem", alignItems: "center" }}>
          <a href={STUDIO.repository + "/tree/main/products/" + slug}>
            Source and build instructions ↗
          </a>
          {product.learnHref && (
            <Link href={product.learnHref}>Interactive DSP Field Guide →</Link>
          )}
        </div>
      </div>
    </article>
  );
}

export default async function Page() {
  let releases = [];
  let errors = new Map();
  let unavailable = false;
  try {
    ({ releases, errors } = await readCatalog());
    for (const error of errors.values()) console.error(error);
  } catch (error) {
    console.error(error);
    unavailable = true;
  }
  return (
    <main id="main">
      <div className="stage-scope">
        <div className="stage" id="stage" aria-hidden="true">
          <div className="stage__light" />
          <div className="fallback-orb" />
          <canvas id="stage-canvas" />
        </div>
        <div className="stage-content">
          <Hero />
          <section
            className="section catalog"
            id="plugins"
            aria-labelledby="plugins-title"
          >
            <div className="wrap">
              <div className="section__head">
                <h2 id="plugins-title">The plugins</h2>
              </div>
              {unavailable && (
                <p role="status">
                  GitHub release data is unavailable.{" "}
                  <a href={STUDIO.repository + "/releases"}>
                    See releases on GitHub.
                  </a>
                </p>
              )}
              <div className="catalog__grid">
                <div className="catalog__list">
                  {PRODUCTS.map((product) => (
                    <Product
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
                  data-anchor="catalog"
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
              <div className="wrap">
                <div className="section__head">
                  <h2 id="buy-title">{nameOf(BUNDLE)}</h2>
                </div>
                <p>
                  {new Intl.ListFormat("en").format(PRODUCTS.filter((p) => p.tier === "free").map((p) => p.name))}{" "}
                  are free. The other {PAID_SLUGS.length} are {formatPrice(priceOf(PAID_SLUGS[0]))} each,
                  updates included.
                </p>
                <p>
                  {nameOf(BUNDLE)} is {formatPrice(priceOf(BUNDLE))}, paid once: every paid plugin so far
                  and every one released in {EDITION}, with one installer per platform
                  where you tick the plugins you want. You keep it, and updates to every plugin in it, for
                  good.
                </p>
                <div className="studio-actions" style={{ marginTop: "1rem" }}>
                  <a
                    className="btn"
                    href={checkoutHref(BUNDLE)}
                    rel="nofollow"
                    data-track="buy"
                    data-product={storeKey(BUNDLE)}
                  >
                    Buy {nameOf(BUNDLE)} · {formatPrice(priceOf(BUNDLE))}
                  </a>
                </div>
                <p className="studio-facts">
                  Polar sells on our behalf: it takes the payment, handles sales tax and keeps your
                  downloads, so your receipt comes from Polar.
                </p>
              </div>
            </section>
          )}
          <section className="section notes" id="notes">
            <div className="wrap notes__grid">
              <div>
                <div className="section__head">
                  <h2>Release notes</h2>
                  <a
                    className="btn"
                    href={STUDIO.repository + "/releases.atom"}
                  >
                    Atom feed
                  </a>
                </div>
                {releases.length ? (
                  <ul className="notes__list">
                    {releases.map((r) => (
                      <li key={r.product}>
                        <a href={r.url}>
                          {PRODUCTS_BY_SLUG[r.product].name} {r.version}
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
              <div
                className="stage-window"
                data-anchor="notes"
                aria-hidden="true"
              />
            </div>
          </section>
        </div>
      </div>
      <section className="section install" id="install">
        <div className="wrap">
          <div className="section__head">
            <h2>Install notes</h2>
          </div>
          <div className="faq">
            <details>
              <summary>macOS</summary>
              <div className="faq__body">
                Close your host and open the signed, notarized PKG. It installs
                the Audio Unit (Audio Unit Music Effect for Livecut Redux, Pole
                Field, Prism Vein, Continuum and Bench, Audio Unit MIDI FX for
                Cutline and Ligature) and VST3 in the system Audio Plug-Ins
                folder and the standalone in Applications. All thirteen plugins
                require macOS 12 or
                later and contain universal Apple Silicon and Intel binaries.
                <p>
                  If Tract Form still shows the old publisher, quit your host.
                  In <code>~/Library/Audio/Plug-Ins</code>, check VST3 and Components for
                  older Tract Form bundles. Move those copies to a backup folder
                  outside the plug-in folders, then reopen your host and rescan.
                </p>
              </div>
            </details>
            <details>
              <summary>Windows</summary>
              <div className="faq__body">
                Close your host and run the signed x64 installer. It puts the
                VST3 in the system VST3 folder and adds the standalone to the
                Human Being Audio Start menu folder. Use Installed apps to
                uninstall.
              </div>
            </details>
            <details>
              <summary>Ubuntu</summary>
              <div className="faq__body">
                On Ubuntu 26.04 x86_64, extract the archive and copy the entire
                .vst3 directory into <code>~/.vst3/</code>. Rescan in your host.
                The standalone runs from the extracted Standalone folder.
              </div>
            </details>
            <details>
              <summary>Verify a download</summary>
              <div className="faq__body">
                Compare its SHA-256 with the value under Files and checksums.
                The GitHub release also includes SHA256SUMS and build
                provenance. Check provenance with{" "}
                <code>gh attestation verify FILE --repo {REPOSITORY_SLUG}</code>
                .
              </div>
            </details>
          </div>
        </div>
      </section>
    </main>
  );
}
