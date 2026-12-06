import { cookies } from "next/headers";
import Link from "next/link";
import { STUDIO } from "../../lib/catalog.mjs";
import { BUYER_COOKIE, completedOrder } from "../../lib/checkout.mjs";
import { REFUND_DAYS } from "../../lib/legal.mjs";
import { BUNDLE, PORTAL, SUPPORT_EMAIL, nameOf } from "../../lib/store.mjs";
import TrackOnce from "./TrackOnce";
import { pageMeta } from "../../lib/metadata.mjs";

export const metadata = {
  title: "Thank you",
  description: "Your Human Being Audio order.",
  ...pageMeta("/thanks"),
  robots: { index: false },
  // The checkout id is the buyer's business; no other site gets it.
  referrer: "no-referrer",
};

// Polar returns buyers here after checkout, with ?checkout_id=. The redirect is not proof of
// payment (Polar's own email and customer portal are), so the page asks Polar about the checkout:
// a paid one, back in the browser that started it, names what was bought and opens the
// downloads already signed in. Anything else, or
// a Polar that doesn't answer, gets the portal's own sign-in. The page also counts the completed
// checkout, which a visit without a checkout_id never does.
export default async function ThanksPage({ searchParams }) {
  const { checkout_id: checkoutId } = await searchParams;
  const order = await completedOrder(checkoutId, (await cookies()).get(BUYER_COOKIE)?.value);
  return (
    <main id="main" className="page">
      <div className="wrap">
        <div className="prose">
          <header className="page__head">
            <h1>Thank you</h1>
            <p className="page__lede">
              {order.product && <>{order.product} is yours. </>}
              {order.portal
                ? "Your downloads are one click away, and Polar has emailed your receipt."
                : "Polar has emailed your receipt. Its Access purchase button opens your downloads."}
            </p>
          </header>
          <section className="studio-actions" aria-label="Your downloads">
            <a className="btn btn--primary" href={order.portal ?? PORTAL}>
              Open your downloads ↗
            </a>
          </section>
          {order.portal && (
            <p>This button signs you in for an hour. After that, sign in as below.</p>
          )}
          <section aria-labelledby="later-title">
            <h2 id="later-title">Coming back later</h2>
            <p>
              Open your downloads from any page’s footer and sign in with the email you bought with:
              Polar sends a code, with no password to remember. New versions appear in the same place.
            </p>
            <p>
              Bought {nameOf(BUNDLE)}? Your order lists one installer for each platform, where you pick
              the plugins to install, and every plugin’s own installers.{" "}
              <Link href="/support#all-plugins">More about the installers</Link>.
            </p>
            <p>
              <Link href="/#install">Install notes</Link> cover each platform. Something wrong with an
              order? Email <a href={"mailto:" + SUPPORT_EMAIL}>{SUPPORT_EMAIL}</a>. Found a bug?{" "}
              <a href={STUDIO.repository + "/issues"}>Open an issue</a>.
            </p>
            <p>
              Changed your mind? Ask within {REFUND_DAYS} days for a full refund, no questions asked. The{" "}
              <Link href="/terms">terms of sale</Link> say what your purchase includes, and{" "}
              <Link href="/privacy">privacy</Link> what we and Polar keep.
            </p>
          </section>
          <TrackOnce name="checkout_completed" param="checkout_id" />
        </div>
      </div>
    </main>
  );
}
