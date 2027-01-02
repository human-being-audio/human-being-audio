import type { Metadata } from "next";
import Link from "next/link";

import { PRODUCTS, PRODUCTS_BY_SLUG, STUDIO } from "../../lib/catalog.ts";
import type { Credit } from "../../lib/credits.ts";
import { PRODUCT_CREDITS, SHARED_CREDITS } from "../../lib/credits.ts";
import { readEvidence } from "../../lib/evidence-fs.ts";
import { REFUND_DAYS, SUPPORT_REPLY_DAYS } from "../../lib/legal.ts";
import { pageMeta } from "../../lib/metadata.ts";
import { FOUNDER, licenceSentence } from "../../lib/press.ts";
import { PRO_TOOLS_TEST, RUNNER_NAMES } from "../../lib/requirements.ts";
import { PORTAL, SUPPORT_EMAIL } from "../../lib/store.ts";
import { aboutJsonLd, pluginPath } from "../../lib/structured-data.ts";
import JsonLd from "../json-ld.tsx";

import "./how-we-build.css";

export const metadata: Metadata = {
  ...pageMeta("/how-we-build", undefined, { type: "article" }),
  description:
    "How Human Being Audio builds plugins with AI agents and human review: automated tests, per-plugin verification results, credits and support.",
  title: "How we build",
};

const HOW_WE_BUILD_DESCRIPTION =
  typeof metadata.description === "string" ? metadata.description : "";

const repo = (relative: string): string =>
  `${STUDIO.repository}/blob/main/${relative}`;
const tree = (relative: string): string =>
  `${STUDIO.repository}/tree/main/${relative}`;
const workflow = (file: string): string =>
  `${STUDIO.repository}/actions/workflows/${file}`;

const list = (items: readonly string[]): string =>
  new Intl.ListFormat("en-GB").format(items);

const runners = list(
  Object.values(STUDIO.platforms).map((p) => RUNNER_NAMES[p.runner] ?? p.runner)
);

const CreditText = ({ by, source, work }: Credit) => (
  <>
    <a href={repo(source)}>{work}</a>, {by}
  </>
);

const HowWeBuildPage = () => {
  const evidence = readEvidence();
  const { clapValidator, pluginval } = evidence;
  const credited = PRODUCTS.filter(
    ({ slug }) => (PRODUCT_CREDITS[slug] ?? []).length > 0
  );
  return (
    <main className="page" id="main">
      <JsonLd
        data={aboutJsonLd(
          "/how-we-build",
          "How we build",
          HOW_WE_BUILD_DESCRIPTION
        )}
      />
      <div className="wrap prose">
        <header className="page__head">
          <p className="page__eyebrow mono">Studio</p>
          <h1>How we build</h1>
        </header>

        <section aria-labelledby="made-title" id="made">
          <h2 id="made-title">Who makes the plugins</h2>
          <p>
            The plugins are written with AI coding agents, then measured,
            listened to and tested by people. The full source of every plugin,
            its tests and the pipeline that releases it is public on{" "}
            <a href={STUDIO.repository}>GitHub ↗</a>. {FOUNDER}, the founder,
            reviews the work and is responsible for every release.
          </p>
        </section>

        <section aria-labelledby="change-title" id="every-change">
          <h2 id="change-title">What every change goes through</h2>
          <p>
            Before a change can merge, the{" "}
            <a href={workflow("native.yml")}>Studio checks ↗</a> run on it:
          </p>
          <ul>
            <li>
              Each plugin it touches is built on Ubuntu, Windows and macOS, and
              its tests run on each. After the merge, the main branch’s build
              does it again on all three for everything merged since its last
              green build.
            </li>
            <li>
              The audio code is compiled with Clang’s nonblocking check (
              <code>-Werror=function-effects</code>): code that could allocate
              memory, wait on a lock or call the system while it plays does not
              build. Each plugin’s engine tests also run under RealtimeSanitizer
              on Linux, which fails the test if any of that happens while it
              plays.
            </li>
            <li>
              On macOS each plugin it touches runs through{" "}
              <a href="https://github.com/Tracktion/pluginval">pluginval ↗</a>{" "}
              {pluginval.version} at strictness {pluginval.strictness}, and its
              CLAP through{" "}
              <a href="https://github.com/free-audio/clap-validator">
                clap-validator ↗
              </a>{" "}
              {clapValidator.version}.
            </li>
            <li>
              When the shared code every plugin is built on changes, its{" "}
              {evidence.sharedTests} tests run, then again under
              AddressSanitizer and UndefinedBehaviorSanitizer. The studio’s C++
              that a change touches is checked with clang-tidy.
            </li>
          </ul>
        </section>

        <section aria-labelledby="release-title" id="every-release">
          <h2 id="release-title">What every release goes through</h2>
          <p>
            A release is built and qualified by the{" "}
            <a href={workflow("release.yml")}>Studio release ↗</a> workflow on{" "}
            {runners}, and nothing is published unless every step passes:
          </p>
          <ol>
            <li>The plugin is built for release and its tests run again.</li>
            <li>
              The Mac and Windows installers include PACE-signed AAX Native
              plugins. {PRO_TOOLS_TEST}.
            </li>
            <li>
              The macOS installer is signed and notarized, and the Windows
              installer and plugins are signed.
            </li>
            <li>
              Each installer is installed as a user would install it. The
              installed VST3’s name, version, publisher and IDs are checked
              against the catalogue, and the standalone app is opened.
            </li>
            <li>
              The installed VST3 runs through pluginval at strictness{" "}
              {pluginval.strictness} on all three systems, and the Audio Unit
              too on macOS, after <code>auval -strict</code>. The CLAP runs
              through clap-validator.
            </li>
            <li>
              On macOS a session saved by an earlier version is opened in the
              VST3 and the Audio Unit, and every parameter it recorded must come
              back as it was.
            </li>
            <li>
              The Windows uninstaller and the Linux <code>install.sh</code> must
              remove everything they installed. The Linux build is checked
              against the system libraries the site lists and opened in a clean
              container of each Linux it names.
            </li>
            <li>
              GitHub attests the installers and their checksums at the source
              commit, so anyone can check a download with{" "}
              <code>gh attestation verify</code>. Once a release is published,
              every download this site links is fetched and checked against
              those checksums.
            </li>
          </ol>
        </section>

        <section aria-labelledby="hand-title" id="by-hand">
          <h2 id="hand-title">What people check by hand</h2>
          <p>
            {FOUNDER} plays each plugin in Ableton Live on macOS while it is
            built and listens to what it makes. These checks are not recorded in
            the repository, so this page doesn’t count them as a step every
            release passes.
          </p>
        </section>

        <section
          aria-labelledby="results-title"
          className="evidence"
          id="results"
        >
          <h2 id="results-title">Tests per plugin</h2>
          <p>
            Counted from each plugin’s tests folder when this site was built.
            Every run’s results are in{" "}
            <a href={workflow("native.yml")}>Studio checks ↗</a> and{" "}
            <a href={workflow("release.yml")}>Studio release ↗</a>.
          </p>
          <div className="evidence__scroll">
            <table>
              <thead>
                <tr>
                  <th scope="col">Plugin</th>
                  <th scope="col">Test cases</th>
                  <th scope="col">Truth</th>
                  <th scope="col">Null</th>
                  <th scope="col">Speed</th>
                  <th scope="col">Fuzz</th>
                  <th scope="col">Editor</th>
                  <th scope="col">Source</th>
                </tr>
              </thead>
              <tbody>
                {PRODUCTS.map(({ name, slug }) => {
                  const counts = evidence.products.get(slug);
                  if (counts === undefined) {
                    return null;
                  }
                  return (
                    <tr data-evidence={slug} key={slug}>
                      <th scope="row">
                        <Link href={pluginPath(slug)}>{name}</Link>
                      </th>
                      <td>{counts.cases}</td>
                      <td>{counts.truth}</td>
                      <td>{counts.nulls}</td>
                      <td>{counts.speed}</td>
                      <td>{counts.fuzz}</td>
                      <td>{counts.scripts}</td>
                      <td>
                        <a href={tree(`products/${slug}/tests`)}>Tests ↗</a>
                      </td>
                    </tr>
                  );
                })}
              </tbody>
            </table>
          </div>
          <dl className="evidence__key">
            <dt>Truth</dt>
            <dd>
              What the editor draws or forecasts, measured against what the
              engine plays.
            </dd>
            <dt>Null</dt>
            <dd>
              Signals that must cancel exactly, such as the bypassed plugin
              against the dry signal delayed by its latency.
            </dd>
            <dt>Speed</dt>
            <dd>
              Tests that time the engine against the clock: benchmarks and
              real-time budgets.
            </dd>
            <dt>Fuzz</dt>
            <dd>
              Random settings, notes and block sizes that must give finite,
              bounded output.
            </dd>
            <dt>Editor</dt>
            <dd>Scripted sessions that drive the editor as a player would.</dd>
          </dl>
        </section>

        <section aria-labelledby="credits-title" id="credits">
          <h2 id="credits-title">Credits</h2>
          <p>
            The published work the plugins build on, as their source cites it.
          </p>
          <dl className="credits">
            {credited.map(({ name, slug }) => (
              <div key={slug}>
                <dt>{name}</dt>
                <dd>
                  {(PRODUCT_CREDITS[slug] ?? []).map((credit, index) => (
                    <span key={credit.work}>
                      {index > 0 && "; "}
                      <CreditText {...credit} />
                    </span>
                  ))}
                </dd>
              </div>
            ))}
          </dl>
          <h3>Shared by several plugins</h3>
          <dl className="credits">
            {SHARED_CREDITS.filter(
              ({ header }) => (evidence.headerUsers[header] ?? []).length > 0
            ).map((credit) => (
              <div key={credit.header}>
                <dt>
                  <CreditText {...credit} />
                </dt>
                <dd>
                  {list(
                    (evidence.headerUsers[credit.header] ?? []).map(
                      (slug) => PRODUCTS_BY_SLUG[slug].name
                    )
                  )}
                </dd>
              </div>
            ))}
          </dl>
        </section>

        <section aria-labelledby="support-title" id="support">
          <h2 id="support-title">Support and updates</h2>
          <p>
            The full source of every plugin is public: {licenceSentence()}.
            Nothing checks a license, so installed plugins keep working, and if
            updates ever stopped, the source would stay public for anyone to
            keep building.
          </p>
          <p>
            Buying a plugin gets you every update we release for it, for good,
            in <a href={PORTAL}>your downloads ↗</a>, and a full refund within{" "}
            {REFUND_DAYS} days. The plugins never go online, except Afterbar,
            which sends the music you choose to OpenAI. Each one’s About page
            has a What’s new link that opens its changelog on this site at the
            version you have.
          </p>
          <p>
            To report a bug, email{" "}
            <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a>, which
            answers within {SUPPORT_REPLY_DAYS} business days, or open an issue
            on <a href={`${STUDIO.repository}/issues`}>GitHub ↗</a>. We look
            into every report and fix what we can reproduce in an update. The{" "}
            <Link href="/terms#support">terms</Link> say what support covers.
          </p>
        </section>
      </div>
    </main>
  );
};

export default HowWeBuildPage;
