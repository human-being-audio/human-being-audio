import type { Metadata } from "next";
import Link from "next/link";
import Image from "next/image";
import { PRODUCTS, STUDIO } from "../lib/catalog.mjs";
import { PORTAL, SUPPORT_EMAIL } from "../lib/store.mjs";
import mark from "../../design/studio/mark.svg";
import { Analytics } from "@vercel/analytics/next";
import SculptureMount from "./SculptureMount";
import AiNote from "./AiNote";
import TrackClicks from "./TrackClicks";
import "./globals.css";

const productNames = new Intl.ListFormat("en").format(PRODUCTS.map((product) => product.name));
const siteTitle = "Human Being Audio · Open-source audio plugins";
const siteDescription = `${productNames}. Open-source audio effects and instruments for macOS, Windows and Ubuntu.`;

export const metadata: Metadata = {
  metadataBase: new URL(STUDIO.website),
  title: { default: siteTitle, template: "%s · Human Being Audio" },
  description: siteDescription,
  alternates: { canonical: "/" },
  icons: { icon: mark.src },
  // Leave og/twitter title, description and url unset so each route fills them from its own
  // title/description; child segments inherit these objects wholesale otherwise.
  openGraph: {
    type: "website",
    siteName: STUDIO.publisher,
  },
  twitter: {
    card: "summary_large_image",
  },
};
export default function Layout({ children }: { children: React.ReactNode }) {
  return (
    <html lang="en">

      <body id="top">
        <a className="skip" href="#main">
          Skip to content
        </a>
        {/* One stage for the whole site: the sculpture persists across navigations and each page
            says where it stands with [data-shot] elements (app/sculpture.js). */}
        <div className="stage" id="stage" aria-hidden="true">
          <div className="stage__light" />
          <canvas id="stage-canvas" />
        </div>
        <SculptureMount />
        <header className="site-header">
          <div className="wrap site-header__bar">
            <Link className="wordmark" href="/">
              <Image src={mark} alt="" className="wordmark__mark" width={24} height={24} unoptimized />
              <span>Human Being <b>Audio</b></span>
            </Link>
            <nav aria-label="Primary">
              <ul className="nav">
                <li>
                  <Link href="/#plugins">Plugins</Link>
                </li>
                <li>
                  <Link href="/learn">Learn</Link>
                </li>
                <li>
                  <Link href="/about">About</Link>
                </li>
                <li>
                  <Link href="/support">Support</Link>
                </li>
                <li>
                  <a href={STUDIO.repository}>GitHub ↗</a>
                </li>
              </ul>
            </nav>
          </div>
        </header>
        {children}
        <footer className="site-footer">
          <div className="wrap studio-footer">
            <strong>{STUDIO.publisher}</strong>
            <a href={PORTAL}>Your downloads ↗</a>
            <Link href="/support">Support</Link>
            <a href={"mailto:" + SUPPORT_EMAIL}>{SUPPORT_EMAIL}</a>
            <Link href="/about">About</Link>
            <Link href="/#notes">Release notes</Link>
            <Link href="/#install">Install notes</Link>
            <Link href="/learn">DSP Field Guides</Link>
            <a href={STUDIO.repository}>Studio source ↗</a>
            <a href={STUDIO.repository + "/issues"}>Report a problem ↗</a>
            <Link href="/terms">Terms of sale</Link>
            <Link href="/privacy">Privacy</Link>
          </div>
        </footer>
        <AiNote />
        {/* The analytics script is served only by Vercel deployments; elsewhere it would 404. */}
        {process.env.VERCEL === "1" && <Analytics />}
        <TrackClicks />
      </body>
    </html>
  );
}
