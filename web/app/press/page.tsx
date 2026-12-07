import type { Metadata } from "next";
import Image from "next/image";
import Link from "next/link";

import markPng from "../../../design/studio/mark.png";
import { PRODUCTS, STUDIO } from "../../lib/catalog.ts";
import { spell } from "../../lib/install-notes.ts";
import { pageMeta } from "../../lib/metadata.ts";
import { pressShots } from "../../lib/press.ts";
import { SUPPORT_EMAIL } from "../../lib/store.ts";
import { pluginPath } from "../../lib/structured-data.ts";
import { markImage } from "../studio-mark.ts";

export const metadata: Metadata = {
  ...pageMeta("/press"),
  description:
    "The Human Being Audio mark, a paragraph about the studio, screenshots of each plugin, and who to write to.",
  title: "Press",
};

const free = PRODUCTS.filter((p) => p.tier === "free");
const listed = PRODUCTS.map((product) => ({
  product,
  shots: pressShots(product.slug),
})).filter(({ shots }) => shots.length > 0);

const PressPage = () => (
  <main className="page" id="main">
    <div className="wrap press">
      <div className="prose">
        <header className="page__head">
          <p className="page__eyebrow mono">Press</p>
          <h1>Press kit</h1>
          <p className="page__lede">
            The studio’s mark, what it makes, and pictures of each plugin.
          </p>
        </header>

        <section aria-labelledby="studio-title">
          <h2 id="studio-title">The studio</h2>
          <p>
            {STUDIO.publisher} makes open-source audio plugins for macOS,
            Windows and Ubuntu: bass synths, drum and kick synths, a break
            slicer, chord and spectral effects and MIDI writers, made for bass
            music, breaks and sound design. Every line of source is open, and{" "}
            {spell(free.length)} of the plugins are free to download. Like much
            modern software, they are written with AI assistance, then tested
            and maintained by people. The founder, a software engineer who used
            to produce electronic music as Human Being, explains why in{" "}
            <Link href="/about">a note on the About page</Link>.
          </p>
        </section>

        <section aria-labelledby="mark-title">
          <h2 id="mark-title">The mark</h2>
          <div className="press-mark">
            <Image
              alt={`The ${STUDIO.publisher} mark`}
              height={96}
              src={markImage}
              unoptimized
              width={96}
            />
            <ul>
              <li>
                <a href={markImage.src}>SVG</a>
              </li>
              <li>
                <a href={markPng.src}>
                  PNG, {markPng.width} × {markPng.height}
                </a>
              </li>
            </ul>
          </div>
        </section>

        <section aria-labelledby="contact-title">
          <h2 id="contact-title">Contact</h2>
          <p>
            Email <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a>.
          </p>
        </section>
      </div>

      <section aria-labelledby="shots-title" className="press-shots">
        <h2 id="shots-title">Screenshots</h2>
        <p className="muted">
          The pictures each plugin’s page shows. Every name below a picture
          opens it at full size.
        </p>
        <ul className="press-shots__grid">
          {listed.map(({ product, shots }) => {
            const [lead] = shots;
            return (
              <li data-press={product.slug} key={product.slug}>
                {lead !== undefined && (
                  <a className="press-shots__lead" href={lead.src}>
                    <Image
                      alt={lead.alt}
                      height={lead.height}
                      sizes="(max-width: 46rem) 92vw, (max-width: 72rem) 46vw, 22rem"
                      src={lead.src}
                      width={lead.width}
                    />
                  </a>
                )}
                <h3>
                  <Link href={pluginPath(product.slug)}>{product.name}</Link>
                </h3>
                <p className="muted">{product.kind}</p>
                <ul
                  aria-label={`${product.name} screenshots`}
                  className="press-shots__files mono"
                >
                  {shots.map((shot) => (
                    <li key={shot.src}>
                      <a href={shot.src}>{shot.label}</a>
                    </li>
                  ))}
                </ul>
              </li>
            );
          })}
        </ul>
      </section>
    </div>
  </main>
);

export default PressPage;
