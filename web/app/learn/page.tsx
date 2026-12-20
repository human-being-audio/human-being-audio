import type { Metadata } from "next";
import Image from "next/image";
import Link from "next/link";

import { LISTED_COURSE } from "../../lib/blind-corner.ts";
import { PRODUCTS_BY_SLUG } from "../../lib/catalog.ts";
import { spell } from "../../lib/install-notes.ts";
import {
  guidesDescription,
  LISTED_LESSONS,
  studiesOf,
} from "../../lib/lessons.ts";
import { pageMeta } from "../../lib/metadata.ts";
import { practice } from "../../lib/practice.ts";
import {
  breadcrumbTrailJsonLd,
  courseJsonLd,
  learnHubJsonLd,
  lessonPath,
} from "../../lib/structured-data.ts";
import JsonLd from "../json-ld.tsx";
import { Transport } from "./blind-corner/studio.tsx";

import "./learn.css";
import "./blind-corner/track.css";

const guidesLabel = `${spell(LISTED_LESSONS.length).replace(/^./u, (first) => first.toUpperCase())} field ${LISTED_LESSONS.length === 1 ? "guide" : "guides"}`;
const studies = studiesOf(LISTED_LESSONS.length);

const learnDescription = guidesDescription(
  LISTED_LESSONS.length,
  LISTED_COURSE.length
);

export const metadata: Metadata = {
  // Uses app/learn/opengraph-image.tsx directly.
  ...pageMeta("/learn", null),
  title: "Field Guides",
  description: learnDescription,
};

const Hub = () => (
  <main id="main" className="wrap guides">
    <JsonLd
      data={[
        breadcrumbTrailJsonLd([
          { name: "Home", path: "/" },
          { name: "Field Guides", path: "/learn" },
        ]),
        learnHubJsonLd(
          LISTED_LESSONS.map(({ intro, slug, title }) => ({
            description: intro,
            name: `${title} · ${PRODUCTS_BY_SLUG[slug].name}`,
            path: lessonPath(slug),
          })),
          learnDescription
        ),
        ...(LISTED_COURSE.length > 0
          ? [
              courseJsonLd(
                LISTED_COURSE.map(({ intro, slug, title }) => ({
                  description: intro,
                  name: `${title} · Blind Corner`,
                  path: `/learn/blind-corner/${slug}`,
                }))
              ),
            ]
          : []),
      ]}
    />
    <header className="guides-intro">
      <div>
        <p className="label">Learn with Human Being Audio</p>
        <h1>Field Guides</h1>
      </div>
      <p>
        Learn a sound in <a href="#foundations">{studies}</a>
        {LISTED_COURSE.length > 0 &&
          " or build a track from scratch in Ableton Live"}
        . Hear each move, try it in a mix and trace it to the code.
      </p>
    </header>
    {LISTED_COURSE.length > 0 && (
      <section
        className="bc-feature"
        id="blind-corner"
        aria-labelledby="bc-title"
      >
        <div className="bc-lead">
          <div>
            <p className="label">05–08 · Advanced · Drum and bass</p>
            <h2 id="bc-title">Blind Corner</h2>
            <p>
              Can you hear a hat move 15 milliseconds? Play the finished track,
              then rebuild it from a blank Set. Each chapter ends with a
              decision you can test blind.
            </p>
            <p className="label">171.43 BPM　/　F minor　/　128 bars</p>
          </div>
          <Transport />
        </div>
        <div className="bc-chapters">
          {LISTED_COURSE.map(({ id, slug, title, topic }) => (
            <Link key={slug} href={`/learn/blind-corner/${slug}`}>
              <Image
                src={`/learn/blind-corner/${id}/poster.webp`}
                width={1920}
                height={1080}
                sizes="(max-width: 54rem) 45vw, 22vw"
                alt=""
              />
              <span className="label">
                {id}　{topic}
              </span>
              <h3>
                {title} <span aria-hidden="true">↗</span>
              </h3>
            </Link>
          ))}
        </div>
        <div className="bc-downloads">
          <a href="/learn/blind-corner/session.zip" download>
            Live 12 Set + MIDI ↓
          </a>
          <a href="/learn/blind-corner/drop.zip" download>
            Eight-bar Set · No plug-ins ↓
          </a>
        </div>
        <p className="bc-note">
          The full Set uses Live 12 Standard or Suite and eight Human Being
          Audio VST3s. The eight-bar Set includes the printed stems from Drop A.
        </p>
      </section>
    )}
    <h2 className="bc-foundations" id="foundations">
      {`${LISTED_LESSONS.length > 1 ? `01–0${LISTED_LESSONS.length}` : "01"}　Foundations`}
    </h2>
    <section aria-label={guidesLabel} className="guides-grid">
      {LISTED_LESSONS.map(({ slug, title, intro, topic }, index) => (
        <article key={slug}>
          <Link className="guide-card" href={lessonPath(slug)}>
            <div className="guide-still">
              <Image
                src={`/learn/${slug}/poster.webp`}
                width={1920}
                height={1080}
                sizes="(max-width: 46rem) 93vw, (max-width: 84rem) 46vw, 41rem"
                alt=""
                loading={index === 0 ? "eager" : "lazy"}
              />
            </div>
            <div className="guide-card-text">
              <p className="label">
                0{index + 1}　{PRODUCTS_BY_SLUG[slug].name} · {topic}
              </p>
              <h3>
                {title}
                <span aria-hidden="true"> ↗</span>
              </h3>
              <p>{intro}</p>
            </div>
          </Link>
          <Link className="guide-jump" href={`${lessonPath(slug)}#practice`}>
            <span className="label">Studio challenge</span>
            <span>{practice[slug].title} ↗</span>
          </Link>
        </article>
      ))}
    </section>
    <section className="guides-intro guides-open">
      <h2>Learning in the open</h2>
      <p>
        We build these tools together, sometimes with coding agents. When a
        change sounds good, we still want to know why. Each guide links a
        musical decision to the code and a test. Ask a collaborator to explain
        it, then check the answer by ear.
      </p>
    </section>
  </main>
);
export default Hub;
