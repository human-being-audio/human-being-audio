import { Analytics } from "@vercel/analytics/next";
import type { Metadata } from "next";
import type { StaticImageData } from "next/image";
import Image from "next/image";
import Link from "next/link";
import type { ReactNode } from "react";

import mark from "../../design/studio/mark.svg";
import { PRODUCTS, STUDIO } from "../lib/catalog.ts";
import { FAQ_PATH } from "../lib/faq.ts";
import { pageMeta } from "../lib/metadata.ts";
import { PORTAL, SUPPORT_EMAIL } from "../lib/store.ts";
import AiNote from "./ai-note.tsx";

import "./globals.css";
import SculptureMount from "./sculpture-mount.tsx";
import TrackClicks from "./track-clicks.tsx";

const isStaticImageData = (value: unknown): value is StaticImageData =>
  typeof value === "object" &&
  value !== null &&
  "src" in value &&
  typeof value.src === "string" &&
  "width" in value &&
  typeof value.width === "number" &&
  "height" in value &&
  typeof value.height === "number";

const markAsset: unknown = mark;
const markImage: StaticImageData = isStaticImageData(markAsset)
  ? markAsset
  : { height: 24, src: "", width: 24 };

const productNames = new Intl.ListFormat("en").format(
  PRODUCTS.map((product) => product.name)
);
const siteTitle = "Human Being Audio · Open-source audio plugins";
const siteDescription = `${productNames}. Open-source audio effects and instruments for macOS, Windows and Ubuntu.`;

export const metadata: Metadata = {
  description: siteDescription,
  icons: { icon: markImage.src },
  metadataBase: new URL(STUDIO.website),
  // Leave og/twitter title and description unset so each route fills them from its own
  // title/description; child segments inherit these objects wholesale otherwise.
  ...pageMeta("/"),
  title: { default: siteTitle, template: "%s · Human Being Audio" },
  twitter: {
    card: "summary_large_image",
  },
};

const Layout = ({ children }: { children: ReactNode }) => (
  <html lang="en">
    <body id="top">
      <a className="skip" href="#main">
        Skip to content
      </a>
      {/* One stage for the whole site: the sculpture persists across navigations and each page
          says where it stands with [data-shot] elements (app/sculpture.ts). */}
      <div aria-hidden="true" className="stage" id="stage">
        <div className="stage__light" />
        <canvas id="stage-canvas" />
      </div>
      <SculptureMount />
      <header className="site-header">
        <div className="wrap site-header__bar">
          <Link className="wordmark" href="/">
            <Image
              alt=""
              className="wordmark__mark"
              height={24}
              src={markImage}
              unoptimized
              width={24}
            />
            <span>
              Human Being <b>Audio</b>
            </span>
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
          <Link href={FAQ_PATH}>Questions before buying</Link>
          <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a>
          <Link href="/about">About</Link>
          <Link href="/#notes">Release notes</Link>
          <Link href="/#install">Install notes</Link>
          <Link href="/learn">DSP Field Guides</Link>
          <a href={STUDIO.repository}>Studio source ↗</a>
          <a href={`${STUDIO.repository}/issues`}>Report a problem ↗</a>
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

export default Layout;
