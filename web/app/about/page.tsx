import type { Metadata } from "next";
import Link from "next/link";

import { STUDIO } from "../../lib/catalog.ts";
import { pageMeta } from "../../lib/metadata.ts";
import { aboutJsonLd } from "../../lib/structured-data.ts";
import JsonLd from "../json-ld.tsx";

export const metadata: Metadata = {
  ...pageMeta("/about", undefined, { type: "article" }),
  description:
    "Why Human Being Audio exists, why every plugin's source is public, and the quality bar it holds itself to.",
  title: "About",
};

const ABOUT_DESCRIPTION =
  typeof metadata.description === "string" ? metadata.description : "";

// The founder's note, in their words: edit for typos only, never for meaning.
const AboutPage = () => (
  <main className="page" id="main">
    <JsonLd
      data={aboutJsonLd("/about", "About Human Being Audio", ABOUT_DESCRIPTION)}
    />
    <div className="wrap">
      <article aria-labelledby="about-title" className="prose">
        <header className="page__head">
          <p className="page__eyebrow mono">About</p>
          <h1 id="about-title">About Human Being Audio</h1>
          <p className="page__lede muted">
            A note from the founder, December 2026.
          </p>
        </header>

        <section aria-labelledby="start-title">
          <h2 id="start-title">Where it started</h2>
          <p>
            I started Human Being Audio as a software engineering veteran who
            used to produce electronic music under the artist name Human Being.
            I thought the name was ironic in the ’90s: my own social circles
            didn’t take electronic music very seriously at the time, and I made
            everything with a computer, nicely overlapping my passions for music
            and computer science. I didn’t have what it takes to be a producer,
            mainly the ability to pay my rent, so like most I opted for the safe
            office job, with bedroom producing and music side projects: bands
            and production, studio construction, plugin development and
            hardware.
          </p>
          <p>
            I created Human Being Audio while recovering from spine surgery.
            Initially I was just looking for some basic tooling for my own
            tracks. I never imagined I’d be using language models to write audio
            software; for one, I never thought they would have enough fidelity
            to turn what you imagine into something tangible of high enough
            quality. One nice thing about being a 25-year software engineer and
            music producer is that I have my own taste in music, a long list of
            gripes with existing solutions and an opinion of what makes
            high-quality software. So I started making more, and thought these
            were worth sharing.
          </p>
        </section>

        <section aria-labelledby="open-title" id="open">
          <h2 id="open-title">Why everything is open</h2>
          <p>
            As I write this in December 2026, there is a craze for audio tech
            and an absolute deluge of plugins, from developers from all walks of
            life. Something serious is happening: now folks can build whatever
            they can imagine. This has all kinds of immediate repercussions. I
            am both excited and worried about the future, and I wonder if my
            profession will even be around in five years’ time, but for an old
            computer music guy, this is a kind of music utopia. By the same
            token, small companies that made software will suffer; it seems
            they’ll all become smaller. But a crisis is sometimes an
            opportunity: even smaller startups like this one get to happen.
          </p>
          <p>
            Not to make light of it. There will be a cohort of die-hard users
            who refuse to use anything made with AI, and the fairness of its use
            may be debated, but it is unfortunately true that it is no longer
            viable to write commercial software by hand. There is an ongoing
            debate about the source of the data these models are trained on, and
            fair enough: that’s a real debate with no clean answer yet. Being
            transparent about how these tools are made, and keeping the work
            open, feels like the right way to participate in it. That means{" "}
            <a href={STUDIO.repository}>open-sourcing everything</a>.
          </p>
        </section>

        <section aria-labelledby="cost-title">
          <h2 id="cost-title">How it’s paid for</h2>
          <p>
            There is still a real cost to developing and maintaining all of
            this. So my idea is to keep the audio software open, offer low-cost
            signed binaries that hopefully cover the overhead, and pair it with
            an <Link href="/learn">educational component</Link>, because when
            you build DSP with agentic tools, the code and research still carry
            real cognitive overhead, and I want to unpack that in the open.
          </p>
        </section>

        <section aria-labelledby="bar-title">
          <h2 id="bar-title">The bar</h2>
          <p>
            The classic concern with this tech is quality, and questions like:
            will it be supported? It’s important that code is maintained, as OS
            upgrades change requirements, and software needs to go through
            proper testing. There need to be human beings who care. I set the
            quality bar extremely high. That’s really the main idea of this
            work: to turn ideas into reality. Quality is paramount, and ideas
            need to be original. We don’t need another vanilla plugin;
            everything needs to push the envelope a bit and be ahead of the
            curve in some sense, with good taste. I’m interested in original
            sounds, musical workflows, and creative and experimental
            applications.
          </p>
        </section>

        <section aria-labelledby="next-title">
          <h2 id="next-title">2027</h2>
          <p>
            2027 will be a hell of a year. I’m guessing folks will be making
            their own DAWs by the end of it; we’ve never been more spoiled for
            choice. HBA is mostly a creative and practical suite of audio
            instruments and effects: highly iterated, tested and hopefully
            original software that, all being well, should never be abandoned.
            You don’t want to be overloaded, so expect curation, but hopefully
            community interaction and a brand around the sound itself.
          </p>
          <p>Sean</p>
          <p>
            <Link className="btn" href="/plugins">
              See the plugins
            </Link>
          </p>
        </section>
      </article>
    </div>
  </main>
);

export default AboutPage;
