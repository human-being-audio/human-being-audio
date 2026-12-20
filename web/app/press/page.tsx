import type { Metadata } from "next";
import Image from "next/image";
import Link from "next/link";

import markPng from "../../../design/studio/mark.png";
import { PRODUCTS, STUDIO } from "../../lib/catalog.ts";
import type { Product } from "../../lib/catalog.ts";
import { changelogPath } from "../../lib/changelog.ts";
import { formatDate } from "../../lib/legal.ts";
import { manualPath } from "../../lib/manuals.ts";
import { PRODUCT_MEDIA } from "../../lib/media.ts";
import { pageMeta, priceTag } from "../../lib/metadata.ts";
import {
  audioDemos,
  factsAsOf,
  formatsLine,
  FOUNDER,
  FTC_ENDORSEMENT_GUIDES,
  FTC_INFLUENCERS,
  pngPath,
  pressShots,
  studioDescription,
} from "../../lib/press.ts";
import type { ProductRelease } from "../../lib/releases.ts";
import { SUPPORT_EMAIL } from "../../lib/store.ts";
import { pluginPath } from "../../lib/structured-data.ts";
import { readReleasesForPage } from "../../server/releases.ts";
import { run } from "../../server/runtime.ts";
import { markImage } from "../studio-mark.ts";

export const metadata: Metadata = {
  ...pageMeta("/press"),
  description:
    "Facts about Human Being Audio and each of its plugins, with the mark, PNG screenshots, demos, review copies and who to write to.",
  title: "Press",
};

// Release dates come from the release feed, so the kit refreshes with it.
export const revalidate = 3600;

const DateText = ({ date }: { date: string }) => (
  <time dateTime={date}>{formatDate(date)}</time>
);

interface PluginEntryProps {
  product: Product;
  release: ProductRelease | undefined;
}

const PluginEntry = ({ product, release }: PluginEntryProps) => {
  const { name, slug } = product;
  const shots = pressShots(slug);
  const [lead] = shots;
  const video = PRODUCT_MEDIA[slug]?.video;
  const mp4 = video?.sources.find(({ type }) => type.startsWith("video/mp4"));
  const audio = audioDemos(slug);
  return (
    <li data-press={slug}>
      {lead !== undefined && (
        <a
          className="press-shots__lead"
          href={pngPath(slug, lead)}
          rel="nofollow"
        >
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
        <Link href={pluginPath(slug)}>{name}</Link>
      </h3>
      <p className="muted">{product.kind}</p>
      <p>{product.tagline}</p>
      <dl className="facts">
        <div>
          <dt>Price</dt>
          <dd>{priceTag(product)}</dd>
        </div>
        {release !== undefined && (
          <div>
            <dt>Version</dt>
            <dd>
              {release.version}, <DateText date={release.date} />
            </dd>
          </div>
        )}
        {release !== undefined && release.firstDate.length > 0 && (
          <div>
            <dt>First released</dt>
            <dd>
              <DateText date={release.firstDate} />
            </dd>
          </div>
        )}
      </dl>
      <ul aria-label={`${name} links`} className="press-shots__files mono">
        <li>
          <Link href={manualPath(slug)}>Manual</Link>
        </li>
        <li>
          <Link href={changelogPath(slug)}>Changelog</Link>
        </li>
        {mp4 !== undefined && video !== undefined && (
          <li>
            <a href={mp4.src}>Video, MP4, {video.seconds} s</a>
          </li>
        )}
        <li>
          <a href={`${STUDIO.repository}/tree/main/products/${slug}`}>
            Source ↗
          </a>
        </li>
      </ul>
      <dl className="facts press-shots__media">
        {audio.length > 0 && (
          <div>
            <dt>Audio, MP3</dt>
            <dd>
              <ul className="press-shots__files mono">
                {audio.map((clip) => (
                  <li key={clip.src}>
                    <a href={clip.src}>{clip.title}</a>
                  </li>
                ))}
              </ul>
            </dd>
          </div>
        )}
        <div>
          <dt>Screenshots, PNG</dt>
          <dd>
            <ul className="press-shots__files mono">
              {shots.map((shot) => (
                <li key={shot.src}>
                  <a href={pngPath(slug, shot)} rel="nofollow">
                    {shot.label}
                  </a>
                </li>
              ))}
            </ul>
          </dd>
        </div>
      </dl>
    </li>
  );
};

const PressPage = async () => {
  const { releases } = await run(readReleasesForPage);
  const asOf = factsAsOf(releases);
  const [first, ...rest] = studioDescription();
  return (
    <main className="page" id="main">
      <div className="wrap press">
        <div className="prose">
          <header className="page__head">
            <p className="page__eyebrow mono">Press</p>
            <h1>Press kit</h1>
            {asOf !== undefined && (
              <p className="page__lede">
                The facts here are as of the newest release,{" "}
                <DateText date={asOf} />.
              </p>
            )}
          </header>

          <section aria-labelledby="studio-title">
            <h2 id="studio-title">The studio</h2>
            <p>
              {first} {rest.join(" ")} The founder’s{" "}
              <Link href="/about">note on the About page</Link> says why, and{" "}
              <Link href="/how-we-build">How we build</Link> shows what every
              release is tested with.
            </p>
          </section>

          <section aria-labelledby="contact-title">
            <h2 id="contact-title">Contact</h2>
            <p>
              Write to {FOUNDER}, the founder, at{" "}
              <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a>. The
              source is on <a href={STUDIO.repository}>GitHub ↗</a>, and bugs
              can be reported there as{" "}
              <a href={`${STUDIO.repository}/issues`}>issues ↗</a>.
            </p>
          </section>

          <section aria-labelledby="review-title" id="review-copies">
            <h2 id="review-title">Review copies</h2>
            <p>
              Reviewing a plugin? Email{" "}
              <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a> with a
              link to your channel or publication, and we’ll send you a free
              copy of the plugin you’re reviewing. Under the US FTC’s{" "}
              <a href={FTC_ENDORSEMENT_GUIDES}>Endorsement Guides ↗</a>, a free
              copy is a connection to disclose: say that you got it free in the
              video itself, not only in its description or a link (
              <a href={FTC_INFLUENCERS}>Disclosures 101 ↗</a>).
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
        </div>

        <section aria-labelledby="shots-title" className="press-shots">
          <h2 id="shots-title">The plugins</h2>
          <p className="muted">Every plugin: {formatsLine()}.</p>
          <ul className="press-shots__grid">
            {PRODUCTS.map((product) => (
              <PluginEntry
                key={product.slug}
                product={product}
                release={releases.find(
                  (release) => release.product === product.slug
                )}
              />
            ))}
          </ul>
        </section>
      </div>
    </main>
  );
};

export default PressPage;
