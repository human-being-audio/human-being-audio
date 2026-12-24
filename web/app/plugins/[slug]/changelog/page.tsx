import type { Metadata } from "next";
import Link from "next/link";
import { notFound } from "next/navigation";
import type { CSSProperties, ReactNode } from "react";
import { isValidElement } from "react";
import type { Components } from "react-markdown";
import Markdown from "react-markdown";
import remarkGfm from "remark-gfm";

import type { ProductSlug } from "../../../../lib/catalog.ts";
import {
  PRODUCT_SLUGS,
  PRODUCTS_BY_SLUG,
  isProductSlug,
  STUDIO,
} from "../../../../lib/catalog.ts";
import { readProductChangelog } from "../../../../lib/changelog-fs.ts";
import {
  changelogPath,
  releasedNotes,
  rewriteReleaseHref,
  scopedHeadingId,
} from "../../../../lib/changelog.ts";
import {
  collectionPath,
  shelfCollectionSlug,
  shelfLabelOf,
} from "../../../../lib/collections.ts";
import { manualPath } from "../../../../lib/manuals.ts";
import { pageMeta, pluginCard } from "../../../../lib/metadata.ts";
import { PORTAL } from "../../../../lib/store.ts";
import {
  breadcrumbTrailJsonLd,
  pluginPath,
} from "../../../../lib/structured-data.ts";
import { versionAnchor } from "../../../../lib/versions.ts";
import {
  readProductReleaseForPage,
  readProductReleaseHistory,
} from "../../../../server/releases.ts";
import { run } from "../../../../server/runtime.ts";
import JsonLd from "../../../json-ld.tsx";

import "./changelog.css";
import InstalledVersionNote from "./installed-version.tsx";

// Every plug-in's changelog is rendered from products/<slug>/docs/releases/*.md, the files the
// release workflow publishes, and revalidated like the plug-in pages so the installed-version note
// compares with the newest published release, not the newest note.
export const revalidate = 60;
export const dynamicParams = false;
export const generateStaticParams = () =>
  PRODUCT_SLUGS.map((slug) => ({ slug }));

type HueStyle = CSSProperties & { "--hue": number };
const hueStyle = (hue: number): HueStyle => ({ "--hue": hue });

// A product whose release couldn't be read has no `published` version: the installed-version note
// then says nothing.
const readVersionHistory = async (slug: ProductSlug) => {
  const [{ release }, history] = await Promise.all([
    run(readProductReleaseForPage(slug)),
    run(readProductReleaseHistory(slug)),
  ]);
  const published = release?.version;
  const entries = releasedNotes(readProductChangelog(slug), published, history);
  return { entries, history, published };
};

interface ChangelogPageProps {
  params: Promise<{ slug: string }>;
}

export const generateMetadata = async ({
  params,
}: ChangelogPageProps): Promise<Metadata> => {
  const { slug: rawSlug } = await params;
  const slug = isProductSlug(rawSlug) ? rawSlug : undefined;
  if (slug === undefined) {
    return {};
  }
  const product = PRODUCTS_BY_SLUG[slug];
  const { entries } = await readVersionHistory(slug);
  const latest = entries[0]?.version;
  const suffix = latest === undefined ? "" : ` through ${latest}`;
  return {
    ...pageMeta(changelogPath(product.slug), pluginCard(product)),
    description: `Full version history and release notes for ${product.name}${suffix}, rendered directly from the repository release notes.`,
    title: `${product.name} version history`,
  };
};

const nodeText = (node: ReactNode): string => {
  if (typeof node === "string" || typeof node === "number") {
    return String(node);
  }
  if (Array.isArray(node)) {
    return node.map(nodeText).join("");
  }
  if (isValidElement<{ children?: ReactNode }>(node)) {
    return nodeText(node.props.children);
  }
  return "";
};

const buildMarkdownComponents = (
  slug: ProductSlug,
  version: string,
  knownVersions: ReadonlySet<string>
): Components => ({
  a: ({ children, href }) => (
    <a
      href={
        href === undefined
          ? undefined
          : rewriteReleaseHref(href, slug, version, knownVersions)
      }
    >
      {children}
    </a>
  ),
  h1: ({ children }) => (
    <h3 id={scopedHeadingId(version, nodeText(children))}>{children}</h3>
  ),
  h2: ({ children }) => (
    <h3 id={scopedHeadingId(version, nodeText(children))}>{children}</h3>
  ),
  h3: ({ children }) => (
    <h4 id={scopedHeadingId(version, nodeText(children))}>{children}</h4>
  ),
  // Release notes live in the repo and occasionally reference sibling PNGs; link them on GitHub
  // so CSP stays strict and no broken relative <img> requests fire.
  img: ({ alt, src }) => {
    const label = alt !== undefined && alt.length > 0 ? alt : "View on GitHub";
    const resolved =
      typeof src === "string" && src.length > 0
        ? rewriteReleaseHref(src, slug, version, knownVersions)
        : undefined;
    return resolved === undefined ? (
      <span>{label}</span>
    ) : (
      <a className="changelog__screenshot" href={resolved}>
        Screenshot: {label} ↗
      </a>
    );
  },
  table: ({ children }) => (
    <div className="changelog-table__scroll">
      <table>{children}</table>
    </div>
  ),
});

const ChangelogPage = async ({ params }: ChangelogPageProps) => {
  const { slug: rawSlug } = await params;
  const slug = isProductSlug(rawSlug) ? rawSlug : undefined;
  if (slug === undefined) {
    notFound();
  }
  const product = PRODUCTS_BY_SLUG[slug];
  const { entries, history, published } = await readVersionHistory(slug);
  const knownVersions = new Set(entries.map((entry) => entry.version));
  const releaseLabel = entries.length === 1 ? "release" : "releases";

  return (
    <main className="changelog" id="main" style={hueStyle(product.hue)}>
      <JsonLd
        data={breadcrumbTrailJsonLd([
          { name: "Home", path: "/" },
          { name: "Plugins", path: "/plugins" },
          { name: product.name, path: pluginPath(slug) },
          { name: "Version history", path: changelogPath(slug) },
        ])}
      />
      <header className="changelog-hero wrap">
        <nav aria-label="Breadcrumb" className="crumbs mono">
          <Link href="/plugins">Plugins</Link>
          <span aria-hidden="true">/</span>
          <Link href={pluginPath(slug)}>{product.name}</Link>
          <span aria-hidden="true">/</span>
          <span aria-current="page">Version history</span>
        </nav>
        <h1>{product.name} version history</h1>
        <p className="changelog-hero__lede">
          {entries.length} {releaseLabel} recorded in the repository, newest
          first — rendered from the same files the release workflow publishes.{" "}
          {product.tier === "paid" ? (
            <>
              Your order in <a href={PORTAL}>Polar ↗</a> keeps the two newest
              versions ready to download; see{" "}
              <Link href="/support#updates">older installers</Link> for earlier
              builds.
            </>
          ) : (
            <>
              Each published version links directly to its installers on GitHub.
            </>
          )}
        </p>
        <InstalledVersionNote
          name={product.name}
          published={published}
          update={
            product.tier === "paid"
              ? {
                  external: true,
                  href: PORTAL,
                  text: "Get it from your downloads ↗",
                }
              : {
                  external: false,
                  href: `${pluginPath(slug)}#offer`,
                  text: `Download it from the ${product.name} page`,
                }
          }
          versions={entries.map((entry) => entry.version)}
        />
        <div className="changelog-hero__links">
          <Link href={pluginPath(slug)}>← Back to {product.name}</Link>
          <Link href={manualPath(slug)}>User manual →</Link>
          <Link href={collectionPath(shelfCollectionSlug(product.shelf))}>
            {shelfLabelOf(product.shelf)}
          </Link>
          {product.tier === "free" && (
            <Link href="/plugins/free">Free plugins</Link>
          )}
          <Link href="/support#troubleshooting">Install troubleshooting</Link>
          <a href={`${STUDIO.repository}/releases`}>All GitHub releases ↗</a>
        </div>
        {entries.length > 1 && (
          <nav aria-label="Versions" className="changelog-versions">
            <ol>
              {entries.map((entry) => (
                <li key={entry.version}>
                  <a className="mono" href={`#${versionAnchor(entry.version)}`}>
                    {entry.version}
                  </a>
                </li>
              ))}
            </ol>
          </nav>
        )}
      </header>

      <div className="changelog-body wrap">
        {entries.map((entry) => {
          const publishedEntry = history.get(entry.version);
          return (
            <article
              aria-labelledby={`${versionAnchor(entry.version)}-title`}
              className="changelog-entry"
              id={versionAnchor(entry.version)}
              key={entry.version}
            >
              <header className="changelog-entry__head">
                <h2 id={`${versionAnchor(entry.version)}-title`}>
                  <span className="changelog-entry__version mono">
                    {entry.version}
                  </span>
                  {entry.subtitle !== undefined && (
                    <span className="changelog-entry__subtitle">
                      {entry.subtitle}
                    </span>
                  )}
                </h2>
                <div className="changelog-entry__meta mono">
                  {publishedEntry !== undefined &&
                    publishedEntry.date.length > 0 && (
                      <time
                        className="changelog-entry__date"
                        dateTime={publishedEntry.date}
                      >
                        {publishedEntry.date}
                      </time>
                    )}
                  {publishedEntry !== undefined && (
                    <a
                      className="changelog-entry__source"
                      href={publishedEntry.url}
                    >
                      {product.tier === "free"
                        ? "Installers ↗"
                        : "GitHub release ↗"}
                    </a>
                  )}
                  <a className="changelog-entry__source" href={entry.sourceUrl}>
                    Source note ↗
                  </a>
                </div>
              </header>
              <div className="changelog-prose">
                <Markdown
                  components={buildMarkdownComponents(
                    slug,
                    entry.version,
                    knownVersions
                  )}
                  remarkPlugins={[remarkGfm]}
                >
                  {entry.body}
                </Markdown>
              </div>
            </article>
          );
        })}
      </div>
    </main>
  );
};

export default ChangelogPage;
