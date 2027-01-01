import type { Metadata } from "next";
import Link from "next/link";

import { isProductSlug, PRODUCTS_BY_SLUG, STUDIO } from "../../lib/catalog.ts";
import { BUYER_COOKIE } from "../../lib/checkout.ts";
import {
  formatDate,
  GITHUB_PRIVACY,
  POLAR_PRIVACY,
  policyHistory,
  RESEND_PRIVACY,
  UPDATED,
  VERCEL_ANALYTICS_PRIVACY,
  VERCEL_PRIVACY,
} from "../../lib/legal.ts";
import { pageMeta } from "../../lib/metadata.ts";
import { SUPPORT_EMAIL } from "../../lib/store.ts";
import { emailListOn } from "../../server/email-list.ts";
import { run } from "../../server/runtime.ts";

// The plug-in that links instances over a Peer Bus, as far as the site lists it.
const PEER_BUS = (["phase-weld"] as const)
  .filter((slug) => isProductSlug(slug))
  .map((slug) => PRODUCTS_BY_SLUG[slug].name);

export const metadata: Metadata = {
  ...pageMeta("/privacy"),
  description:
    "What humanbeingaudio.com and the Human Being Audio plugins collect, and who handles your details when you buy.",
  title: "Privacy",
};

// Each claim here is checked against the code: the analytics events in app/track-clicks.tsx,
// app/thanks/track-once.tsx, app/api/checkout/route.ts and server/analytics.ts, the link tags in
// lib/utm.ts, plug-ins that open no connection, and the email list in server/email-list.ts, which
// the page mentions only where the list is configured.
const PrivacyPage = async () => {
  const email = <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a>;
  const list = await run(emailListOn);
  return (
    <main className="page" id="main">
      <div className="wrap">
        <article aria-labelledby="privacy-title" className="prose">
          <header className="page__head">
            <p className="page__eyebrow mono">Privacy</p>
            <h1 id="privacy-title">Privacy</h1>
            <p className="page__lede">
              What this site and our plugins collect, who handles your details
              when you buy, and how to reach us.
            </p>
            <p className="muted">
              Last updated{" "}
              <time dateTime={UPDATED.privacy}>
                {formatDate(UPDATED.privacy)}
              </time>
              .
            </p>
          </header>

          <section aria-labelledby="summary-title" id="summary">
            <h2 id="summary-title">In short</h2>
            <ul>
              <li>
                Our instruments and effects work offline. The experimental
                Afterbar composer sends material to OpenAI when you request
                analysis or generation.
              </li>
              <li>
                This site has no accounts, ads or third-party trackers. It
                counts visits and a few clicks with Vercel Web Analytics, which
                doesn’t identify you, and notes which post, video or email sent
                you here when the link says so.
              </li>
              <li>
                When you buy, Polar takes your payment and your details as the
                seller. We see your order, never your card.
              </li>
              <li>
                {list
                  ? "We never sell your details, and we email you news only if you ask us to."
                  : "We never sell your details or send you marketing."}
              </li>
            </ul>
          </section>

          <section aria-labelledby="who-title" id="who">
            <h2 id="who-title">Who we are</h2>
            <p>
              {STUDIO.publisher} makes the plugins and runs humanbeingaudio.com.
              Write to {email} about anything on this page, including to see or
              delete what we hold about you.
            </p>
          </section>

          <section aria-labelledby="site-title" id="site">
            <h2 id="site-title">This website</h2>
            <p>
              Vercel hosts the site. Its servers see each request, including
              your IP address, to deliver the page and keep the site secure.{" "}
              <a href={VERCEL_PRIVACY}>Vercel’s privacy notice ↗</a> covers
              that.
            </p>
            <p>
              We use Vercel Web Analytics to see which pages people read. For
              each visit it records the page’s address, including any link tags
              described below, the site that linked you here, your rough
              location (country, region and city, worked out from your IP
              address), and your browser, operating system and kind of device.
              It uses no third-party cookies. It tells one visitor from another
              by a code made from the request, which Vercel discards after 24
              hours, and it doesn’t follow you across other sites.{" "}
              <a href={VERCEL_ANALYTICS_PRIVACY}>
                How Vercel Web Analytics handles privacy ↗
              </a>
            </p>
            <p>
              We also count a few moments, to know whether the store and our
              links work:
            </p>
            <ul>
              <li>
                someone pressed a Buy button, for which plugin or the bundle,
                and the link tag’s source if there is one;
              </li>
              <li>our server opened a Polar checkout for it, with the same;</li>
              <li>Polar sent a buyer back to our thank-you page;</li>
              <li>
                someone pressed a free download, for which plugin and platform,
                and the link tag’s source if there is one{list ? ";" : "."}
              </li>
              {list && (
                <li>
                  someone asked to join our email list, from which plugin’s
                  page, if it was one, and the link tag’s source if there is
                  one; and someone confirmed and joined it. Never the address.
                </li>
              )}
            </ul>
            <p>
              These go to the same Vercel Web Analytics with the same details as
              a visit, and nothing more: no name, email address or payment
              details.
            </p>
            <p>
              When you press Buy, our server sets a strictly necessary{" "}
              <code>HttpOnly</code> cookie for each checkout. Its name starts
              with <code>{BUYER_COOKIE}</code> and includes the checkout ID. It
              lasts 24 hours, scoped to <code>/thanks</code>, so only the
              browser that started the checkout can open your download link when
              Polar sends you back there.
            </p>
            <p>
              Links we post elsewhere carry tags in their address that say where
              they were posted, such as{" "}
              <code>?utm_source=youtube&amp;utm_medium=video</code>. If you
              arrive by one, this browser tab keeps its tags in session storage,
              not a cookie, until you close the tab, and a Buy button passes
              them to the checkout. Polar then saves them with your order, so we
              can see which post, video or email led to a sale.{" "}
              {list
                ? "A free download and the email signup form pass"
                : "A free download passes"}{" "}
              on only the tag’s source, and only to the counts above. The tags
              name the link, never you. A visit without them sends none.
            </p>
            <p>
              Fonts, pictures, audio and video all come from this site itself.
              Free downloads and the source code come from GitHub, whose{" "}
              <a href={GITHUB_PRIVACY}>privacy statement ↗</a> applies there.
            </p>
          </section>

          <section aria-labelledby="buying-title" id="buying">
            <h2 id="buying-title">When you buy</h2>
            <p>
              Polar is the merchant of record for our store: it sells the
              plugins on our behalf, takes the payment, charges any sales tax or
              VAT, and keeps your downloads. What you enter at checkout, such as
              your name, email address, billing address and card, goes to Polar
              and its payment partners, and{" "}
              <a href={POLAR_PRIVACY}>Polar’s privacy policy ↗</a> covers it.
            </p>
            <p>
              Polar shows us each order: what was bought, when, the email
              address and name it was bought with, and the link tags you arrived
              with, if any. We use them only to deliver and support your order
              and to answer you
              {list &&
                ", and, if you ticked the box for our email, to add you to the email list"}
              . We never see your card details.
            </p>
          </section>

          {list && (
            <section aria-labelledby="email-title" id="email">
              <h2 id="email-title">Our email list</h2>
              <p>
                You join the list by entering your address on this site and
                confirming it from the email we send you, or by ticking the box
                for our email when you buy. The box starts unticked. The list
                holds only your email address.
              </p>
              <p>
                We send about one email a month saying what changed in our
                plugins, plus one when a new plugin comes out. Resend keeps the
                list and sends the email on our behalf, and{" "}
                <a href={RESEND_PRIVACY}>Resend’s privacy policy ↗</a> covers
                what it holds.
              </p>
              <p>
                To leave, use the link at the bottom of any of our emails, or
                write to {email} and we’ll take you off. We use the list for
                nothing else and never share it.
              </p>
            </section>
          )}

          <section aria-labelledby="plugins-title" id="plugins">
            <h2 id="plugins-title">The plugins</h2>
            <p>
              Our instruments and effects work offline. They don’t sign in,
              check a license, look for updates or report how you use them. They
              keep presets, favorites and settings on your own computer, in the{" "}
              {STUDIO.publisher} folder of your Music folder, and in your
              projects.
              {PEER_BUS.length > 0 &&
                ` ${new Intl.ListFormat("en").format(PEER_BUS)} instances on a Peer Bus find each other through memory on your computer, never the network.`}{" "}
              The What’s new, Manual and Source code links on a plugin’s About
              screen open your browser only when you click them; What’s new
              includes the installed version in the page’s URL fragment so the
              changelog highlights what is new since it.
            </p>
            <h3>Afterbar · experimental</h3>
            <p>
              Recording, editing and auditioning stay local. When you request
              analysis or generation, Afterbar sends the musical context for
              that request directly to OpenAI. This can include recordings,
              MIDI, tempo, track names and your written instructions. If you
              tick “Retry once if no take is usable”, it can send a second
              request with the same material, the draft that failed and why it
              failed. Only use material you have permission to share.
            </p>
            <p>
              You supply your own OpenAI API key. You can keep it for the
              session or save it in your operating system’s credential store.
              The key stays out of saved projects. OpenAI handles the requests
              under its{" "}
              <a href="https://developers.openai.com/api/docs/guides/your-data/">
                API data controls ↗
              </a>{" "}
              and charges your account for usage.
            </p>
            <p>
              Every line is <a href={STUDIO.repository}>open on GitHub ↗</a>, so
              you can check this yourself. If a plugin ever needs to go online,
              this page will say so first.
            </p>
          </section>

          <section aria-labelledby="choices-title" id="choices">
            <h2 id="choices-title">Your choices</h2>
            <p>
              To see, correct or delete what we hold about you, email {email}.
              For what Polar holds from your checkout, ask Polar or ask us and
              we’ll pass it on.
            </p>
            <p>
              To leave the counting out, block this site’s scripts or turn on
              your browser’s tracker blocking. Buy and download links work
              without them. To buy without link tags, open the site by its plain
              address in a new tab.
            </p>
          </section>

          <section aria-labelledby="changes-title" id="changes">
            <h2 id="changes-title">Changes</h2>
            <p>
              When this page changes, so does the date at the top. Every earlier
              version is in{" "}
              <a href={policyHistory("privacy")}>
                the site’s history on GitHub ↗
              </a>
              . Buying is covered by our{" "}
              <Link href="/terms">terms of sale</Link>.
            </p>
          </section>
        </article>
      </div>
    </main>
  );
};

export default PrivacyPage;
