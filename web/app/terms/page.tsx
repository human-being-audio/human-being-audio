import type { Metadata } from "next";
import Link from "next/link";

import { PRODUCTS, STUDIO } from "../../lib/catalog.ts";
import {
  COPYRIGHT,
  formatDate,
  NEXT_EDITION_PROMISE,
  POLAR_BUYER_TERMS,
  policyHistory,
  PRICE_PROMISE,
  REFUND_DAYS,
  SUPPORT_REPLY_DAYS,
  THIRD_PARTY_NOTICES,
  TRADEMARKS,
  UPDATED,
} from "../../lib/legal.ts";
import { pageMeta } from "../../lib/metadata.ts";
import {
  BUNDLE,
  EDITION,
  nameOf,
  PORTAL,
  SUPPORT_EMAIL,
} from "../../lib/store.ts";

export const metadata: Metadata = {
  ...pageMeta("/terms"),
  description: `What you get when you buy a Human Being Audio plugin: signed installers, updates, support, a full refund within ${REFUND_DAYS} days, and the open-source license.`,
  title: "Terms of sale",
};

// The plug-ins studio.json licenses under the GPL rather than the AGPL.
const gpl = new Intl.ListFormat("en").format(
  PRODUCTS.filter(({ slug }) =>
    STUDIO.products[slug].license.startsWith("GPL-")
  ).map(({ name }) => name)
);

// The license section may only describe the AGPL, never narrow it: AGPL section 10 forbids
// adding restrictions to the rights it grants, and the names are TRADEMARKS.md's business.
const TermsPage = () => {
  const email = <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a>;
  return (
    <main className="page" id="main">
      <div className="wrap">
        <article aria-labelledby="terms-title" className="prose">
          <header className="page__head">
            <p className="page__eyebrow mono">Terms of sale</p>
            <h1 id="terms-title">Terms of sale</h1>
            <p className="page__lede">
              What you get when you buy our plugins, refunds, support, and what
              you may do with the software.
            </p>
            <p className="muted">
              Last updated{" "}
              <time dateTime={UPDATED.terms}>{formatDate(UPDATED.terms)}</time>.
              Written in plain English: nothing here takes away rights the law
              gives you as a buyer.
            </p>
          </header>

          <section aria-labelledby="seller-title" id="seller">
            <h2 id="seller-title">Who sells to you</h2>
            <p>
              Polar is the merchant of record for our store. When you buy, you
              buy from Polar, which sells the plugins on behalf of{" "}
              {STUDIO.publisher}: it takes the payment, charges any sales tax or
              VAT, sends your receipt and keeps your downloads.{" "}
              <a href={POLAR_BUYER_TERMS}>Polar’s buyer terms ↗</a> cover the
              payment. This page covers what {STUDIO.publisher} promises you.
            </p>
          </section>

          <section aria-labelledby="purchase-title" id="purchase">
            <h2 id="purchase-title">What you get</h2>
            <p>
              The source code is free for everyone on GitHub. Buying gets you
              what it takes to use it without building it yourself:
            </p>
            <ul>
              <li>
                the signed installers for macOS, Windows and Linux (Ubuntu), in{" "}
                <a href={PORTAL}>your downloads ↗</a>;
              </li>
              <li>
                every update we release to what you bought, for good: a single
                plugin’s updates, or for {nameOf(BUNDLE)}, updates to every
                plugin in it, including those released during {EDITION};
              </li>
              <li>
                <a href="#support">support</a> by email.
              </li>
            </ul>
            <p>
              Prices are in US dollars and paid once: there is no subscription.{" "}
              {PRICE_PROMISE} {NEXT_EDITION_PROMISE}
            </p>
            <p>
              We can’t promise how many updates there will be or for how long,
              only that every one we release is yours. Nothing checks a license,
              so the plugins you install keep working, and if we ever stopped
              making updates, the source would stay public for anyone to keep
              building.
            </p>
          </section>

          <section aria-labelledby="support-title" id="support">
            <h2 id="support-title">Support</h2>
            <p>
              Email {email}. We reply within {SUPPORT_REPLY_DAYS} business days.
              Support covers:
            </p>
            <ul>
              <li>
                getting your downloads, and anything about your order or
                payment;
              </li>
              <li>
                installing and running the plugins on the systems the{" "}
                <Link href="/#install">install notes</Link> list;
              </li>
              <li>
                bugs: we look into every report and fix what we can reproduce in
                an update.
              </li>
            </ul>
            <p>
              It doesn’t cover lessons in sound design or production, help with
              your host beyond using our plugins in it, or builds made by anyone
              else. Bug reports and ideas are also welcome on{" "}
              <a href={`${STUDIO.repository}/issues`}>GitHub ↗</a>. More help is
              on the <Link href="/support">Support</Link> page.
            </p>
          </section>

          <section aria-labelledby="refunds-title" id="refunds">
            <h2 id="refunds-title">Refunds</h2>
            <p>
              If you’re not happy, for any reason, ask within {REFUND_DAYS} days
              of buying and you get a full refund. No questions asked.
            </p>
            <p>
              To ask, email {email} from the address you bought with, or tell us
              that address, and say what you bought. Polar refunds the card or
              account you paid with; your bank decides how soon it shows.
            </p>
            <p>
              A refunded order no longer gets updates or support. We won’t ask
              you to uninstall anything: the license on the software can’t be
              taken back, just as with the source anyone can download.
            </p>
            <p>
              After {REFUND_DAYS} days, still write if something went wrong with
              an order, such as a double charge or a purchase that never
              arrived, and we’ll put it right.
            </p>
          </section>

          <section aria-labelledby="license-title" id="license">
            <h2 id="license-title">The license</h2>
            <p>
              The plugins are free software. Every paid plugin’s source is under
              the GNU Affero General Public License, version 3 or later
              (AGPL-3.0), as are the free ones except {gpl}, which is under the
              GNU General Public License, version 3 or later. The JUCE framework
              they’re built on is used under its AGPLv3 option.
            </p>
            <p>
              That license is the only one the software comes with. Buying adds
              no terms to it, and nothing here limits it: the AGPL forbids that.
              In plain terms, you may:
            </p>
            <ul>
              <li>use the plugins for anything, including commercial music;</li>
              <li>install them on as many computers as you like;</li>
              <li>study and change the source;</li>
              <li>
                share copies, changed or not, for free or for a fee, under the
                same license and with the source.
              </li>
            </ul>
            <p>
              Each plugin’s <code>LICENSE</code> file on{" "}
              <a href={STUDIO.repository}>GitHub ↗</a> has the full text. As it
              says, the software itself comes with no warranty; the support and
              refunds above are how we stand behind what you buy.
            </p>
            <p>
              The plugins are copyright {COPYRIGHT}, the studio’s founder, and
              are built on other people’s open-source software. Each installer
              puts those projects’ licenses beside the plugin’s own, in{" "}
              <a href={THIRD_PARTY_NOTICES}>
                <code>THIRD-PARTY-NOTICES.txt</code> ↗
              </a>
              .
            </p>
            <p>
              The names and logo are a separate matter. Our{" "}
              <a href={TRADEMARKS}>trademark policy ↗</a> lets you say what your
              work is based on, but asks that a build of a paid plugin you
              share, or any changed build, carries a name of its own, so nobody
              mistakes it for ours.
            </p>
          </section>

          <section aria-labelledby="changes-title" id="changes">
            <h2 id="changes-title">Changes</h2>
            <p>
              When these terms change, so does the date at the top, and a
              purchase keeps the terms it was made under. Every earlier version
              is in{" "}
              <a href={policyHistory("terms")}>
                the site’s history on GitHub ↗
              </a>
              . What the site and the plugins collect is on the{" "}
              <Link href="/privacy">privacy</Link> page.
            </p>
          </section>
        </article>
      </div>
    </main>
  );
};

export default TermsPage;
