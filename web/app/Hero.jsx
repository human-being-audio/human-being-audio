import Link from "next/link";
import { PRODUCTS } from "../lib/catalog.mjs";
import { BUNDLE, PAID_SLUGS, PORTAL, formatPrice, priceOf, sellsHere } from "../lib/store.mjs";
import FormGlyph from "./FormGlyph";
import { spell } from "./InstallNotes";

const free = PRODUCTS.filter((p) => p.tier === "free");

// A server component: the hero's words, the sculpture's grab zone and its console. The sculpture
// itself lives on the site-wide stage (app/layout.tsx), which finds this page's shots and dock.
export default function Hero() {
  const bundle = sellsHere(BUNDLE);
  return (
    <section className="hero wrap" aria-labelledby="hero-title">
      <div className="hero__copy">
        <h1 className="hero__title" id="hero-title">
          <span>Open-source plugins</span>{" "}
          <span className="thin">by</span>{" "}
          <span>Human Being Audio.</span>
        </h1>
        <p className="hero__lede">
          Bass synths, drum and kick synths, a break slicer, chord and spectral effects and MIDI
          writers, made for bass music, breaks and sound design. Every line of source is open, and{" "}
          {spell(free.length)} are free to download.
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
        <ul className="hero__facts" role="list">
          <li>
            <b>{PRODUCTS.length}</b> plugins
          </li>
          <li>
            <b>{free.length}</b> free
          </li>
          <li>
            <b>{formatPrice(priceOf(PAID_SLUGS[0]))}</b> each, or all for <b>{formatPrice(priceOf(BUNDLE))}</b>
          </li>
          <li>VST3 · AU · Standalone</li>
          <li>macOS · Windows · Ubuntu</li>
        </ul>
      </div>

      <div
        className="hero__grab grab"
        data-grab=""
        data-shot=""
        data-zoom="1.02"
        data-elv="0.14"
        aria-hidden="true"
      >
        <span className="grab__hint">drag to twist · tap to hit</span>
      </div>

      <aside className="hero__dock dock" aria-labelledby="dock-title" style={{ "--hue": PRODUCTS[0].hue }}>
        <div className="dock__head">
          <h2 className="dock__title" id="dock-title">
            Play with the sculptures
          </h2>
          <span className="dock__meta mono" data-backend="">
            3D: loading…
          </span>
          <button type="button" className="btn btn--quiet" data-enable-scene="" hidden>
            Enable 3D
          </button>
        </div>

        <fieldset className="forms" id="form-picker">
          <legend>Plugin sculpture</legend>
          {PRODUCTS.map((product, index) => (
            <label className="chip" key={product.slug} style={{ "--hue": product.hue }}>
              <input type="radio" name="sculpture" value={product.slug} defaultChecked={index === 0} />
              <FormGlyph form={product.form} />
              {product.name}
            </label>
          ))}
        </fieldset>

        <div className="vowel">
          <span className="vowel__axis vowel__axis--x" aria-hidden="true">
            <span>front</span>
            <span>back</span>
          </span>
          <span className="vowel__axis vowel__axis--top" aria-hidden="true">
            close
          </span>
          <span className="vowel__axis vowel__axis--bottom" aria-hidden="true">
            open
          </span>
          <div className="vowel__pad" data-vowel-pad="" aria-hidden="true">
            <svg className="vowel__art" viewBox="0 0 100 100" preserveAspectRatio="none">
              <polyline className="vowel__arc" data-arc="" points="" />
              <path className="vowel__comb" data-comb="" d="" />
              <path className="vowel__fill" data-env-fill="" d="" />
              <path className="vowel__line" data-env-line="" d="" />
            </svg>
            <span className="vowel__puck"></span>
          </div>
          <input
            className="vowel__y"
            id="m-open"
            type="range"
            min="0"
            max="100"
            defaultValue="80"
            data-macro="open"
            aria-label="Vowel height, close to open"
          />
          <input
            className="vowel__x"
            id="m-formant"
            type="range"
            min="0"
            max="100"
            defaultValue="60"
            data-macro="formant"
            aria-label="Vowel position, front to back"
          />
          <p className="vowel__read">
            <output className="vowel__ipa" data-readout="vowel" htmlFor="m-formant m-open">
              /a/
            </output>
            <span className="mono" data-readout="hz"></span>
          </p>
        </div>

        <div className="dock__side">
          <div className="dock__pair">
            <div className="macro">
              <div className="macro__top">
                <label htmlFor="m-slice">Slice</label>
                <output htmlFor="m-slice" data-readout="slice">
                  32nds
                </output>
              </div>
              <div className="ruler" aria-hidden="true"></div>
              <input id="m-slice" type="range" min="0" max="100" defaultValue="50" data-macro="slice" />
            </div>
            <div className="macro">
              <div className="macro__top">
                <label htmlFor="m-chaos">
                  <span className="glitch">Chaos</span>
                </label>
                <output htmlFor="m-chaos" data-readout="chaos">
                  15%
                </output>
              </div>
              <svg className="noise" viewBox="0 0 120 16" preserveAspectRatio="none" aria-hidden="true">
                <path data-noise="" d="" />
              </svg>
              <input id="m-chaos" type="range" min="0" max="100" defaultValue="15" data-macro="chaos" />
            </div>
          </div>
          <div className="dock__row">
            <p className="dock__note">A silent, interactive sculpture for each plugin.</p>
            <span>
              <button className="btn btn--quiet" type="button" data-hit="">
                Hit it
              </button>
              <button className="btn btn--quiet" type="button" data-freeze="" aria-pressed="false">
                Freeze
              </button>
            </span>
          </div>
        </div>
      </aside>
    </section>
  );
}
