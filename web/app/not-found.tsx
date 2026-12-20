import type { Metadata } from "next";
import Link from "next/link";

import { PRODUCTS, STUDIO } from "../lib/catalog.ts";
import { PORTAL, SUPPORT_EMAIL } from "../lib/store.ts";

const NOT_FOUND_DESCRIPTION = "That page is not on Human Being Audio.";

// Override root layout's openGraph without `url` so 404 responses never inherit `og:url="/"`
// and never encourage crawlers or link unfurlers to associate missing URLs with the homepage.
export const metadata: Metadata = {
  alternates: { canonical: null },
  description: NOT_FOUND_DESCRIPTION,
  openGraph: {
    description: NOT_FOUND_DESCRIPTION,
    siteName: STUDIO.publisher,
    title: "Page not found",
    type: "website",
  },
  title: "Page not found",
  twitter: {
    card: "summary",
    description: NOT_FOUND_DESCRIPTION,
    title: "Page not found",
  },
};

// Pure Server Component (zero client JS): Next.js ships root not-found alongside every route.
const NotFound = () => (
  <main className="page" id="main">
    <div className="wrap">
      <div className="prose">
        <header className="page__head">
          <p className="page__eyebrow mono">404</p>
          <h1>Page not found</h1>
          <p className="page__lede">
            That address doesn’t exist here. The link may be old, or the page
            may have moved.
          </p>
        </header>

        <nav aria-label="Where to go instead" className="studio-actions">
          <Link className="btn btn--primary" href="/plugins">
            Browse all {PRODUCTS.length} plugins
          </Link>
          <Link className="btn" href="/support">
            Support
          </Link>
          <a className="btn" href={PORTAL}>
            Your downloads ↗
          </a>
        </nav>

        <section aria-labelledby="elsewhere-title">
          <h2 id="elsewhere-title">Looking for something else?</h2>
          <p>
            Read the interactive <Link href="/learn">Field Guides</Link>, check{" "}
            <Link href="/#install">install notes</Link>, or email{" "}
            <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a> if a link on{" "}
            {STUDIO.publisher} sent you here.
          </p>
        </section>
      </div>
    </div>
  </main>
);

export default NotFound;
