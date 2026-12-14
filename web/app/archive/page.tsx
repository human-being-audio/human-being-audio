import type { Metadata } from "next";

import { ARCHIVE, STUDIO } from "../../lib/catalog.ts";
import type { ArchivedProduct } from "../../lib/catalog.ts";
import { formatDate } from "../../lib/legal.ts";
import { pageMeta } from "../../lib/metadata.ts";
import { RELEASE_TAG } from "../../lib/releases.ts";
import { readFinalReleasesForPage } from "../../server/releases.ts";
import { run } from "../../server/runtime.ts";
import type { UnlistedProduct } from "../unlisted-products.tsx";
import UnlistedProducts from "../unlisted-products.tsx";

export const revalidate = 60;

export const metadata: Metadata = {
  ...pageMeta("/archive"),
  description:
    "Human Being Audio plugins that are no longer made: their final versions, free, and their source.",
  robots: { index: false },
  title: "Archive",
};

const notes = ({
  companions,
  finalRelease,
  retired,
}: ArchivedProduct): string[] => {
  const version = RELEASE_TAG.exec(finalRelease)?.groups?.version ?? "";
  const found = [
    `Retired on ${formatDate(retired)}. Its final version, ${version}, is free, with no updates and no support.`,
  ];
  if (companions.length > 0) {
    found.push(
      `Its installers include ${new Intl.ListFormat("en").format(companions)}.`
    );
  }
  return found;
};

const ArchivePage = async () => {
  const releases = await run(readFinalReleasesForPage(ARCHIVE));
  const products: UnlistedProduct[] = ARCHIVE.map((product, index) => {
    const release = releases[index] ?? null;
    return {
      fallback: `${STUDIO.repository}/releases/tag/${product.finalRelease}`,
      license: product.license,
      name: product.name,
      notes: notes(product),
      release,
      slug: product.slug,
      source: `${STUDIO.repository}/tree/${product.finalRelease}/products/${product.slug}`,
    };
  });
  return (
    <UnlistedProducts
      eyebrow="Archive"
      lede="Plugins we no longer make. Each one’s final version is free, and its source is on GitHub."
      products={products}
      title="Retired plugins"
    />
  );
};

export default ArchivePage;
