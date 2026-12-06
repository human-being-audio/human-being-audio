import Link from "next/link";
import type { CSSProperties } from "react";

import { PRODUCTS } from "../lib/catalog.ts";
import {
  BUNDLE,
  formatPrice,
  PAID_SLUGS,
  PORTAL,
  priceOf,
  sellsHere,
} from "../lib/store.ts";
import FormGlyph from "./form-glyph.tsx";
import { spell } from "./install-notes.tsx";

type HueStyle = CSSProperties & { "--hue": number };
const hueStyle = (hue: number): HueStyle => ({ "--hue": hue });

const free = PRODUCTS.filter((p) => p.tier === "free");

// A server component: the hero's words, the sculpture's grab zone and its console. The sculpture
// itself lives on the site-wide stage (app/layout.tsx), which finds this page's shots and dock.
const Hero = () => {
  const bundle = sellsHere(BUNDLE);
  return (
    <section aria-labelledby="hero-title" className="hero wrap">
      <div className="hero__copy">
        <h1 className="hero__title" id="hero-title">
          <span>Open-source plugins</span>
          <span className="thin">by</span>
          <span>Human Being Audio.</span>
        </h1>
        <p className="hero__lede">
          Bass synths, drum and kick synths, a break slicer, chord and spectral
          effects and MIDI writers, made for bass music, breaks and sound
          design. Every line of source is open, and {spell(free.length)} are
          free to download.
        </p>
        <div className="hero__actions">
          <a className="btn btn--primary" href="#plugins">
            Browse the plugins
          </a>
          {bundle ? (
            <a className="btn" href="#buy">
              Every paid plugin · {formatPrice(priceOf(BUNDLE))}
            </a>
          ) : (
            <a className="btn" href="#install">
              How installing works
            </a>
          )}
        </div>
        {bundle && (
          <p className="hero__returning">
            Already bought? <a href={PORTAL}>Get your downloads ↗</a> ·{" "}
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
          <li>
            <b>{formatPrice(priceOf(PAID_SLUGS[0]))}</b> each, or all for{" "}
            <b>{formatPrice(priceOf(BUNDLE))}</b>
          </li>
          <li>VST3 · AU · Standalone</li>
          <li>macOS · Windows · Ubuntu</li>
        </ul>
      </div>

      <div
        aria-hidden="true"
        className="hero__grab grab"
        data-elv="0.14"
        data-grab=""
        data-shot=""
        data-zoom="1.02"
      >
        <span className="grab__hint">drag to twist · tap to hit</span>
      </div>

      <aside
        aria-labelledby="dock-title"
        className="hero__dock dock"
        style={hueStyle(PRODUCTS[0].hue)}
      >
        <div className="dock__head">
          <h2 className="dock__title" id="dock-title">
            Play with the sculptures
          </h2>
          <span className="dock__meta mono" data-backend="">
            3D: loading…
          </span>
          <button
            className="btn btn--quiet"
            data-enable-scene=""
            hidden
            type="button"
          >
            Enable 3D
          </button>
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
          <span aria-hidden="true" className="vowel__axis vowel__axis--bottom">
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
    </section>
  );
};

export default Hero;
