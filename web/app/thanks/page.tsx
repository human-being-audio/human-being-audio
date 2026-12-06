import type { Metadata } from "next";
import Link from "next/link";

import { STUDIO } from "../../lib/catalog.ts";
import { REFUND_DAYS } from "../../lib/legal.ts";
import { BUNDLE, nameOf, PORTAL, SUPPORT_EMAIL } from "../../lib/store.ts";
import TrackOnce from "./track-once.tsx";

export const metadata: Metadata = {
  alternates: { canonical: "/thanks" },
  description: "Your Human Being Audio order.",
  robots: { index: false },
  title: "Thank you",
};

// Polar returns buyers here after checkout, with ?checkout_id=. The redirect is not proof of
// payment (Polar's own email and customer portal are); it only thanks the buyer and counts the
// completed checkout, which a visit without a checkout_id never does.
const ThanksPage = () => (
  <main className="page" id="main">
    <div className="wrap">
      <div className="prose">
        <header className="page__head">
          <h1>Thank you</h1>
          <p className="page__lede">
            Polar has emailed your receipt. Its Access purchase button opens
            your downloads.
          </p>
        </header>
        <section aria-label="Your downloads" className="studio-actions">
          <a className="btn btn--primary" href={PORTAL}>
            Open your downloads ↗
          </a>
        </section>
        <section aria-labelledby="later-title">
          <h2 id="later-title">Coming back later</h2>
          <p>
            Open your downloads from any page’s footer and sign in with the
            email you bought with: Polar sends a code, with no password to
            remember. New versions appear in the same place.
          </p>
          <p>
            Bought {nameOf(BUNDLE)}? Your order lists one installer for each
            platform, where you pick the plugins to install, and every plugin’s
            own installers.{" "}
            <Link href="/support#all-plugins">More about the installers</Link>.
          </p>
          <p>
            <Link href="/#install">Install notes</Link> cover each platform.
            Something wrong with an order? Email{" "}
            <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a>. Found a
            bug? <a href={`${STUDIO.repository}/issues`}>Open an issue</a>.
          </p>
          <p>
            Changed your mind? Ask within {REFUND_DAYS} days for a full refund,
            no questions asked. The <Link href="/terms">terms of sale</Link> say
            what your purchase includes, and{" "}
            <Link href="/privacy">privacy</Link> what we and Polar keep.
          </p>
        </section>
        <TrackOnce name="checkout_completed" param="checkout_id" />
      </div>
    </div>
  </main>
);

export default ThanksPage;
