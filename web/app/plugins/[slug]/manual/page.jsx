import Link from "next/link";
import { notFound } from "next/navigation";
import { PRODUCTS_BY_SLUG, PRODUCT_SLUGS } from "../../../../lib/catalog.mjs";
import { kitSections, quickStartFor } from "../../../../lib/manuals/kit.mjs";
import {
  MANUALS,
  PARAMETER_REFERENCES,
  anchor,
  describe,
  manualPath,
  rangeText,
  referenceSections,
} from "../../../../lib/manuals.mjs";
import { pluginPath } from "../../../../lib/structuredData.mjs";
import "./manual.css";
import { pageMeta, pluginCard } from "../../../../lib/metadata.mjs";

export const dynamicParams = false;
export const generateStaticParams = () => PRODUCT_SLUGS.map((slug) => ({ slug }));

export async function generateMetadata({ params }) {
  const product = PRODUCTS_BY_SLUG[(await params).slug];
  if (!product) return {};
  return {
    title: `${product.name} manual`,
    description: `How to play ${product.name}: a quick start, every page of the editor, presets, macros, modulation, undo and A/B, and every parameter with its range and default.`,
    ...pageMeta(manualPath(product.slug), pluginCard(product)),
  };
}

function Paragraphs({ text }) {
  return (Array.isArray(text) ? text : [text]).map((paragraph) => <p key={paragraph}>{paragraph}</p>);
}

function Reference({ product, reference, manual }) {
  return referenceSections(reference).map(({ name, parameters }) => (
    <details key={name} className="manual-ref" id={`ref-${anchor(name)}`}>
      <summary>
        <span>{name}</span>
        <span className="mono muted">
          {parameters.length} {parameters.length === 1 ? "parameter" : "parameters"}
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
              {manual && <th scope="col">What it does</th>}
            </tr>
          </thead>
          <tbody>
            {parameters.map((parameter) => (
              <tr key={parameter.id} id={`param-${parameter.id}`}>
                <th scope="row">
                  {parameter.name}
                  {!parameter.automatable && (
                    <span className="manual-ref__tag mono" title="Not offered to host automation">
                      no automation
                    </span>
                  )}
                </th>
                <td className="mono">{rangeText(parameter)}</td>
                <td className="mono">{parameter.default}</td>
                {manual && <td>{describe(manual, parameter.id)}</td>}
              </tr>
            ))}
          </tbody>
        </table>
      </div>
    </details>
  ));
}

export default async function ManualPage({ params }) {
  const { slug } = await params;
  const product = PRODUCTS_BY_SLUG[slug];
  if (!product) notFound();
  const reference = PARAMETER_REFERENCES[slug];
  const manual = MANUALS[slug];
  const shared = kitSections(product);
  const quickStart = manual?.quickStart ?? quickStartFor(product);
  const contents = [
    ["quick-start", "Quick start"],
    ...(manual ? [["pages", "The pages"]] : []),
    ...shared.map(({ id, title }) => [id, title]),
    ["reference", "Parameter reference"],
    ["install", "Install"],
  ];

  return (
    <main id="main" className="manual" style={{ "--hue": product.hue }}>
      <header className="manual-hero wrap">
        <nav className="crumbs mono" aria-label="Breadcrumb">
          <Link href="/#plugins">Plugins</Link>
          <span aria-hidden="true">/</span>
          <Link href={pluginPath(slug)}>{product.name}</Link>
          <span aria-hidden="true">/</span>
          <span aria-current="page">Manual</span>
        </nav>
        <h1>{product.name} manual</h1>
        <div className="manual-hero__lede">
          <Paragraphs text={manual?.intro ?? product.tagline} />
        </div>
        {!manual && (
          <p className="manual-note">
            The guide to {product.name}’s own pages is still being written. The quick start, the studio’s shared
            controls and the parameter reference below are complete, and the reference is generated from the
            plug-in’s code.
          </p>
        )}
        <nav className="manual-contents" aria-label="Contents">
          <ol role="list">
            {contents.map(([id, title]) => (
              <li key={id}>
                <a href={`#${id}`}>{title}</a>
              </li>
            ))}
          </ol>
        </nav>
      </header>

      <div className="manual-body wrap">
        <section id="quick-start" aria-labelledby="quick-start-title">
          <h2 id="quick-start-title">Quick start</h2>
          <ol className="manual-steps">
            {quickStart.map((step) => (
              <li key={step}>{step}</li>
            ))}
          </ol>
        </section>

        {manual && (
          <section id="pages" aria-labelledby="pages-title">
            <h2 id="pages-title">The pages</h2>
            <Paragraphs text={manual.layout} />
            {manual.pages.map((page) => (
              <section key={page.title} className="manual-page" aria-labelledby={`page-${anchor(page.title)}`}>
                <h3 id={`page-${anchor(page.title)}`}>{page.title}</h3>
                <Paragraphs text={page.body} />
                {page.sections?.map((section) => (
                  <p key={section} className="manual-page__ref">
                    <a href={`#ref-${anchor(section)}`}>{section} parameters ↓</a>
                  </p>
                ))}
              </section>
            ))}
          </section>
        )}

        {shared.map(({ id, title, body }) => (
          <section key={id} id={id} aria-labelledby={`${id}-title`}>
            <h2 id={`${id}-title`}>{title}</h2>
            <Paragraphs text={body} />
          </section>
        ))}

        <section id="reference" aria-labelledby="reference-title">
          <h2 id="reference-title">Parameter reference</h2>
          <p>
            Every parameter {product.name} offers your host, in the order the host lists them, grouped by the page
            that shows it. Ranges and defaults read as the plug-in writes them. This list is generated from the
            plug-in’s parameter table, and a test fails if they differ.
          </p>
          <Reference product={product} reference={reference} manual={manual} />
        </section>

        <section id="install" aria-labelledby="install-title">
          <h2 id="install-title">Install</h2>
          <p>
            The installers, checksums and notes for macOS, Windows and Ubuntu are on{" "}
            <Link href={`${pluginPath(slug)}#get`}>{product.name}’s page</Link>.
          </p>
        </section>
      </div>
    </main>
  );
}
