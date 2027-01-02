import type { Metadata } from "next";
import Link from "next/link";

import { PRODUCTS, STUDIO } from "../../lib/catalog.ts";
import {
  INTRO_PRICE,
  INTRO_PRICE_KEEPS,
  REFUND_DAYS,
  SUPPORT_REPLY_DAYS,
} from "../../lib/legal.ts";
import { PAID_PRODUCTS_LISTED } from "../../lib/listing.ts";
import { pageMeta } from "../../lib/metadata.ts";
import {
  CLAP_FOLDERS,
  HOST_VERIFICATION,
  PRO_TOOLS_ANSWER,
  TROUBLESHOOTING_PATH,
} from "../../lib/requirements.ts";
import {
  BUNDLE,
  CREDIT_DAYS,
  EDITION,
  nameOf,
  PORTAL,
  SUPPORT_EMAIL,
} from "../../lib/store.ts";
import type { FaqItem } from "../../lib/structured-data.ts";
import {
  contactPageJsonLd,
  faqJsonLd,
  pluginPath,
} from "../../lib/structured-data.ts";
import EmailSignup from "../email-signup.tsx";
import JsonLd from "../json-ld.tsx";

export const metadata: Metadata = {
  ...pageMeta("/support"),
  description:
    "Get the plugins you bought and their updates, install help, and how to reach Human Being Audio.",
  title: "Support",
};

const SUPPORT_DESCRIPTION =
  typeof metadata.description === "string" ? metadata.description : "";

const SUPPORT_TROUBLESHOOTING_FAQ: readonly FaqItem[] = [
  {
    answer:
      "Quit your host completely before running an installer, then reopen it and run a plugin rescan (in Ableton Live hold Option on macOS or Alt on Windows while clicking Rescan; in Logic Pro click Reset & Rescan Selection; in REAPER use Preferences → Plug-ins → Re-scan; in Bitwig Studio, FL Studio and Cubase scan the default system VST3/CLAP folders).",
    question: "Rescan plugins after installing",
  },
  {
    answer:
      "Quit Logic Pro completely, restart your Mac or run `killall -9 AudioComponentRegistrar` in Terminal, then reopen Logic Pro and use Settings → Plug-In Manager → Reset & Rescan Selection if needed.",
    question: "Reset Logic Pro’s Audio Unit cache (macOS)",
  },
  {
    answer:
      "Every Windows installer is digitally signed. Compare the installer's SHA-256 checksum against Files and checksums on the plugin's page, then click More info, confirm the signed publisher, and click Run anyway.",
    question: "Windows SmartScreen warning",
  },
  {
    answer:
      "Our plugin editors draw with Vulkan on Ubuntu (Afterbar’s doesn’t). Run `vulkaninfo --summary` to confirm a working Vulkan ICD driver is installed (for example `mesa-vulkan-drivers` on AMD/Intel or the matching NVIDIA Vulkan driver), then restart your host.",
    question: "Missing Vulkan driver or blank editor on Ubuntu",
  },
  {
    answer: `Installers place CLAP bundles in ${CLAP_FOLDERS.map(({ paths, platform }) => `${platform}: ${paths.join(" or ")}`).join("; ")}. Bitwig Studio, REAPER, FL Studio and Studio One load CLAP natively; Ableton Live and Logic Pro use VST3 or Audio Unit (macOS).`,
    question: "Where hosts look for CLAP plugins",
  },
];

const free = PRODUCTS.filter((p) => p.tier === "free");
const bundleStem = `${STUDIO.publisher} ${nameOf(BUNDLE)}`.replaceAll(" ", "-");

const SupportPage = () => (
  <main className="page" id="main">
    <JsonLd
      data={[
        contactPageJsonLd(SUPPORT_EMAIL, SUPPORT_DESCRIPTION),
        faqJsonLd(SUPPORT_TROUBLESHOOTING_FAQ),
      ]}
    />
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
          {PAID_PRODUCTS_LISTED && (
            <p>
              {INTRO_PRICE} {INTRO_PRICE_KEEPS}
            </p>
          )}
        </section>

        <section aria-labelledby="updates-title" id="updates">
          <h2 id="updates-title">Updates and older installers</h2>
          <p>
            New versions appear at the top of your order when they are released.
            Your order in <a href={PORTAL}>your downloads ↗</a> keeps both the
            newest release and the version right before it ready to download, so
            you can roll back immediately if a new build misbehaves. File names
            carry the version: download the one you want and run the installer
            over the previous copy.
          </p>
          <p>
            Need a paid installer older than the two in your portal? Check the
            product’s dated version history for the version number and email{" "}
            <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a> from the
            address you bought with. Older installers for every free plugin stay
            directly downloadable from its GitHub releases, linked from its
            version history page. The <Link href="/#notes">release notes</Link>{" "}
            say what changed.
          </p>
          <EmailSignup id="updates-signup" />
        </section>

        <section aria-labelledby="troubleshooting-title" id="troubleshooting">
          <h2 id="troubleshooting-title">
            A plugin doesn’t show up in my host
          </h2>
          <p className="muted">
            Most missing-plugin issues come down to host cache, OS security
            prompts, graphics drivers, or CLAP folder paths.
          </p>
          <div className="faq">
            <details>
              <summary>Rescan plugins after installing</summary>
              <div className="faq__body">
                <p>
                  Quit your host completely before running an installer, then
                  reopen it and run a plugin rescan:
                </p>
                <ul>
                  <li>
                    <b>Ableton Live</b>: Settings → Plug-Ins → confirm the
                    system VST3 and Audio Unit folders are on, then press Rescan
                    (hold Option on macOS or Alt on Windows while clicking
                    Rescan for a full rescan).
                  </li>
                  <li>
                    <b>Logic Pro</b>: Settings → Plug-In Manager → select the
                    plugin and click Reset &amp; Rescan Selection.
                  </li>
                  <li>
                    <b>REAPER</b>: Preferences → Plug-ins → VST (and CLAP) →
                    Re-scan.
                  </li>
                  <li>
                    <b>Bitwig Studio, FL Studio &amp; Cubase</b>: open the
                    plugin manager and trigger a scan of the default system
                    VST3/CLAP folders.
                  </li>
                </ul>
                <p>
                  For exact install and uninstall paths on macOS, Windows and
                  Ubuntu, see the <Link href="/#install">install notes</Link>.
                </p>
              </div>
            </details>
            <details>
              <summary>Reset Logic Pro’s Audio Unit cache (macOS)</summary>
              <div className="faq__body">
                <p>
                  macOS caches Audio Unit registrations in{" "}
                  <code>AudioComponentRegistrar</code>. After installing or
                  updating a plugin, Logic Pro or GarageBand may not see the new
                  component until the registrar restarts:
                </p>
                <ol>
                  <li>Quit Logic Pro completely.</li>
                  <li>
                    Restart your Mac, or open Terminal and run{" "}
                    <code>killall -9 AudioComponentRegistrar</code>.
                  </li>
                  <li>
                    Reopen Logic Pro. If a plugin still fails validation, open
                    Settings → Plug-In Manager, highlight the plugin, and click
                    Reset &amp; Rescan Selection.
                  </li>
                </ol>
              </div>
            </details>
            <details>
              <summary>Windows SmartScreen warning</summary>
              <div className="faq__body">
                <p>
                  Every Windows installer is digitally signed. Right after a new
                  version ships, Microsoft Defender SmartScreen can still warn
                  while reputation builds for the new file:
                </p>
                <ol>
                  <li>
                    Compare the installer’s SHA-256 checksum against{" "}
                    <b>Files and checksums</b> on the plugin’s page.
                  </li>
                  <li>
                    In the SmartScreen prompt, click <b>More info</b>, confirm
                    the signed publisher, and click <b>Run anyway</b>.
                  </li>
                </ol>
              </div>
            </details>
            <details>
              <summary>Missing Vulkan driver or blank editor on Ubuntu</summary>
              <div className="faq__body">
                <p>
                  Our plugin editors draw with Vulkan on Ubuntu (Afterbar’s
                  doesn’t). If the plugin loads as audio but the window opens
                  blank or fails to open, check that a working Vulkan ICD driver
                  is installed for your GPU:
                </p>
                <pre>
                  <code>vulkaninfo --summary</code>
                </pre>
                <p>
                  Install the Vulkan driver package for your GPU (for example{" "}
                  <code>mesa-vulkan-drivers</code> on AMD/Intel or the matching
                  NVIDIA Vulkan driver), then restart your host. Check the
                  system library requirements under <b>Install and verify</b> on
                  the plugin’s page if the bundle refuses to load at all.
                </p>
              </div>
            </details>
            <details>
              <summary>Where hosts look for CLAP plugins</summary>
              <div className="faq__body">
                <p>
                  Our installers place CLAP bundles in each platform’s standard
                  CLAP folder:
                </p>
                <ul>
                  {CLAP_FOLDERS.map(({ platform, paths }) => (
                    <li key={platform}>
                      <b>{platform}</b>:{" "}
                      {paths.map((folder, index) => (
                        <span key={folder}>
                          {index > 0 && " or "}
                          <code>{folder}</code>
                        </span>
                      ))}
                    </li>
                  ))}
                </ul>
                <p>
                  Hosts that load CLAP natively include Bitwig Studio, REAPER,
                  FL Studio and Studio One. Ableton Live and Logic Pro do not
                  load CLAP yet — use VST3 or Audio Unit (macOS) there.
                </p>
              </div>
            </details>
          </div>
        </section>

        <section aria-labelledby="hosts-title" id="hosts">
          <h2 id="hosts-title">Tested hosts and release validation</h2>
          <p>
            Every release runs automated format validation across macOS, Windows
            and Ubuntu before it ships, and most of our editor footage is
            recorded directly in Ableton Live 12 on macOS. Other VST3, Audio
            Unit and CLAP hosts rely on spec compliance and these automated
            checks:
          </p>
          <div className="hosts-table__wrap">
            <table className="hosts-table">
              <thead>
                <tr>
                  <th scope="col">Check</th>
                  <th scope="col">Target</th>
                  <th scope="col">What runs</th>
                </tr>
              </thead>
              <tbody>
                {HOST_VERIFICATION.map(({ scope, target, detail }) => (
                  <tr key={scope}>
                    <td>{scope}</td>
                    <td className="mono">{target}</td>
                    <td>{detail}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
          <p className="muted">
            Running into a host-specific quirk? Email{" "}
            <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a> or{" "}
            <a href={`${STUDIO.repository}/issues`}>
              open an issue on GitHub ↗
            </a>
            . Paid plugins carry our {REFUND_DAYS}-day full refund.
          </p>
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
            {PAID_PRODUCTS_LISTED && (
              <details>
                <summary>Single plugins towards {nameOf(BUNDLE)}</summary>
                <div className="faq__body">
                  <p>
                    Bought single plugins and want {nameOf(BUNDLE)}? Email{" "}
                    <a href={`mailto:${SUPPORT_EMAIL}`}>{SUPPORT_EMAIL}</a> from
                    the address you bought with, and we send you a code worth
                    what you paid for your single plugins, up to{" "}
                    {nameOf(BUNDLE)}’s price. It works once, on {nameOf(BUNDLE)}{" "}
                    only, for {CREDIT_DAYS} days.
                  </p>
                </div>
              </details>
            )}
            <details>
              <summary>Installing</summary>
              <div className="faq__body">
                <p>
                  The <Link href="/#install">install notes</Link> cover macOS,
                  Windows and Ubuntu, and how to verify a download. If a plugin
                  doesn’t appear in your host, see{" "}
                  <a href={TROUBLESHOOTING_PATH}>troubleshooting above</a>.
                </p>
              </div>
            </details>
            <details>
              <summary>Pro Tools</summary>
              <div className="faq__body">
                <p>{PRO_TOOLS_ANSWER}</p>
                <p>
                  If the plugin is missing, check for its{" "}
                  <code>.aaxplugin</code> folder in the system Avid Plug-Ins
                  directory.
                </p>
                <ul>
                  <li>
                    macOS{" "}
                    <code>
                      /Library/Application Support/Avid/Audio/Plug-Ins
                    </code>
                  </li>
                  <li>
                    Windows{" "}
                    <code>
                      C:\Program Files\Common Files\Avid\Audio\Plug-Ins
                    </code>
                  </li>
                </ul>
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
