import type { Metadata } from "next";
import Link from "next/link";
import { notFound } from "next/navigation";
import type { CSSProperties } from "react";
import { Fragment } from "react";

import {
  PRODUCT_SLUGS,
  PRODUCTS_BY_SLUG,
  productUrlSlug,
  resolveProductSlug,
} from "../../../../lib/catalog.ts";
import { plainText } from "../../../../lib/inline.ts";
import type { ManualReferenceSection } from "../../../../lib/manual-document.ts";
import { manualDocument } from "../../../../lib/manual-document.ts";
import { manualPath } from "../../../../lib/manuals.ts";
import { pageMeta, pluginCard } from "../../../../lib/metadata.ts";
import {
  breadcrumbTrailJsonLd,
  manualJsonLd,
  pluginPath,
} from "../../../../lib/structured-data.ts";
import JsonLd from "../../../json-ld.tsx";
import RichText from "../../../rich-text.tsx";

import "./manual.css";

export const dynamicParams = false;
export const generateStaticParams = () =>
  PRODUCT_SLUGS.map((slug) => ({ slug: productUrlSlug(slug) }));

type HueStyle = CSSProperties & { "--hue": number };
const hueStyle = (hue: number): HueStyle => ({ "--hue": hue });

interface ManualPageProps {
  params: Promise<{ slug: string }>;
}

export const generateMetadata = async ({
  params,
}: ManualPageProps): Promise<Metadata> => {
  const { slug: rawSlug } = await params;
  const slug = resolveProductSlug(rawSlug);
  if (slug === undefined) {
    return {};
  }
  const product = PRODUCTS_BY_SLUG[slug];
  const { description, title } = manualDocument(slug);
  return {
    ...pageMeta(manualPath(slug), pluginCard(product), { type: "article" }),
    description,
    title,
  };
};

interface ParagraphsProps {
  text: readonly string[];
}

const Paragraphs = ({ text }: ParagraphsProps) => (
  <>
    {text.map((paragraph) => (
      <p key={paragraph}>{paragraph}</p>
    ))}
  </>
);

interface ReferenceProps {
  columns: readonly string[];
  described: boolean;
  noAutomation: { text: string; title: string };
  sections: readonly ManualReferenceSection[];
}

const Reference = ({
  columns,
  described,
  noAutomation,
  sections,
}: ReferenceProps) => (
  <>
    {sections.map(({ caption, count, id, name, parameters }) => (
      <details className="manual-ref" id={id} key={id}>
        <summary>
          <span>{name}</span>
          <span className="mono muted">{count}</span>
        </summary>
        <div className="manual-ref__scroll">
          <table>
            <caption className="visually-hidden">{caption}</caption>
            <thead>
              <tr>
                {columns.map((column) => (
                  <th key={column} scope="col">
                    {column}
                  </th>
                ))}
              </tr>
            </thead>
            <tbody>
              {parameters.map((parameter) => (
                <tr id={parameter.id} key={parameter.id}>
                  <th scope="row">
                    {parameter.name}
                    {!parameter.automatable && (
                      <span
                        className="manual-ref__tag mono"
                        title={noAutomation.title}
                      >
                        {noAutomation.text}
                      </span>
                    )}
                  </th>
                  <td className="mono" data-label={columns[1]}>
                    {parameter.range}
                  </td>
                  <td className="mono" data-label={columns[2]}>
                    {parameter.default}
                  </td>
                  {described && <td>{parameter.description}</td>}
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </details>
    ))}
  </>
);

// Every word comes from lib/manual-document.ts, which also writes the copy each installer carries. The parts
// only that copy has (`packaged`) are not drawn here.
const ManualPage = async ({ params }: ManualPageProps) => {
  const { slug: rawSlug } = await params;
  const slug = resolveProductSlug(rawSlug);
  if (slug === undefined) {
    notFound();
  }
  const manual = manualDocument(slug);
  const { credits, examples, install, pages, quickStart, reference } = manual;

  // Keep JSON-LD outside the main landmark so manual.spec.ts matches packaged manualHtml().
  return (
    <>
      <JsonLd
        data={[
          breadcrumbTrailJsonLd([
            { name: "Home", path: "/" },
            { name: "Plugins", path: "/plugins" },
            { name: manual.name, path: pluginPath(slug) },
            { name: manual.here, path: manualPath(slug) },
          ]),
          manualJsonLd(manual),
        ]}
      />
      <main className="manual" id="main" style={hueStyle(manual.hue)}>
        <header className="manual-hero wrap">
          <nav aria-label="Breadcrumb" className="crumbs mono">
            {manual.crumbs.map((crumb) => (
              <Fragment key={crumb.href}>
                <Link href={crumb.href}>{crumb.text}</Link>
                <span aria-hidden="true">/</span>
              </Fragment>
            ))}
            <span aria-current="page">{manual.here}</span>
          </nav>
          <h1>{manual.title}</h1>
          <div className="manual-hero__lede">
            <Paragraphs text={manual.intro} />
            {manual.learn !== undefined && (
              <p>
                <Link href={manual.learn.href}>{manual.learn.text}</Link>
              </p>
            )}
          </div>
          {manual.note !== undefined && (
            <p className="manual-note">{manual.note}</p>
          )}
          <nav aria-label="Contents" className="manual-contents">
            <ol>
              {manual.contents.map(({ href, text }) => (
                <li key={href}>
                  <a href={href}>{text}</a>
                </li>
              ))}
            </ol>
          </nav>
        </header>

        <div className="manual-body wrap">
          <section
            aria-labelledby={`${quickStart.id}-title`}
            id={quickStart.id}
          >
            <h2 id={`${quickStart.id}-title`}>{quickStart.title}</h2>
            <ol className="manual-steps">
              {quickStart.steps.map((step) => (
                <li key={step}>{step}</li>
              ))}
            </ol>
          </section>

          {examples !== undefined && (
            <section aria-labelledby="examples-title" id={examples.id}>
              <h2 id="examples-title">{examples.title}</h2>
              {examples.tracks.map(
                ({ controls, id, listen, preset, setup, steps, title }) => (
                  <article
                    aria-labelledby={id}
                    className="manual-track"
                    key={id}
                  >
                    <div className="manual-track__work">
                      <h3 id={id}>
                        <a href={`#${id}`}>{title}</a>
                      </h3>
                      <p className="mono">{preset}</p>
                      <p>{setup}</p>
                      <ol className="manual-steps">
                        {steps.map((step) => (
                          <li key={step}>{step}</li>
                        ))}
                      </ol>
                    </div>
                    <div className="manual-track__check">
                      <h4>{examples.listen}</h4>
                      <p>{listen}</p>
                      <h4>{examples.controls}</h4>
                      <ul>
                        {controls.map(({ href, text }) => (
                          <li key={href}>
                            <a href={href}>{text}</a>
                          </li>
                        ))}
                      </ul>
                    </div>
                  </article>
                )
              )}
            </section>
          )}

          {pages !== undefined && (
            <section aria-labelledby={`${pages.id}-title`} id={pages.id}>
              <h2 id={`${pages.id}-title`}>{pages.title}</h2>
              <Paragraphs text={pages.layout} />
              {pages.pages.map((page) => (
                <section
                  aria-labelledby={page.id}
                  className="manual-page"
                  key={page.id}
                >
                  <h3 id={page.id}>{page.title}</h3>
                  <Paragraphs text={page.body} />
                  {page.references.map(({ href, text }) => (
                    <p className="manual-page__ref" key={href}>
                      <a href={href}>{text}</a>
                    </p>
                  ))}
                </section>
              ))}
            </section>
          )}

          {manual.shared.map(({ id, title, body }) => (
            <section aria-labelledby={`${id}-title`} id={id} key={id}>
              <h2 id={`${id}-title`}>{title}</h2>
              <Paragraphs text={body} />
            </section>
          ))}

          <section aria-labelledby={`${reference.id}-title`} id={reference.id}>
            <h2 id={`${reference.id}-title`}>{reference.title}</h2>
            <p>{reference.intro}</p>
            <Reference
              columns={reference.columns}
              described={reference.described}
              noAutomation={reference.noAutomation}
              sections={reference.sections}
            />
          </section>

          <section aria-labelledby={`${install.id}-title`} id={install.id}>
            <h2 id={`${install.id}-title`}>{install.title}</h2>
            <h3>{install.requirementsTitle}</h3>
            <dl className="requirements__list">
              {install.requirements.map(({ system, details }) => (
                <div key={system}>
                  <dt>{system}</dt>
                  <dd>{details.join(" · ")}</dd>
                </div>
              ))}
            </dl>
            {install.notes.map(({ id, title, paragraphs }) => (
              <section
                aria-labelledby={`install-${id}`}
                className="manual-page"
                key={id}
              >
                <h3 id={`install-${id}`}>{title}</h3>
                {paragraphs.map((paragraph) => (
                  <p key={plainText(paragraph)}>
                    <RichText text={paragraph} />
                  </p>
                ))}
              </section>
            ))}
            {install.closing.map((paragraph) => (
              <p key={plainText(paragraph)}>
                <RichText text={paragraph} />
              </p>
            ))}
          </section>

          {credits !== undefined && (
            <section aria-labelledby={`${credits.id}-title`} id={credits.id}>
              <h2 id={`${credits.id}-title`}>{credits.title}</h2>
              {credits.body.map((paragraph) => (
                <p key={plainText(paragraph)}>
                  <RichText text={paragraph} />
                </p>
              ))}
            </section>
          )}
        </div>
      </main>
    </>
  );
};

export default ManualPage;
