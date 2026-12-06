import type { Metadata } from "next";
import Link from "next/link";
import { notFound } from "next/navigation";
import type { CSSProperties } from "react";

import type { Product } from "../../../../lib/catalog.ts";
import {
  isProductSlug,
  PRODUCT_SLUGS,
  PRODUCTS_BY_SLUG,
} from "../../../../lib/catalog.ts";
import type {
  ParameterReference,
  ProductManual,
} from "../../../../lib/manuals.ts";
import {
  anchor,
  describe,
  manualPath,
  MANUALS,
  PARAMETER_REFERENCES,
  rangeText,
  referenceSections,
} from "../../../../lib/manuals.ts";
import { kitSections, quickStartFor } from "../../../../lib/manuals/kit.ts";
import { pageMeta, pluginCard } from "../../../../lib/metadata.ts";
import { pluginPath } from "../../../../lib/structured-data.ts";

import "./manual.css";

export const dynamicParams = false;
export const generateStaticParams = () =>
  PRODUCT_SLUGS.map((slug) => ({ slug }));

type HueStyle = CSSProperties & { "--hue": number };
const hueStyle = (hue: number): HueStyle => ({ "--hue": hue });

interface ManualPageProps {
  params: Promise<{ slug: string }>;
}

export const generateMetadata = async ({
  params,
}: ManualPageProps): Promise<Metadata> => {
  const { slug } = await params;
  if (!isProductSlug(slug)) {
    return {};
  }
  const product = PRODUCTS_BY_SLUG[slug];
  return {
    ...pageMeta(manualPath(product.slug), pluginCard(product)),
    description: `How to play ${product.name}: a quick start, every page of the editor, presets, macros, modulation, undo and A/B, and every parameter with its range and default.`,
    title: `${product.name} manual`,
  };
};

interface ParagraphsProps {
  text: string | readonly string[];
}

const Paragraphs = ({ text }: ParagraphsProps) => {
  const paragraphs: readonly string[] =
    typeof text === "string" ? [text] : text;
  return (
    <>
      {paragraphs.map((paragraph) => (
        <p key={paragraph}>{paragraph}</p>
      ))}
    </>
  );
};

interface ReferenceProps {
  product: Product;
  reference: ParameterReference;
  manual: ProductManual | undefined;
}

const Reference = ({ product, reference, manual }: ReferenceProps) => (
  <>
    {referenceSections(reference).map(({ name, parameters }) => (
      <details className="manual-ref" id={`ref-${anchor(name)}`} key={name}>
        <summary>
          <span>{name}</span>
          <span className="mono muted">
            {parameters.length}{" "}
            {parameters.length === 1 ? "parameter" : "parameters"}
          </span>
        </summary>
        <div className="manual-ref__scroll">
          <table>
            <caption className="visually-hidden">
              {product.name} parameters on {name}
            </caption>
            <thead>
              <tr>
                <th scope="col">Parameter</th>
                <th scope="col">Range</th>
                <th scope="col">Default</th>
                {manual !== undefined && <th scope="col">What it does</th>}
              </tr>
            </thead>
            <tbody>
              {parameters.map((parameter) => (
                <tr id={`param-${parameter.id}`} key={parameter.id}>
                  <th scope="row">
                    {parameter.name}
                    {!parameter.automatable && (
                      <span
                        className="manual-ref__tag mono"
                        title="Not offered to host automation"
                      >
                        no automation
                      </span>
                    )}
                  </th>
                  <td className="mono">{rangeText(parameter)}</td>
                  <td className="mono">{parameter.default}</td>
                  {manual !== undefined && (
                    <td>{describe(manual, parameter.id)}</td>
                  )}
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </details>
    ))}
  </>
);

const ManualPage = async ({ params }: ManualPageProps) => {
  const { slug } = await params;
  if (!isProductSlug(slug)) {
    notFound();
  }
  const product = PRODUCTS_BY_SLUG[slug];
  const reference = PARAMETER_REFERENCES[slug];
  const manual = MANUALS[slug];
  const shared = kitSections(product);
  const quickStart = manual?.quickStart ?? quickStartFor(product);
  const pageEntries: readonly (readonly [string, string])[] =
    manual === undefined ? [] : [["pages", "The pages"]];
  const contents: readonly (readonly [string, string])[] = [
    ["quick-start", "Quick start"],
    ...pageEntries,
    ...shared.map(({ id, title }): readonly [string, string] => [id, title]),
    ["reference", "Parameter reference"],
    ["install", "Install"],
  ];

  return (
    <main className="manual" id="main" style={hueStyle(product.hue)}>
      <header className="manual-hero wrap">
        <nav aria-label="Breadcrumb" className="crumbs mono">
          <Link href="/#plugins">Plugins</Link>
          <span aria-hidden="true">/</span>
          <Link href={pluginPath(slug)}>{product.name}</Link>
          <span aria-hidden="true">/</span>
          <span aria-current="page">Manual</span>
        </nav>
        <h1>{product.name} manual</h1>
        <div className="manual-hero__lede">
          <Paragraphs text={manual?.intro ?? product.tagline} />
          {product.learnHref !== undefined && (
            <p>
              <Link href={product.learnHref}>
                Interactive DSP Field Guide →
              </Link>
            </p>
          )}
        </div>
        {manual === undefined && (
          <p className="manual-note">
            The guide to {product.name}’s own pages is still being written. The
            quick start, the studio’s shared controls and the parameter
            reference below are complete, and the reference is generated from
            the plug-in’s code.
          </p>
        )}
        <nav aria-label="Contents" className="manual-contents">
          <ol>
            {contents.map(([id, title]) => (
              <li key={id}>
                <a href={`#${id}`}>{title}</a>
              </li>
            ))}
          </ol>
        </nav>
      </header>

      <div className="manual-body wrap">
        <section aria-labelledby="quick-start-title" id="quick-start">
          <h2 id="quick-start-title">Quick start</h2>
          <ol className="manual-steps">
            {quickStart.map((step) => (
              <li key={step}>{step}</li>
            ))}
          </ol>
        </section>

        {manual !== undefined && (
          <section aria-labelledby="pages-title" id="pages">
            <h2 id="pages-title">The pages</h2>
            <Paragraphs text={manual.layout} />
            {manual.pages.map((page) => (
              <section
                aria-labelledby={`page-${anchor(page.title)}`}
                className="manual-page"
                key={page.title}
              >
                <h3 id={`page-${anchor(page.title)}`}>{page.title}</h3>
                <Paragraphs text={page.body} />
                {page.sections?.map((section) => (
                  <p className="manual-page__ref" key={section}>
                    <a href={`#ref-${anchor(section)}`}>
                      {section} parameters ↓
                    </a>
                  </p>
                ))}
              </section>
            ))}
          </section>
        )}

        {shared.map(({ id, title, body }) => (
          <section aria-labelledby={`${id}-title`} id={id} key={id}>
            <h2 id={`${id}-title`}>{title}</h2>
            <Paragraphs text={body} />
          </section>
        ))}

        <section aria-labelledby="reference-title" id="reference">
          <h2 id="reference-title">Parameter reference</h2>
          <p>
            Every parameter {product.name} offers your host, in the order the
            host lists them, grouped by the page that shows it. Ranges and
            defaults read as the plug-in writes them. This list is generated
            from the plug-in’s parameter table, and a test fails if they differ.
          </p>
          <Reference manual={manual} product={product} reference={reference} />
        </section>

        <section aria-labelledby="install-title" id="install">
          <h2 id="install-title">Install</h2>
          <p>
            The installers, checksums and notes for macOS, Windows and Ubuntu
            are on{" "}
            <Link href={`${pluginPath(slug)}#get`}>{product.name}’s page</Link>.
          </p>
        </section>
      </div>
    </main>
  );
};

export default ManualPage;
