import type { Metadata } from "next";
import Image from "next/image";
import Link from "next/link";

import { PRODUCTS_BY_SLUG } from "../../lib/catalog.ts";
import { ideas, lessons } from "../../lib/lessons.ts";
import { pageMeta } from "../../lib/metadata.ts";
import { practice } from "../../lib/practice.ts";

import "./learn.css";

export const metadata: Metadata = {
  ...pageMeta("/learn"),
  title: "Field Guides",
  description:
    "Hear a technique, try it in a track and read the line of code behind it. Four short films and playable examples from Human Being Audio.",
};

const Hub = () => (
  <main id="main" className="wrap guides">
    <header className="guides-intro">
      <div>
        <p className="label">Learn with Human Being Audio</p>
        <h1>Field Guides</h1>
      </div>
      <p>
        Start with a short film and a playable loop, or jump to a studio
        challenge. Choose a take by ear, uncover the settings and try the same
        edit with the MIDI and backing track.
      </p>
    </header>
    <section aria-label="Four field guides" className="guides-grid">
      {lessons.map(({ slug, title, intro, topic }, index) => (
        <article key={slug}>
          <Link className="guide-card" href={`/learn/${slug}`}>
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
              <h2>
                {title}
                <span aria-hidden="true"> ↗</span>
              </h2>
              <p>{intro}</p>
            </div>
          </Link>
          <Link className="guide-jump" href={`/learn/${slug}#practice`}>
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
    <section aria-label="Ideas for future chapters" className="guides-next">
      <p className="label">On the sketchpad · Ideas for chapters 05–08</p>
      {ideas.map(([name, title, description], i) => (
        <div key={name}>
          <span className="mono">
            0{i + 5}　{name}
          </span>
          <h3>{title}</h3>
          <p>{description}</p>
        </div>
      ))}
    </section>
  </main>
);
export default Hub;
