import type { Metadata } from "next";
import Link from "next/link";

import { PRODUCTS, STUDIO } from "../../lib/catalog.ts";
import { PAID_PRODUCTS_LISTED } from "../../lib/listing.ts";
import { pageMeta, pluginsPageDescription } from "../../lib/metadata.ts";
import { ALL_FORMATS } from "../../lib/requirements.ts";
import { newLaunches } from "../../lib/storefront.ts";
import {
  breadcrumbTrailJsonLd,
  catalogueJsonLd,
} from "../../lib/structured-data.ts";
import { readReleasesForPage } from "../../server/releases.ts";
import { run } from "../../server/runtime.ts";
import JsonLd from "../json-ld.tsx";
import PluginCatalog from "../plugin-catalog.tsx";
import { CollectionNav } from "./collection-hub.tsx";

export const revalidate = 60;

export const metadata: Metadata = {
  ...pageMeta("/plugins"),
  description: pluginsPageDescription(),
  title: "Plugins",
};

const PluginsPage = async () => {
  const { releases, errors, unavailable } = await run(readReleasesForPage);
  const now = new Date();
  const isNew = new Set(newLaunches(releases, now).map((r) => r.product));
  const freeCount = PRODUCTS.filter((p) => p.tier === "free").length;

  return (
    <main id="main">
      <JsonLd
        data={[
          catalogueJsonLd(PRODUCTS),
          breadcrumbTrailJsonLd([
            { name: "Home", path: "/" },
            { name: "Plugins", path: "/plugins" },
          ]),
        ]}
      />
      <section
        aria-labelledby="plugins-title"
        className="section catalog catalog--page"
      >
        <div className="wrap">
          <div className="section__head">
            <header className="page__head">
              <p className="page__eyebrow mono">Catalogue</p>
              <h1 id="plugins-title">Plugins</h1>
              <p className="page__lede">
                {PAID_PRODUCTS_LISTED
                  ? `${PRODUCTS.length} source-available plugins (${freeCount} free) for macOS, Windows and Ubuntu. ${ALL_FORMATS.join(" · ")}.`
                  : `${PRODUCTS.length} free, source-available plugins for macOS, Windows and Ubuntu. ${ALL_FORMATS.join(" · ")}.`}
              </p>
            </header>
            <Link className="btn btn--quiet" href="/#guide">
              Which one should I get? →
            </Link>
          </div>
          <CollectionNav current="all" />
          {unavailable && (
            <p className="catalog__notice">
              <output>
                GitHub release data is unavailable.{" "}
                <a href={`${STUDIO.repository}/releases`}>
                  See releases on GitHub.
                </a>
              </output>
            </p>
          )}
          <PluginCatalog
            errors={errors}
            headingLevel="h2"
            isNew={isNew}
            releases={releases}
            showFilter={false}
            showLinks
            unavailable={unavailable}
          />
        </div>
      </section>
    </main>
  );
};

export default PluginsPage;
