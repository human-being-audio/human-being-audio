import type { Metadata } from "next";
import { notFound } from "next/navigation";

import { EXPERIMENTS, STUDIO } from "../../lib/catalog.ts";
import { LAB_MEDIA, LAB_NOTES } from "../../lib/lab.ts";
import { pageMeta } from "../../lib/metadata.ts";
import { readExperimentsForPage } from "../../lib/releases.ts";
import EmailSignup from "../email-signup.tsx";
import type { UnlistedProduct } from "../unlisted-products.tsx";
import UnlistedProducts, { releasesOf } from "../unlisted-products.tsx";

export const revalidate = 60;

export const metadata: Metadata = {
  ...pageMeta("/lab"),
  description:
    "Free experimental plugins from Human Being Audio. Try Afterbar for AI audio-to-MIDI transcription and composition.",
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
        media: LAB_MEDIA[slug],
        notes: [
          LAB_NOTES[slug] ?? "",
          ...(slug === "afterbar"
            ? [
                "Try the example offline. Analysis and generation send your selected audio, MIDI and instructions to OpenAI. You need your own OpenAI API key and pay for API usage. Check the estimate before sending.",
              ]
            : []),
        ].filter(Boolean),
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
      lede="Experimental plugins are free to try and can change or disappear at any time. Features and presets may change. Saved projects may stop opening. There’s no guarantee they’ll work. Keep your originals and export any MIDI you want to keep."
      products={products}
      title="Experiments"
    />
  );
};

export default LabPage;
