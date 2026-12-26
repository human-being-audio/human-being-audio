import type { Metadata } from "next";
import Image from "next/image";
import Link from "next/link";
import { notFound } from "next/navigation";
import type { CSSProperties } from "react";

import { LISTED_COURSE } from "../../../lib/blind-corner.ts";
import { PRODUCTS_BY_SLUG, STUDIO } from "../../../lib/catalog.ts";
import { LISTED_LESSONS } from "../../../lib/lessons.ts";
import { manualPath } from "../../../lib/manuals.ts";
import { PRODUCT_MEDIA } from "../../../lib/media.ts";
import { lessonCard, pageMeta } from "../../../lib/metadata.ts";
import { practice } from "../../../lib/practice.ts";
import {
  linkQuote,
  readPoleFieldExcerpts,
} from "../../../lib/source-quotes-fs.ts";
import {
  breadcrumbTrailJsonLd,
  FIELD_GUIDE_UPLOAD_DATE,
  lessonJsonLd,
  lessonPath,
  pluginPath,
  videoJsonLd,
} from "../../../lib/structured-data.ts";
import { sourceRevision } from "../../../server/config.ts";
import { run } from "../../../server/runtime.ts";
import JsonLd from "../../json-ld.tsx";
import { Film, Loop } from "../player.tsx";
import PoleFieldGuide from "../pole-field/lazy-guide.tsx";

import "../learn.css";

export const generateStaticParams = () =>
  LISTED_LESSONS.map(({ slug }) => ({ slug }));
export const dynamicParams = false;

interface PageProps {
  params: Promise<{ slug: string }>;
}
const read = async ({ params }: PageProps) => {
  const { slug } = await params;
  return LISTED_LESSONS.find((ch) => ch.slug === slug) ?? notFound();
};
export const generateMetadata = async (props: PageProps): Promise<Metadata> => {
  const { seoDescription, slug, title } = await read(props);
  const product = PRODUCTS_BY_SLUG[slug];
  return {
    ...pageMeta(lessonPath(slug), lessonCard(product, title), {
      publishedTime: FIELD_GUIDE_UPLOAD_DATE,
      type: "article",
    }),
    title: `${title} · ${product.name}`,
    description: seoDescription,
  };
};
const Page = async (props: PageProps) => {
  const guide = await read(props);
  const { slug, title, topic } = guide;
  const { name, hue } = PRODUCTS_BY_SLUG[slug];
  const image = PRODUCT_MEDIA[slug]?.gallery?.[guide.screenshot];
  if (!image) {
    throw new Error(`Select an editor view for ${slug}`);
  }
  const study = practice[slug];
  const n = LISTED_LESSONS.indexOf(guide);
  const next = LISTED_LESSONS.at(n + 1);
  const style: CSSProperties & { "--hue": number } = { "--hue": hue };
  const revision = await run(sourceRevision);
  const source = linkQuote(STUDIO.repository, revision, {
    file: `products/${slug}/engine/src/engine.cpp`,
    lines: guide.code,
  });
  return (
    <main className="wrap guides lesson" id="main" style={style}>
      <JsonLd
        data={[
          videoJsonLd({
            contentUrl: `/learn/${slug}/film.mp4`,
            description: guide.intro,
            durationSeconds: 39,
            name: `${title} · ${name}`,
            pageUrl: lessonPath(slug),
            thumbnailUrl: `/learn/${slug}/poster.webp`,
            uploadDate: FIELD_GUIDE_UPLOAD_DATE,
          }),
          breadcrumbTrailJsonLd([
            { name: "Home", path: "/" },
            { name: "Field Guides", path: "/learn" },
            { name: title, path: lessonPath(slug) },
          ]),
          lessonJsonLd({
            aboutSlugs: [slug],
            description: guide.intro,
            educationalLevel: "Beginner to Intermediate",
            name: `${title} · ${name}`,
            path: lessonPath(slug),
            teaches: topic,
          }),
        ]}
      />
      <header className="guide-opening">
        <div>
          <p className="label">
            <Link href="/learn">All guides</Link>　/　0{n + 1}　{name}
          </p>
          <h1>{title}</h1>
          <p>{guide.intro}</p>
          <a className="guide-jump" href="#practice">
            <span className="label">Studio challenge</span>
            <span>{study.title} ↓</span>
          </a>
        </div>
        <Film key={slug} slug={slug} title={title} visual={guide.visual} />
      </header>
      <nav aria-label="In this chapter" className="guide-nav">
        <a href="#listen">
          <span>01</span> The technique
        </a>
        <a href="#studio">
          <span>02</span> In a track
        </a>
        <a href="#code">
          <span>03</span> The code
        </a>
      </nav>
      <section id="listen" className="guide-part">
        <div>
          <p className="label">01　The technique</p>
          <h2>{topic}</h2>
          <p>{guide.listen}</p>
          <p className="muted">
            Switch takes as the four bars repeat. Turn on{" "}
            <strong>In the mix</strong> to add {guide.backing}.
          </p>
        </div>
        <div>
          <Loop
            key={slug}
            slug={slug}
            takes={guide.takes}
            clues={guide.clues}
            mixCue={guide.mixCue}
          />
          <details className="guide-answer">
            <summary>{guide.question}</summary>
            <p>{guide.answer}</p>
          </details>
        </div>
      </section>
      <section id="studio" className="guide-part">
        <div>
          <p className="label">02　In a track · {name}</p>
          <h2>{guide.studio}</h2>
          <ol>
            {guide.steps.map((step) => (
              <li key={step}>{step}</li>
            ))}
          </ol>
          <div className="guide-download">
            <a
              href={`/learn/${slug}/audio/backing.flac`}
              download={`hba-${slug}-backing.flac`}
            >
              Download the backing track ↓
            </a>
            <p className="muted">FLAC · 4 bars · 171.43 BPM</p>
          </div>
        </div>
        <div>
          <figure>
            <a
              href={image.src}
              aria-label={`Open the full-size ${name} editor image`}
            >
              <Image
                src={image.src}
                alt={image.alt}
                width={image.width}
                height={image.height}
                sizes="(max-width: 54rem) 92vw, 44vw"
              />
            </a>
            <figcaption className="mono">
              Starting preset · {image.label} · Open full size ↗
            </figcaption>
          </figure>
          <p className="guide-tip">{guide.catch}</p>
          <details className="guide-answer">
            <summary>Inside the recording</summary>
            <p>{guide.setup}</p>
          </details>
        </div>
      </section>
      <section id="practice" className="guide-part">
        <div>
          <p className="label">Studio challenge · Intermediate</p>
          <h2>{study.title}</h2>
          <p>{study.brief}</p>
          <p className="muted">
            Switch takes while the loop plays. Leave your pick selected and
            reveal the settings.
          </p>
        </div>
        <Loop key={slug} slug={slug} practice={study} />
        <div className="practice-tools">
          <details className="guide-answer">
            <summary>Rebuild it in your session</summary>
            <ol>
              {study.moves.map((move) => (
                <li key={move}>{move}</li>
              ))}
            </ol>
          </details>
          <div className="guide-download">
            <a href={`/learn/${slug}/part.mid`} download={`hba-${slug}.mid`}>
              Download MIDI ↓
            </a>
            <p className="muted">{study.midi} · 4 bars · 171.43 BPM</p>
            <p className="muted">
              Line up the MIDI and the{" "}
              <a
                href={`/learn/${slug}/audio/backing.flac`}
                download={`hba-${slug}-backing.flac`}
              >
                backing track
              </a>{" "}
              at bar one.
            </p>
          </div>
          <Link
            className="practice-manual"
            href={`${manualPath(slug)}#${study.manual}`}
          >
            {name} manual · {study.controls} →
          </Link>
        </div>
      </section>
      <section id="code" className="guide-part">
        <div>
          <p className="label">03　The code</p>
          <h2>One line inside {name}</h2>
          <p>{guide.translation}</p>
          <details className="guide-source">
            <summary>Read the line</summary>
            <pre>
              <code>{guide.code}</code>
            </pre>
            <a href={source.href}>See it in engine.cpp on GitHub ↗</a>
          </details>
          <details className="guide-source guide-trace">
            <summary>Trace the studio challenge through the code</summary>
            <p>{study.trace}</p>
            <h3>Test the idea</h3>
            <p>{study.challenge}</p>
            {study.sources.map(([file, fragment, label]) => (
              <a
                key={file}
                href={
                  linkQuote(STUDIO.repository, revision, { file, fragment })
                    .href
                }
              >
                {label} ↗
              </a>
            ))}
          </details>
        </div>
        <div className="guide-check">
          <h3>Ask a coding agent</h3>
          <p>{guide.prompt}</p>
          <h3>Check the answer</h3>
          <p>{guide.verify}</p>
        </div>
      </section>
      {slug === "pole-field" && (
        <section className="guide-more">
          <p className="label">Optional · Dig deeper</p>
          <h2>Five filter experiments</h2>
          <p>
            Try these simplified browser models one at a time. The four-bar
            examples above come from the plug-in itself.
          </p>
          <PoleFieldGuide
            excerpts={readPoleFieldExcerpts(STUDIO.repository, revision)}
          />
        </section>
      )}
      <footer className="guide-end">
        <div>
          <Link href={`${pluginPath(slug)}#offer`} className="btn">
            Get {name}
          </Link>
          <Link href={manualPath(slug)}>{name} manual</Link>
        </div>
        {next !== undefined && (
          <Link href={lessonPath(next.slug)}>Next · {next.title} →</Link>
        )}
        {next === undefined && LISTED_COURSE.length > 0 && (
          <Link href="/learn/blind-corner/drums">
            Next · Build a drum and bass track →
          </Link>
        )}
        {next === undefined && LISTED_COURSE.length === 0 && (
          <Link href="/learn">All guides →</Link>
        )}
      </footer>
    </main>
  );
};
export default Page;
