import type { Metadata } from "next";
import Link from "next/link";

import { PRODUCTS, STUDIO } from "../../lib/catalog.ts";
import {
  INTRO_PRICE,
  INTRO_PRICE_KEEPS,
  REFUND_DAYS,
  SUPPORT_REPLY_DAYS,
} from "../../lib/legal.ts";
import { pageMeta } from "../../lib/metadata.ts";
import {
  BUNDLE,
  CREDIT_DAYS,
  EDITION,
  nameOf,
  PORTAL,
  SUPPORT_EMAIL,
} from "../../lib/store.ts";
import { pluginPath } from "../../lib/structured-data.ts";
import EmailSignup from "../email-signup.tsx";

export const metadata: Metadata = {
  ...pageMeta("/support"),
  description:
    "Get the plugins you bought and their updates, install help, and how to reach Human Being Audio.",
  title: "Support",
};

const free = PRODUCTS.filter((p) => p.tier === "free");
const bundleStem = `${STUDIO.publisher} ${nameOf(BUNDLE)}`.replaceAll(" ", "-");

const SupportPage = () => (
  <main className="page" id="main">
    <div className="wrap">
      <div className="prose">
        <header className="page__head">
          <p className="page__eyebrow mono">Support</p>
          <h1>Your downloads, updates and help</h1>
          <p className="page__lede">
            Everything you bought is in your Polar customer portal, and every
            update arrives there.
          </p>
        </header>

        <section aria-labelledby="downloads-title" id="downloads">
          <h2 id="downloads-title">Get your downloads</h2>
          <ol>
            <li>
              Open your downloads and enter the email address you bought with.
            </li>
            <li>
              Polar emails you a sign-in code. Enter it: there is no password or
              account to set up.
            </li>
            <li>
              Open your order and download the installer for your computer.
            </li>
          </ol>
          <div className="studio-actions">
            <a className="btn btn--primary" href={PORTAL}>
              Open your downloads ↗
            </a>
          </div>
          <p className="muted">
            The Access purchase button in your receipt email opens the same page
            without a code.
          </p>
        </section>

        <section aria-labelledby="all-plugins-title" id="all-plugins">
          <h2 id="all-plugins-title">{nameOf(BUNDLE)}</h2>
          <p>
            Your order lists one {nameOf(BUNDLE)} installer for each platform,
            named <code>{bundleStem}</code> and its version:
          </p>
          <ul>
            <li>
              <b>macOS</b>, the <code>.pkg</code>: it opens on a list of the
              plugins, all ticked. Untick any you don’t want.
            </li>
            <li>
              <b>Windows</b>, the <code>-windows-x64.exe</code>: tick the
              plugins you want.
            </li>
            <li>
              <b>Ubuntu</b>, the <code>.tar.gz</code>: run{" "}
              <code>./install.sh</code> in the extracted folder for every
              plugin, or name the ones you want, as its <code>INSTALL.txt</code>{" "}
              says.
            </li>
          </ul>
          <p>
            Each plugin’s own installers are listed too, if you would rather
            install one at a time. Plugins released during {EDITION} are added
            to your order as they come out.
          </p>
          <p>
            {INTRO_PRICE} {INTRO_PRICE_KEEPS}
          </p>
        </section>

        <section aria-labelledby="updates-title" id="updates">
          <h2 id="updates-title">Updates</h2>
          <p>
            New versions appear at the top of your order when they are released.
            The version before the newest stays listed below it, and older ones
            are taken off the list. File names carry the version: download the
            newest and install it over the old one. Need an older one? Email{" "}
            <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a>. The{" "}
            <Link href="/#notes">release notes</Link> say what changed.
          </p>
          <EmailSignup id="updates-signup" />
        </section>

        <section aria-labelledby="help-title" id="help">
          <h2 id="help-title">Something else</h2>
          <div className="faq">
            <details>
              <summary>The sign-in code doesn’t arrive</summary>
              <div className="faq__body">
                <p>
                  Check your spam folder, and that you entered the address you
                  bought with: it is the one your receipt was sent to. Still
                  nothing? Email{" "}
                  <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a>.
                </p>
              </div>
            </details>
            <details>
              <summary>I can’t reach the email I bought with</summary>
              <div className="faq__body">
                <p>
                  If the old address still receives mail, sign in to{" "}
                  <a href={PORTAL}>your downloads ↗</a> and change your email
                  address yourself in the portal.
                </p>
                <p>
                  Can’t sign in? Email{" "}
                  <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a> with
                  the address you bought with, roughly when you bought, what you
                  bought, and your Polar receipt or invoice, or its number. We
                  check these against your order before we move it to a new
                  address and get your downloads to you.
                </p>
                <p>
                  Have neither? Send the last four digits of the card you paid
                  with, the billing name and country, what you bought and
                  roughly when. If all of them match the order, we give your
                  downloads to your new address. Never send a full card number.
                </p>
              </div>
            </details>
            <details>
              <summary>An invoice, or your tax ID on it</summary>
              <div className="faq__body">
                <p>
                  Open your order in <a href={PORTAL}>your downloads ↗</a> to
                  download its invoice and receipt. To add a company name, tax
                  ID or billing address, edit the invoice there and Polar makes
                  a new one.
                </p>
              </div>
            </details>
            <details>
              <summary>Ways to pay</summary>
              <div className="faq__body">
                <p>
                  Prices are in US dollars. You can pay by credit or debit card,
                  or with Apple Pay in Safari or Google Pay in Chrome where you
                  have them set up. Depending on where you are, Polar’s checkout
                  may offer other ways too. PayPal isn’t available.
                </p>
              </div>
            </details>
            <details>
              <summary>Buying for someone else</summary>
              <div className="faq__body">
                <p>
                  Enter their email address at checkout instead of yours. A
                  purchase belongs to the address entered there: the receipt
                  goes to it, and they sign in to their downloads with it.
                </p>
              </div>
            </details>
            <details>
              <summary>A question about an order or a payment</summary>
              <div className="faq__body">
                <p>
                  Polar sells on our behalf: it takes the payment, handles sales
                  tax and keeps your downloads, so your receipt comes from
                  Polar. Email{" "}
                  <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a> about
                  any order: we reply within {SUPPORT_REPLY_DAYS} business days.
                </p>
                <p>
                  The <Link href="/terms">terms of sale</Link> say what a
                  purchase includes and what support covers, and{" "}
                  <Link href="/privacy">privacy</Link> what we and Polar keep.
                </p>
              </div>
            </details>
            <details>
              <summary>A refund</summary>
              <div className="faq__body">
                <p>
                  Ask within {REFUND_DAYS} days of buying for a full refund, no
                  questions asked: email{" "}
                  <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a> from
                  the address you bought with and say what you bought.{" "}
                  <Link href="/terms#refunds">How refunds work</Link>.
                </p>
                <p>
                  There is no demo version: the refund is how you try a plugin.
                </p>
              </div>
            </details>
            <details>
              <summary>Single plugins towards {nameOf(BUNDLE)}</summary>
              <div className="faq__body">
                <p>
                  Bought single plugins and want {nameOf(BUNDLE)}? Email{" "}
                  <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a> from
                  the address you bought with, and we send you a code worth what
                  you paid for your single plugins, up to {nameOf(BUNDLE)}’s
                  price. It works once, on {nameOf(BUNDLE)} only, for{" "}
                  {CREDIT_DAYS} days.
                </p>
              </div>
            </details>
            <details>
              <summary>Installing</summary>
              <div className="faq__body">
                <p>
                  The <Link href="/#install">install notes</Link> cover macOS,
                  Windows and Ubuntu, and how to verify a download.
                </p>
              </div>
            </details>
            <details>
              <summary>Pro Tools</summary>
              <div className="faq__body">
                <p>
                  There is no AAX version, the format Pro Tools loads. If you
                  need AAX, tell us at{" "}
                  <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a>.
                </p>
              </div>
            </details>
            <details>
              <summary>A bug or an idea</summary>
              <div className="faq__body">
                <p>
                  <a href={`${STUDIO.repository}/issues`}>
                    Open an issue on GitHub ↗
                  </a>
                  , where the source and its fixes live, or email{" "}
                  <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a>.
                </p>
              </div>
            </details>
            <details>
              <summary>The free plugins</summary>
              <div className="faq__body">
                <p>
                  {free.map((p, index) => (
                    <span key={p.slug}>
                      {index > 0 &&
                        (index === free.length - 1 ? " and " : ", ")}
                      <Link href={pluginPath(p.slug)}>{p.name}</Link>
                    </span>
                  ))}{" "}
                  are free: download them from their pages, with no order or
                  sign-in.
                </p>
              </div>
            </details>
          </div>
        </section>
      </div>
    </div>
  </main>
);

export default SupportPage;
