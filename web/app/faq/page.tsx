import type { Metadata } from "next";
import Link from "next/link";
import type { ReactNode } from "react";

import { PLATFORMS, PRODUCTS, STUDIO } from "../../lib/catalog.ts";
import { FAQ_PATH, formatList } from "../../lib/faq.ts";
import {
  INTRO_PRICE,
  INTRO_PRICE_KEEPS,
  NEXT_EDITION_PROMISE,
  POLAR_BUYER_TERMS,
  PRICE_PROMISE,
  REFUND_DAYS,
  REFUND_PROMISE,
  SUPPORT_REPLY_DAYS,
  TRADEMARKS,
} from "../../lib/legal.ts";
import { PAID_PRODUCTS_LISTED } from "../../lib/listing.ts";
import { pageMeta } from "../../lib/metadata.ts";
import {
  ALL_FORMATS,
  formatNames,
  HOST_VERIFICATION,
  TROUBLESHOOTING_PATH,
} from "../../lib/requirements.ts";
import {
  BUNDLE,
  CREDIT_DAYS,
  EDITION,
  formatPrice,
  nameOf,
  PAID_SLUGS,
  PLUGIN_PRICE,
  PORTAL,
  priceOf,
  SUPPORT_EMAIL,
} from "../../lib/store.ts";
import type { FaqItem } from "../../lib/structured-data.ts";
import { faqJsonLd } from "../../lib/structured-data.ts";
import JsonLd from "../json-ld.tsx";

export const metadata: Metadata = {
  ...pageMeta(FAQ_PATH),
  description:
    "What you get when you buy a Human Being Audio plugin, how long updates last, refunds, licenses, payment and support.",
  title: "Questions before buying",
};

const free = new Intl.ListFormat("en").format(
  PRODUCTS.filter((p) => p.tier === "free").map((p) => p.name)
);

const pluginFormats = formatNames(
  ALL_FORMATS.filter((f) => f !== "Standalone")
).replace("Audio Unit", "Audio Units on macOS");

interface QuestionProps {
  id: string;
  question: string;
  children: ReactNode;
}

const Question = ({ id, question, children }: QuestionProps) => (
  <section aria-labelledby={`${id}-title`} id={id}>
    <h2 id={`${id}-title`}>{question}</h2>
    {children}
  </section>
);

const faqSchemaItems = (bundle: string): FaqItem[] => [
  {
    answer: `The signed installers for ${PLATFORMS.macos} (${formatList("macos")}), ${PLATFORMS.windows} (${formatList("windows")}) and ${PLATFORMS.linux} (${formatList("linux")}), every update we release to what you bought, and support by email. One purchase covers all three platforms.`,
    question: "What do I get?",
  },
  {
    answer: `No. There is no AAX version, the format Pro Tools loads. The plugins target ${pluginFormats}, and each plugin also comes as a standalone app. If you need AAX, tell us at ${SUPPORT_EMAIL}.`,
    question: "Does it work in Pro Tools?",
  },
  {
    answer: `We record every product's editor footage directly in Ableton Live 12 on macOS, and every release runs automated format checks (${HOST_VERIFICATION.map(({ scope }) => scope).join(", ")}) on macOS, Windows and Ubuntu before it ships. Other VST3, Audio Unit and CLAP hosts rely on spec compliance and these validators.`,
    question: "Which hosts are tested?",
  },
  {
    answer: PAID_PRODUCTS_LISTED
      ? `For good. Buy a plugin and you get every update we release for it. Prices are paid once: there is no subscription. ${bundle} is every paid plugin so far and every one released in ${EDITION}, at an introductory ${formatPrice(priceOf(BUNDLE))}. Each of the ${PAID_SLUGS.length} paid plugins is also ${formatPrice(PLUGIN_PRICE)} on its own. ${NEXT_EDITION_PROMISE}`
      : "For good. Buy a plugin and you get every update we release for it. Prices are paid once: there is no subscription.",
    question: "How long do updates last?",
  },
  ...(PAID_PRODUCTS_LISTED
    ? [
        {
          answer: `Yes. Email ${SUPPORT_EMAIL} from the address you bought with, and we send you a code worth what you paid for your single plugins, up to ${bundle}'s price. It works once, on ${bundle} only, for ${CREDIT_DAYS} days.`,
          question: `I bought single plugins. Do they count towards ${bundle}?`,
        },
        {
          answer: PRICE_PROMISE,
          question: "Do you have sales?",
        },
        {
          answer: `Yes. ${INTRO_PRICE} ${INTRO_PRICE_KEEPS}`,
          question: "Will the bundle price go up?",
        },
      ]
    : []),
  {
    answer: `The source is public on GitHub under the PolyForm Noncommercial License 1.0.0 for personal, educational and non-commercial builds (and ${free} are free to download). Buying gets you the signed installers for all three platforms, a perpetual commercial audio production license, every update we release, and support.`,
    question: "The source is public. Why buy?",
  },
  {
    answer:
      "As many computers as you like. There is no license key, no activation, no iLok and no account to set up. Our instruments and effects work offline. Afterbar can be tried offline, while AI analysis and generation require an internet connection and your own OpenAI API key.",
    question: "How many computers can I install it on? Is there a license key?",
  },
  {
    answer:
      "Official paid installers are licensed for your own computers and commercial audio production — please don't redistribute or resell them. The source code of every paid plugin is under the PolyForm Noncommercial License 1.0.0. Livecut Redux remains free software under the GPL-3.0-or-later.",
    question: "Can I share it?",
  },
  {
    answer: `There is no demo version: the refund is how you try one. Buy it, and if it isn't for you, ask within ${REFUND_DAYS} days for a full refund, no questions asked.`,
    question: "Can I try a plugin before buying?",
  },
  {
    answer: REFUND_PROMISE,
    question: "Can I get a refund?",
  },
  {
    answer:
      "Polar is the merchant of record for our store. It takes the payment, charges any sales tax or VAT, and sends your receipt. Prices are in US dollars. You can pay by credit or debit card, Apple Pay in Safari or Google Pay in Chrome; PayPal isn't available.",
    question: "How do I pay, and what about tax?",
  },
  {
    answer: `Email ${SUPPORT_EMAIL}. We reply within ${SUPPORT_REPLY_DAYS} business days. Support covers your downloads and order, installing and running the plugins, and bugs.`,
    question: "How do I get help?",
  },
];

// Every answer restates the terms of sale, privacy, support or the store, never more: a question
// those don't settle stays off this page until they do.
const FaqPage = () => {
  const email = <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a>;
  const bundle = nameOf(BUNDLE);
  return (
    <main className="page" id="main">
      <JsonLd data={faqJsonLd(faqSchemaItems(bundle))} />
      <div className="wrap">
        <article aria-labelledby="faq-title" className="prose">
          <header className="page__head">
            <p className="page__eyebrow mono">Before you buy</p>
            <h1 id="faq-title">Questions before buying</h1>
            <p className="page__lede">
              What you get, how long it lasts, and what you can do with it. The{" "}
              <Link href="/terms">terms of sale</Link> are the full version.
            </p>
          </header>

          <Question id="what-you-get" question="What do I get?">
            <p>
              The signed installers for macOS, Windows and Linux, every update
              we release to what you bought, and support by email. One purchase
              covers all three platforms:
            </p>
            <ul>
              <li>
                <b>{PLATFORMS.macos}</b>: {formatList("macos")}, in one signed,
                notarized installer;
              </li>
              <li>
                <b>{PLATFORMS.windows}</b>: {formatList("windows")}, in one
                signed installer;
              </li>
              <li>
                <b>{PLATFORMS.linux}</b>: {formatList("linux")}, in an archive.
              </li>
            </ul>
            <p>
              The <Link href="/#install">install notes</Link> say where each
              goes and what each system needs.
            </p>
          </Question>

          <Question id="pro-tools" question="Does it work in Pro Tools?">
            <p>
              No. There is no AAX version, the format Pro Tools loads. The
              plugins target {pluginFormats}, and each plugin also comes as a
              standalone app. If you need AAX, tell us at {email}.
            </p>
          </Question>

          <Question id="hosts" question="Which hosts are tested?">
            <p>
              We record every product’s editor footage directly in{" "}
              <b>Ableton Live 12 on macOS</b>, and every release runs automated
              format checks on macOS, Windows and Ubuntu before it ships:
            </p>
            <ul>
              {HOST_VERIFICATION.map(({ scope, detail }) => (
                <li key={scope}>
                  <b>{scope}</b>: {detail}
                </li>
              ))}
            </ul>
            <p>
              Other VST3, Audio Unit and CLAP hosts (such as Logic Pro, REAPER,
              Bitwig Studio, Cubase, FL Studio and Studio One) are not manually
              checked before each release and rely on spec compliance and the
              validators above. If a plugin doesn’t show up in your host, see{" "}
              <Link href={TROUBLESHOOTING_PATH}>host troubleshooting</Link>.
            </p>
          </Question>

          <Question id="updates" question="How long do updates last?">
            <p>
              For good. Buy a plugin and you get every update we release for it.
              Prices are paid once: there is no subscription.
            </p>
            {PAID_PRODUCTS_LISTED && (
              <>
                <p>
                  {bundle} is every paid plugin so far and every one released in{" "}
                  {EDITION}, at an introductory {formatPrice(priceOf(BUNDLE))}.
                  You keep it, and every update we release to the plugins in it,
                  for good. A plugin first released after {EDITION} isn’t part
                  of it. Each of the {PAID_SLUGS.length} paid plugins is also{" "}
                  {formatPrice(PLUGIN_PRICE)} on its own.
                </p>
                <p>{NEXT_EDITION_PROMISE}</p>
              </>
            )}
          </Question>

          {PAID_PRODUCTS_LISTED && (
            <>
              <Question
                id="credit"
                question={`I bought single plugins. Do they count towards ${bundle}?`}
              >
                <p>
                  Yes. Email {email} from the address you bought with, and we
                  send you a code worth what you paid for your single plugins,
                  up to {bundle}’s price. It works once, on {bundle} only, for{" "}
                  {CREDIT_DAYS} days.
                </p>
              </Question>

              <Question id="sales" question="Do you have sales?">
                <p>{PRICE_PROMISE}</p>
              </Question>

              <Question
                id="bundle-price"
                question="Will the bundle price go up?"
              >
                <p>
                  Yes. {INTRO_PRICE} {INTRO_PRICE_KEEPS}
                </p>
              </Question>
            </>
          )}

          <Question id="source" question="The source is public. Why buy?">
            <p>
              The source is public on <a href={STUDIO.repository}>GitHub ↗</a>{" "}
              under the PolyForm Noncommercial License 1.0.0 for personal,
              educational and non-commercial builds (and {free} are free to
              download). Buying gets you the signed installers for all three
              platforms, a perpetual commercial audio production license, every
              update we release, and support.
            </p>
          </Question>

          <Question
            id="computers"
            question="How many computers can I install it on? Is there a license key?"
          >
            <p>
              As many computers as you like. There is no license key, no
              activation, no iLok and no account to set up.
            </p>
            <p>
              Our instruments and effects work offline. Afterbar is an
              experimental composer. You can try it offline, but AI analysis and
              generation require an internet connection and your own OpenAI API
              key. OpenAI charges for usage. Your downloads stay in Polar’s
              customer portal, where you sign in with your email and a code
              Polar sends. The <Link href="/privacy#plugins">privacy page</Link>{" "}
              explains what Afterbar sends when you make a request.
            </p>
          </Question>

          <Question id="sharing" question="Can I share it?">
            <p>
              Official paid installers are licensed for your own computers and
              commercial audio production — please don’t redistribute or resell
              them. The source code of every paid plugin is under the PolyForm
              Noncommercial License 1.0.0: you may study, modify and share
              source copies for non-commercial purposes with the license and
              notices intact, but commercial redistribution or cloning of the
              software is not allowed. Livecut Redux remains free software under
              the GPL-3.0-or-later.{" "}
              <Link href="/terms#license">The license in plain terms</Link>.
            </p>
            <p>
              The names and logo are separate. Our{" "}
              <a href={TRADEMARKS}>trademark policy ↗</a> asks that any
              permitted build you share of a paid plugin, or any changed build,
              carries a name of its own.
            </p>
          </Question>

          <Question id="trial" question="Can I try a plugin before buying?">
            <p>
              There is no demo version: the refund is how you try one. Buy it,
              and if it isn’t for you, ask within {REFUND_DAYS} days for a full
              refund, no questions asked.
            </p>
          </Question>

          <Question id="refunds" question="Can I get a refund?">
            <p>
              {REFUND_PROMISE}{" "}
              <Link href="/terms#refunds">How refunds work</Link>.
            </p>
          </Question>

          <Question id="payment" question="How do I pay, and what about tax?">
            <p>
              Polar is the merchant of record for our store. It takes the
              payment, charges any sales tax or VAT, and sends your receipt.
              Prices are in US dollars.{" "}
              <a href={POLAR_BUYER_TERMS}>Polar’s buyer terms ↗</a> cover the
              payment, and we never see your card details.
            </p>
            <p>
              You can pay by credit or debit card, or with Apple Pay in Safari
              or Google Pay in Chrome where you have them set up. Depending on
              where you are, Polar’s checkout may offer other ways too. PayPal
              isn’t available.
            </p>
            <p>
              Your invoice is on your order in{" "}
              <a href={PORTAL}>your downloads ↗</a>, where you can add a company
              name, tax ID or billing address to it.
            </p>
          </Question>

          <Question id="support" question="How do I get help?">
            <p>
              Email {email}. We reply within {SUPPORT_REPLY_DAYS} business days.
              Support covers your downloads and order, installing and running
              the plugins, and bugs.{" "}
              <Link href="/terms#support">What support covers</Link>. Bug
              reports and ideas are also welcome on{" "}
              <a href={`${STUDIO.repository}/issues`}>GitHub ↗</a>.
            </p>
          </Question>
        </article>
      </div>
    </main>
  );
};

export default FaqPage;
