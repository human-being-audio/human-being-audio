import type { Metadata } from "next";
import { cookies } from "next/headers";
import Link from "next/link";

import { STUDIO } from "../../lib/catalog.ts";
import { BUYER_COOKIE, buyerCookieName } from "../../lib/checkout.ts";
import { REFUND_DAYS } from "../../lib/legal.ts";
import { pageMeta } from "../../lib/metadata.ts";
import { BUNDLE, nameOf, PORTAL, SUPPORT_EMAIL } from "../../lib/store.ts";
import { completedOrder } from "../../server/checkout.ts";
import { run } from "../../server/runtime.ts";
import TrackOnce from "./track-once.tsx";

export const metadata: Metadata = {
  ...pageMeta("/thanks"),
  description: "Your Human Being Audio order.",
  // The checkout id is the buyer's business; no other site gets it.
  referrer: "no-referrer",
  robots: { index: false },
  title: "Thank you",
};

interface ThanksPageProps {
  searchParams: Promise<Record<string, string | string[] | undefined>>;
}

// Polar returns buyers here after checkout, with ?checkout_id=. The redirect is not proof of
// payment (Polar's own email and customer portal are), so the page asks Polar about the checkout:
// a paid one, back in the browser that started it, names what was bought and opens the
// downloads already signed in. Anything else, or
// a Polar that doesn't answer, gets the portal's own sign-in. The page also counts the completed
// checkout, which a visit without a checkout_id never does.
const ThanksPage = async ({ searchParams }: ThanksPageProps) => {
  const { checkout_id: checkoutId } = await searchParams;
  const cookieStore = await cookies();
  const order = await run(
    completedOrder(
      checkoutId,
      cookieStore.get(buyerCookieName(checkoutId))?.value ??
        cookieStore.get(BUYER_COOKIE)?.value
    )
  );
  return (
    <main className="page" id="main">
      <div className="wrap">
        <div className="prose">
          <header className="page__head">
            <h1>Thank you</h1>
            <p className="page__lede">
              {order.product !== null && <>{order.product} is yours. </>}
              {order.portal === null
                ? "Polar has emailed your receipt. Its Access purchase button opens your downloads."
                : "Your downloads are one click away, and Polar has emailed your receipt."}
            </p>
          </header>
          <section aria-label="Your downloads" className="studio-actions">
            <a className="btn btn--primary" href={order.portal ?? PORTAL}>
              Open your downloads ↗
            </a>
          </section>
          {order.portal !== null && (
            <p>
              This button signs you in for an hour. After that, sign in as
              below.
            </p>
          )}
          <section aria-labelledby="later-title">
            <h2 id="later-title">Coming back later</h2>
            <p>
              Open your downloads from any page’s footer and sign in with the
              email you bought with: Polar sends a code, with no password to
              remember. New versions appear in the same place.
            </p>
            <p>
              Bought {nameOf(BUNDLE)}? Your order lists one installer for each
              platform, where you pick the plugins to install, and every
              plugin’s own installers.{" "}
              <Link href="/support#all-plugins">More about the installers</Link>
              .
            </p>
            <p>
              <Link href="/#install">Install notes</Link> cover each platform.
              Something wrong with an order? Email{" "}
              <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a>. Found a
              bug? <a href={`${STUDIO.repository}/issues`}>Open an issue</a>.
            </p>
            <p>
              Changed your mind? Ask within {REFUND_DAYS} days for a full
              refund, no questions asked. The{" "}
              <Link href="/terms">terms of sale</Link> say what your purchase
              includes, and <Link href="/privacy">privacy</Link> what we and
              Polar keep.
            </p>
          </section>
          <TrackOnce name="checkout_completed" param="checkout_id" />
        </div>
      </div>
    </main>
  );
};

export default ThanksPage;
