import type { Metadata } from "next";
import Image from "next/image";
import Link from "next/link";
import type { ReactNode } from "react";

import { STUDIO } from "../lib/catalog.ts";
import { FAQ_PATH } from "../lib/faq.ts";
import {
  COPYRIGHT,
  POSTAL_ADDRESS,
  STEINBERG_TRADEMARKS,
} from "../lib/legal.ts";
import { pageMeta, SITE_DESCRIPTION, SITE_TITLE } from "../lib/metadata.ts";
import { PORTAL, SUPPORT_EMAIL } from "../lib/store.ts";
import { onVercel } from "../server/config.ts";
import { run } from "../server/runtime.ts";
import AiNote from "./ai-note.tsx";
import SiteAnalytics from "./analytics.tsx";
import { anybody, martianMono } from "./fonts.ts";

import "./font-fallbacks.css";
import "./globals.css";
// The signup form is on most pages, and its few rules cost less in the site's stylesheet than a
// stylesheet of their own that holds up the first paint. After globals.css, which sets the order
// of the layers its rules go in.
import "./email-signup.css";
import SculptureMount from "./sculpture-mount.tsx";
import StudioChannels from "./studio-channels.ts";
import { markImage } from "./studio-mark.ts";
import TrackClicks from "./track-clicks.tsx";

export const metadata: Metadata = {
  description: SITE_DESCRIPTION,
  icons: { icon: markImage.src },
  metadataBase: new URL(STUDIO.website),
  // Leave og/twitter title and description unset so each route fills them from its own
  // title/description; child segments inherit these objects wholesale otherwise.
  // Root uses app/opengraph-image.tsx directly so pass `null` here.
  ...pageMeta("/", null),
  title: { default: SITE_TITLE, template: "%s · Human Being Audio" },
  twitter: {
    card: "summary_large_image",
  },
};

// The analytics script is served only by Vercel deployments; elsewhere it would 404.
const VercelAnalytics = async () =>
  (await run(onVercel)) ? <SiteAnalytics /> : null;

const Layout = ({ children }: { children: ReactNode }) => (
  <html className={`${anybody.variable} ${martianMono.variable}`} lang="en">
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
                <Link href="/plugins">Plugins</Link>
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
          <Link href="/press">Press</Link>
          <Link href="/how-we-build">How we build</Link>
          <Link href="/#notes">Release notes</Link>
          <Link href="/#install">Install notes</Link>
          <Link href="/plugins/free">Free plugins</Link>
          <Link href="/learn">Field Guides</Link>
          <a href={STUDIO.repository}>Studio source ↗</a>
          <a href={`${STUDIO.repository}/issues`}>Report a problem ↗</a>
          <StudioChannels />
          <Link href="/terms">Terms of sale</Link>
          <Link href="/privacy">Privacy</Link>
        </div>
        <address className="wrap site-footer__legal">
          {STUDIO.publisher}, {POSTAL_ADDRESS}
        </address>
        <p className="wrap site-footer__legal">
          {COPYRIGHT}. {STEINBERG_TRADEMARKS.VST} Other companies’ product names
          belong to their owners.
        </p>
      </footer>
      <AiNote />
      <VercelAnalytics />
      <TrackClicks />
    </body>
  </html>
);

export default Layout;
