import type { Metadata } from "next";
import Link from "next/link";
import { notFound } from "next/navigation";
import type { CSSProperties } from "react";

import { course, LISTED_COURSE } from "../../../../lib/blind-corner.ts";
import { PRODUCTS_BY_SLUG, STUDIO } from "../../../../lib/catalog.ts";
import { manualPath } from "../../../../lib/manuals.ts";
import { courseCard, pageMeta } from "../../../../lib/metadata.ts";
import { linkQuote } from "../../../../lib/source-quotes-fs.ts";
import {
  breadcrumbTrailJsonLd,
  FIELD_GUIDE_UPLOAD_DATE,
  lessonJsonLd,
  videoJsonLd,
} from "../../../../lib/structured-data.ts";
import { sourceRevision } from "../../../../server/config.ts";
import { run } from "../../../../server/runtime.ts";
import JsonLd from "../../../json-ld.tsx";
import { Film } from "../../player.tsx";
import { Comparison, Rack, Transport } from "../studio.tsx";

import "../../learn.css";
import "../track.css";

export const dynamicParams = false;
export const generateStaticParams = () =>
  LISTED_COURSE.map(({ slug }) => ({ part: slug }));
interface Props {
  params: Promise<{ part: string }>;
}
const read = async ({ params }: Props) => {
  const { part } = await params;
  return LISTED_COURSE.find((item) => item.slug === part) ?? notFound();
};
export const generateMetadata = async (props: Props): Promise<Metadata> => {
  const chapter = await read(props);
  return {
    ...pageMeta(`/learn/blind-corner/${chapter.slug}`, courseCard(chapter), {
      publishedTime: FIELD_GUIDE_UPLOAD_DATE,
      type: "article",
    }),
    title: `${chapter.title} · Blind Corner`,
    description: chapter.seoDescription,
  };
};

const Page = async (props: Props) => {
  const chapter = await read(props);
  const {
    id,
    title,
    intro,
    visual,
    topic,
    products,
    question,
    clue,
    steps,
    challenge,
    source,
    meaning,
    spec,
    reference,
    finding,
    options,
    pair,
  } = chapter;
  const index = course.indexOf(chapter);
  const next = course.at(index + 1);
  const [file, fragment] = source;
  const { href } = linkQuote(STUDIO.repository, await run(sourceRevision), {
    file,
    fragment,
  });
  const style: CSSProperties & { "--hue": number } = {
    "--hue": PRODUCTS_BY_SLUG[products[0]].hue,
  };
  return (
    <main id="main" className="wrap guides lesson bc-lesson" style={style}>
      <JsonLd
        data={[
          videoJsonLd({
            contentUrl: `/learn/blind-corner/${id}/film.mp4`,
            description: intro,
            durationSeconds: 56,
            name: `${title} · Blind Corner`,
            pageUrl: `/learn/blind-corner/${chapter.slug}`,
            thumbnailUrl: `/learn/blind-corner/${id}/poster.webp`,
            uploadDate: FIELD_GUIDE_UPLOAD_DATE,
          }),
          breadcrumbTrailJsonLd([
            { name: "Home", path: "/" },
            { name: "Field Guides", path: "/learn" },
            { name: title, path: `/learn/blind-corner/${chapter.slug}` },
          ]),
          lessonJsonLd({
            aboutSlugs: products,
            description: intro,
            educationalLevel: "Advanced",
            isPartOfCourse: true,
            name: `${title} · Blind Corner`,
            path: `/learn/blind-corner/${chapter.slug}`,
            teaches: topic,
          }),
        ]}
      />
      <header className="guide-opening">
        <div>
          <p className="label">
            <Link href="/learn#blind-corner">Blind Corner</Link>　/　{id} ·{" "}
            {topic}
          </p>
          <h1>{title}</h1>
          <p>{intro}</p>
          <a href="#comparison" className="guide-jump">
            <span className="label">Five rounds · Level matched</span>
            <span>Test your ears ↓</span>
          </a>
        </div>
        <Film
          key={id}
          slug={`blind-corner/${id}`}
          title={title}
          visual={visual}
          duration="0:56"
        />
      </header>
      <nav className="guide-nav" aria-label="In this chapter">
        <a href="#comparison">Blind test</a>
        <a href="#studio">In Live</a>
        <a href="#rack">Stems</a>
        <a href="#code">Code</a>
      </nav>
      <section className="guide-part" id="comparison">
        <div>
          <p className="label">
            01　The technique · Bars {id === "08" ? "85–92" : "33–40"}
          </p>
          <h2>{question}</h2>
          <p>{clue}</p>
          <p className="muted">
            Switch takes while the loop runs.{" "}
            {id !== "08" && "Use Isolate to practise on the part alone. "}The
            blind test uses the full mix at −16 LUFS.
          </p>
          <details className="bc-answer">
            <summary>What changed across the takes?</summary>
            <p>{finding}</p>
          </details>
        </div>
        <Comparison key={id} chapter={{ options, pair, id }} />
      </section>
      <section className="guide-part" id="studio">
        <div>
          <p className="label">02　In the session</p>
          <h2>Build it in Live</h2>
          <p className="mono">171.43 BPM　/　F minor　/　4⁄4</p>
          <p>
            Start empty or open the editable arrangement. The Set uses Live 12
            Standard or Suite, EQ Eight and the VST3 versions of Kick Stencil,
            Strike Body, Tract Form, Subprint, HBA-2X9, Sendust, Lumenverb and
            Peak Mantle.
          </p>
          <div className="guide-download">
            <a href="/learn/blind-corner/session.zip" download>
              Download Live Set + nine MIDI parts ↓
            </a>
            <p className="muted">
              Unzip before opening. The finished recording adds printed drum
              shaping, reversed echoes and transitions. Use the stems below to
              hear those edits.
            </p>
          </div>
          <div className="bc-manuals">
            <p className="label">At the desk</p>
            {products.map((product) => (
              <Link key={product} href={manualPath(product)}>
                {PRODUCTS_BY_SLUG[product].name} manual ↗
              </Link>
            ))}
            <a
              href={`https://www.ableton.com/en/live-manual/12/${reference[1]}/`}
            >
              Live · {reference[0]} ↗
            </a>
          </div>
        </div>
        <ol>
          {steps.map(([heading, body]) => (
            <li key={heading}>
              <h3>{heading}</h3>
              {body}
            </li>
          ))}
        </ol>
      </section>
      {id === "08" && (
        <section className="guide-part">
          <div>
            <p className="label">Arrangement</p>
            <h2>Play the full track</h2>
            <p>
              Jump between the two drops, then listen from the start of each
              build. The numbers mark the first bar of each section.
            </p>
          </div>
          <Transport />
        </section>
      )}
      <section id="rack" className="guide-part">
        <div>
          <p className="label">Drop A　/　Bars 33–40</p>
          <h2>Pull the mix apart</h2>
          <p>
            Lit parts are playing. Mute a layer, then bring it back on the
            downbeat. All eight stems are taken before mastering and share one
            gain adjustment.
          </p>
          <div className="guide-download">
            <a download href="/learn/blind-corner/drop.zip">
              Download eight-bar Live Set ↓
            </a>
            <p className="muted">
              Eight stereo prints · 24-bit / 48 kHz · No plug-ins required. Use
              the FLACs in any compatible host.
            </p>
          </div>
        </div>
        <div>
          <Rack key={id} />
          <p className="guide-tip">
            <strong>Your edit　</strong>
            {challenge}
          </p>
        </div>
      </section>
      <section id="code" className="guide-part">
        <div>
          <p className="label">03　The code</p>
          <h2>Inside {PRODUCTS_BY_SLUG[products[0]].name}</h2>
          <p>{meaning}</p>
          <details className="bc-answer">
            <summary>See the source</summary>
            <pre>
              <code>{fragment}</code>
            </pre>
            <a href={href}>Read the surrounding code ↗</a>
          </details>
        </div>
        <div className="guide-check">
          <h3>Set a test for a coding agent</h3>
          <p>{spec}</p>
        </div>
      </section>
      <footer className="guide-end">
        <Link href="/learn#blind-corner">← All chapters</Link>
        {next ? (
          <Link href={`/learn/blind-corner/${next.slug}`}>
            Next · {next.title} →
          </Link>
        ) : (
          <Link href="/learn/blind-corner/drums">Back to the first hit →</Link>
        )}
      </footer>
    </main>
  );
};
export default Page;
