import type { Metadata } from "next";
import { notFound } from "next/navigation";

import { EXPERIMENTS, STUDIO } from "../../lib/catalog.ts";
import { LAB_NOTES } from "../../lib/lab.ts";
import { pageMeta } from "../../lib/metadata.ts";
import { readExperimentsForPage } from "../../lib/releases.ts";
import EmailSignup from "../email-signup.tsx";
import type { UnlistedProduct } from "../unlisted-products.tsx";
import UnlistedProducts, { releasesOf } from "../unlisted-products.tsx";

export const revalidate = 60;

export const metadata: Metadata = {
  ...pageMeta("/lab"),
  description:
    "Unfinished Human Being Audio plugins: free to download and try, and open source.",
  robots: { index: false },
  title: "Lab",
};

const LabPage = async () => {
  if (EXPERIMENTS.length === 0) {
    notFound();
  }
  const { errors, releases, unavailable } = await readExperimentsForPage();
  const products: UnlistedProduct[] = EXPERIMENTS.map(
    ({ license, name, slug }) => {
      const release = releases.find(({ product }) => product === slug) ?? null;
      return {
        fallback:
          release?.url ??
          (unavailable || errors.has(slug) ? releasesOf(slug) : undefined),
        license,
        name,
        notes: [LAB_NOTES[slug] ?? ""].filter((note) => note.length > 0),
        release,
        slug,
        source: `${STUDIO.repository}/tree/main/products/${slug}`,
      };
    }
  );
  return (
    <UnlistedProducts
      after={<EmailSignup id="lab-signup" />}
      eyebrow="Lab"
      lede="Plugins still being made. They are free and unfinished, with no support, and any of them may change or disappear."
      products={products}
      title="Experiments"
    />
  );
};

export default LabPage;
