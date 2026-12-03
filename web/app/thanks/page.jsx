import Link from "next/link";
import { STUDIO } from "../../lib/catalog.mjs";
import TrackOnce from "./TrackOnce";

export const metadata = {
  title: "Thank you · Human Being Audio",
  description: "Your Human Being Audio order.",
  alternates: { canonical: "/thanks" },
  robots: { index: false },
};

// Polar returns buyers here after checkout, with ?checkout_id=. The redirect is not proof of
// payment (Polar's own email and customer portal are); it only thanks the buyer and counts the
// completed checkout, which a visit without a checkout_id never does.
export default function ThanksPage() {
  return (
    <main id="main" className="section">
      <div className="wrap">
        <h1>Thank you</h1>
        <p>
          Polar has emailed your receipt and a link to your downloads. New versions appear in the
          same place, under your Polar customer portal.
        </p>
        <p>
          Something wrong with an order or an install?{" "}
          <a href={STUDIO.repository + "/issues"}>Open an issue</a>, or reply to your receipt.
        </p>
        <p>
          <Link href="/#install">Install notes</Link>
        </p>
        <TrackOnce name="checkout_completed" param="checkout_id" />
      </div>
    </main>
  );
}
