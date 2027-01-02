import Link from "next/link";
import type { CSSProperties } from "react";

import { PRODUCTS } from "../lib/catalog.ts";
import { spell } from "../lib/install-notes.ts";
import { PAID_PRODUCTS_LISTED } from "../lib/listing.ts";
import { ALL_FORMATS } from "../lib/requirements.ts";
import {
  BUNDLE,
  bundleValue,
  checkoutHref,
  formatPrice,
  nameOf,
  PLUGIN_PRICE,
  PORTAL,
  priceOf,
  sellsHere,
  storeKey,
} from "../lib/store.ts";
import type { Sales } from "../lib/store.ts";
import { pluginPath } from "../lib/structured-data.ts";
import FaqLink from "./faq-link.tsx";
import FormGlyph from "./form-glyph.tsx";
import HeroCaptionLink from "./hero-caption-link.tsx";
import { gestureHint } from "./sculpture/gestures.ts";

type HueStyle = CSSProperties & { "--hue": number };
const hueStyle = (hue: number): HueStyle => ({ "--hue": hue });

const free = PRODUCTS.filter((p) => p.tier === "free");

// A server component: the hero's words, the sculpture's showcase stage and its collapsible console.
// The sculpture itself lives on the site-wide stage (app/layout.tsx), which finds this page's shots,
// cycles forms in the hero and binds the expandable console.
const Hero = ({ sales }: { sales: Sales }) => {
  const bundle = sellsHere(BUNDLE, sales);
  const [firstProduct] = PRODUCTS;
  return (
    <section aria-labelledby="hero-title" className="hero wrap">
      <div className="hero__copy">
        <h1 className="hero__title" id="hero-title">
          <span>Creative plugins</span> <span className="thin">by</span>{" "}
          <span>Human Being Audio.</span>
        </h1>
        {PAID_PRODUCTS_LISTED ? (
          <p className="hero__lede">
            Bass synths, drum and kick synths, a drum machine, a break slicer,
            and chord and spectral effects, made for bass music, breaks and
            sound design. Every line of source is public, and{" "}
            {spell(free.length)} are free to download.
          </p>
        ) : (
          <p className="hero__lede">
            A break slicer, a kick synth, a filter, a tape echo and a MIDI
            composer, made for bass music, breaks and sound design. Every line
            of source is public, and all {spell(free.length)} are free to
            download.
          </p>
        )}
        <div className="hero__actions">
          {bundle ? (
            <>
              <a
                className="btn btn--primary btn--bundle"
                data-product={storeKey(BUNDLE)}
                data-track="buy"
                href={checkoutHref(BUNDLE)}
                rel="nofollow"
              >
                Buy {nameOf(BUNDLE)} · {formatPrice(priceOf(BUNDLE))}
              </a>
              <a className="btn" href="#plugins">
                Browse the plugins
              </a>
            </>
          ) : (
            <>
              <a className="btn btn--primary" href="#plugins">
                Browse the plugins
              </a>
              <a className="btn" href="#install">
                How installing works
              </a>
            </>
          )}
        </div>
        {bundle && (
          <p className="hero__returning">
            <a href="#buy">{bundleValue()}</a> · <FaqLink /> · Already bought?{" "}
            <a href={PORTAL}>Get your downloads ↗</a> ·{" "}
            <Link href="/support#downloads">How</Link>
          </p>
        )}
        {/* oxlint-disable-next-line jsx-a11y/no-redundant-roles -- globals.css resets list-style via [role="list"] for Safari VoiceOver */}
        <ul className="hero__facts" role="list">
          <li>
            <b>{PRODUCTS.length}</b> plugins
          </li>
          <li>
            <b>{free.length}</b> free
          </li>
          {PAID_PRODUCTS_LISTED && (
            <li>
              <b>{formatPrice(PLUGIN_PRICE)}</b> each, or all for{" "}
              <b>{formatPrice(priceOf(BUNDLE))}</b>
            </li>
          )}
          <li>
            {ALL_FORMATS.map((format) =>
              format === "AAX" ? "AAX (Pro Tools)" : format
            ).join(" · ")}
          </li>
          <li>macOS · Windows · Ubuntu</li>
        </ul>
      </div>

      <div
        className="hero__grab grab"
        data-elv="0.12"
        data-grab=""
        data-shot=""
        data-zoom="0.92"
      >
        <div className="grab__bar">
          <span aria-hidden="true" className="grab__hint" data-grab-hint="">
            {gestureHint(firstProduct.form)}
          </span>
          <button
            className="btn btn--quiet grab__enable"
            data-enable-scene=""
            hidden
            type="button"
          >
            Enable 3D
          </button>
          <button
            aria-controls="sculpture-dock"
            aria-expanded="false"
            className="grab__toggle"
            data-dock-toggle=""
            type="button"
          >
            <svg
              aria-hidden="true"
              className="grab__toggle-icon"
              fill="none"
              height="14"
              stroke="currentColor"
              strokeLinecap="round"
              strokeWidth="1.5"
              viewBox="0 0 16 16"
              width="14"
            >
              <path d="M2 4h12M2 8h12M2 12h12" />
              <circle cx="5.5" cy="4" fill="var(--paper)" r="1.75" />
              <circle cx="10.5" cy="8" fill="var(--paper)" r="1.75" />
              <circle cx="7" cy="12" fill="var(--paper)" r="1.75" />
            </svg>
            <span data-dock-toggle-label="">Play with sculpture</span>
            <svg
              aria-hidden="true"
              className="grab__chevron"
              fill="none"
              height="12"
              stroke="currentColor"
              strokeLinecap="round"
              strokeLinejoin="round"
              strokeWidth="1.6"
              viewBox="0 0 12 12"
              width="12"
            >
              <path d="M2.5 4.25 6 7.75l3.5-3.5" />
            </svg>
          </button>
        </div>

        <div className="grab__caption" data-hero-caption="">
          <HeroCaptionLink
            initialHref={pluginPath(firstProduct.slug)}
            initialKind={firstProduct.kind}
            initialName={firstProduct.name}
          />
          <button
            aria-label="Next sculpture"
            className="grab__next"
            data-hero-next=""
            type="button"
          >
            <svg
              aria-hidden="true"
              fill="none"
              height="14"
              stroke="currentColor"
              strokeLinecap="round"
              strokeLinejoin="round"
              strokeWidth="1.6"
              viewBox="0 0 16 16"
              width="14"
            >
              <path d="M3.5 8h9m-3.5-3.5L12.5 8 9 11.5" />
            </svg>
          </button>
          <span
            aria-hidden="true"
            className="grab__progress"
            data-hero-progress=""
          />
        </div>
      </div>

      <div
        className="hero__dock-shell"
        data-dock-shell=""
        data-open="false"
        id="sculpture-dock"
      >
        <div className="hero__dock-inner">
          <aside
            aria-labelledby="dock-title"
            className="hero__dock dock"
            style={hueStyle(firstProduct.hue)}
          >
            <div className="dock__head">
              <p className="dock__title" id="dock-title">
                Sculpture controls
              </p>
              <span className="dock__head-actions">
                <span className="dock__meta mono" data-backend="">
                  3D: loading…
                </span>
                <button
                  aria-label="Close sculpture controls"
                  className="btn btn--quiet dock__close"
                  data-dock-close=""
                  type="button"
                >
                  Close
                </button>
              </span>
            </div>

            <fieldset className="forms" id="form-picker">
              <legend>Plugin sculpture</legend>
              {PRODUCTS.map((product, index) => (
                <label
                  className="chip"
                  key={product.slug}
                  style={hueStyle(product.hue)}
                >
                  <input
                    defaultChecked={index === 0}
                    name="sculpture"
                    type="radio"
                    value={product.slug}
                  />
                  <FormGlyph form={product.form} />
                  {product.name}
                </label>
              ))}
            </fieldset>

            <div className="vowel">
              <span aria-hidden="true" className="vowel__axis vowel__axis--x">
                <span>front</span>
                <span>back</span>
              </span>
              <span aria-hidden="true" className="vowel__axis vowel__axis--top">
                close
              </span>
              <span
                aria-hidden="true"
                className="vowel__axis vowel__axis--bottom"
              >
                open
              </span>
              <div aria-hidden="true" className="vowel__pad" data-vowel-pad="">
                <svg
                  className="vowel__art"
                  preserveAspectRatio="none"
                  viewBox="0 0 100 100"
                >
                  <polyline className="vowel__arc" data-arc="" points="" />
                  <path className="vowel__comb" d="" data-comb="" />
                  <path className="vowel__fill" d="" data-env-fill="" />
                  <path className="vowel__line" d="" data-env-line="" />
                </svg>
                <span className="vowel__puck" />
              </div>
              <input
                aria-label="Vowel height, close to open"
                className="vowel__y"
                data-macro="open"
                defaultValue="80"
                id="m-open"
                max="100"
                min="0"
                type="range"
              />
              <input
                aria-label="Vowel position, front to back"
                className="vowel__x"
                data-macro="formant"
                defaultValue="60"
                id="m-formant"
                max="100"
                min="0"
                type="range"
              />
              <p className="vowel__read">
                <output
                  className="vowel__ipa"
                  data-readout="vowel"
                  htmlFor="m-formant m-open"
                >
                  /a/
                </output>
                <span className="mono" data-readout="hz" />
              </p>
            </div>

            <div className="dock__side">
              <div className="dock__pair">
                <div className="macro">
                  <div className="macro__top">
                    <label htmlFor="m-slice">Slice</label>
                    <output data-readout="slice" htmlFor="m-slice">
                      32nds
                    </output>
                  </div>
                  <div aria-hidden="true" className="ruler" />
                  <input
                    data-macro="slice"
                    defaultValue="50"
                    id="m-slice"
                    max="100"
                    min="0"
                    type="range"
                  />
                </div>
                <div className="macro">
                  <div className="macro__top">
                    <label htmlFor="m-chaos">
                      <span className="glitch">Chaos</span>
                    </label>
                    <output data-readout="chaos" htmlFor="m-chaos">
                      15%
                    </output>
                  </div>
                  <svg
                    aria-hidden="true"
                    className="noise"
                    preserveAspectRatio="none"
                    viewBox="0 0 120 16"
                  >
                    <path d="" data-noise="" />
                  </svg>
                  <input
                    data-macro="chaos"
                    defaultValue="15"
                    id="m-chaos"
                    max="100"
                    min="0"
                    type="range"
                  />
                </div>
              </div>
              <div className="dock__row">
                <p className="dock__note">
                  A silent, interactive sculpture for each plugin.
                </p>
                <span>
                  <button className="btn btn--quiet" data-hit="" type="button">
                    Hit it
                  </button>
                  <button
                    aria-pressed="false"
                    className="btn btn--quiet"
                    data-freeze=""
                    type="button"
                  >
                    Freeze
                  </button>
                </span>
              </div>
            </div>
          </aside>
        </div>
      </div>
    </section>
  );
};

export default Hero;
