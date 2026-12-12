import { STUDIO } from "./catalog.ts";
import type { ProductSlug } from "./catalog.ts";
import { oklchToHex } from "./color.ts";
import type { Paragraph } from "./inline.ts";
import { isCode } from "./inline.ts";
import type { ManualDocument, PackagedCopy } from "./manual-document.ts";
import { manualDocument } from "./manual-document.ts";

// The manual as the one HTML file every installer carries: everything inline, so it opens offline by
// double-click wherever the plug-in is installed, and its Content-Security-Policy lets it fetch nothing. The
// words are the website's (lib/manual-document.ts); tests/browser/manual.spec.ts compares the two.

const ESCAPES: Record<string, string> = {
  '"': "&quot;",
  "&": "&amp;",
  "'": "&#39;",
  "<": "&lt;",
  ">": "&gt;",
};

const escape = (text: string): string =>
  text.replaceAll(/[&<>"']/gu, (char) => ESCAPES[char] ?? char);

// A site path leads to the website; a #fragment stays in this file.
const resolve = (href: string): string =>
  href.startsWith("/") ? `${STUDIO.website}${href}` : href;

const link = (href: string, text: string): string =>
  `<a href="${escape(resolve(href))}">${escape(text)}</a>`;

const rich = (paragraph: Paragraph): string =>
  paragraph
    .map((part) => {
      if (typeof part === "string") {
        return escape(part);
      }
      if (isCode(part)) {
        return `<code>${escape(part.code)}</code>`;
      }
      return link(part.href, part.text);
    })
    .join("");

const paragraphs = (text: readonly string[]): string =>
  text.map((paragraph) => `<p>${escape(paragraph)}</p>`).join("\n");

const heading = (level: 2 | 3, id: string, title: string): string =>
  `<h${level} id="${escape(id)}-title">${escape(title)}</h${level}>`;

const section = (id: string, title: string, body: string): string =>
  `<section aria-labelledby="${escape(id)}-title" id="${escape(id)}">
${heading(2, id, title)}
${body}
</section>`;

const steps = (items: readonly string[]): string =>
  `<ol class="steps">
${items.map((step) => `<li>${escape(step)}</li>`).join("\n")}
</ol>`;

const trackExamples = ({ examples }: ManualDocument): string => {
  if (examples === undefined) {
    return "";
  }
  const tracks = examples.tracks.map(
    ({ controls, id, listen, preset, setup, steps: moves, title }) =>
      `<article class="track" aria-labelledby="${escape(id)}">
<div class="work">
<h3 id="${escape(id)}">${link(`#${id}`, title)}</h3>
<p class="mono">${escape(preset)}</p>
<p>${escape(setup)}</p>
${steps(moves)}
</div>
<div class="check">
<h4>${escape(examples.listen)}</h4>
<p>${escape(listen)}</p>
<h4>${escape(examples.controls)}</h4>
<ul>${controls.map(({ href, text }) => `<li>${link(href, text)}</li>`).join("")}</ul>
</div>
</article>`
  );
  return section(examples.id, examples.title, tracks.join("\n"));
};

const reference = ({ reference: ref }: ManualDocument): string => {
  const head = ref.columns
    .map((column) => `<th scope="col">${escape(column)}</th>`)
    .join("");
  const tables = ref.sections.map(
    ({ caption, count, id, name, parameters }) => {
      const rows = parameters
        .map((parameter) => {
          const tag = parameter.automatable
            ? ""
            : `<span class="tag mono" title="${escape(ref.noAutomation.title)}">${escape(ref.noAutomation.text)}</span>`;
          const described = ref.described
            ? `<td>${escape(parameter.description ?? "")}</td>`
            : "";
          return `<tr id="${escape(parameter.id)}"><th scope="row">${escape(parameter.name)}${tag}</th><td class="mono" data-label="${escape(ref.columns[1])}">${escape(parameter.range)}</td><td class="mono" data-label="${escape(ref.columns[2])}">${escape(parameter.default)}</td>${described}</tr>`;
        })
        .join("\n");
      return `<details class="ref" id="${escape(id)}" open>
<summary><span>${escape(name)}</span><span class="mono muted">${escape(count)}</span></summary>
<div class="scroll"><table>
<caption class="visually-hidden">${escape(caption)}</caption>
<thead><tr>${head}</tr></thead>
<tbody>
${rows}
</tbody>
</table></div>
</details>`;
    }
  );
  return section(
    ref.id,
    ref.title,
    `<p>${escape(ref.intro)}</p>\n${tables.join("\n")}`
  );
};

const install = ({ install: notes, packaged }: ManualDocument): string => {
  const requirements = notes.requirements
    .map(
      ({ system, details }) =>
        `<div><dt>${escape(system)}</dt><dd>${escape(details.join(" · "))}</dd></div>`
    )
    .join("\n");
  const systems = notes.notes
    .map(
      ({ id, title, paragraphs: body }) =>
        `<section aria-labelledby="install-${escape(id)}" class="page">
<h3 id="install-${escape(id)}">${escape(title)}</h3>
${body.map((paragraph) => `<p>${rich(paragraph)}</p>`).join("\n")}
</section>`
    )
    .join("\n");
  const closing = [
    ...(packaged === undefined ? [] : [packaged.installed]),
    ...notes.closing,
  ]
    .map((paragraph) => `<p>${rich(paragraph)}</p>`)
    .join("\n");
  return section(
    notes.id,
    notes.title,
    `<h3>${escape(notes.requirementsTitle)}</h3>
<dl class="requirements">
${requirements}
</dl>
${systems}
${closing}`
  );
};

const css = (hue: number): string => `
:root {
  color-scheme: light dark;
  --paper: ${oklchToHex(0.968, 0.006, 275)};
  --ink: ${oklchToHex(0.205, 0.022, 275)};
  --ink-2: ${oklchToHex(0.43, 0.02, 275)};
  --line: ${oklchToHex(0.86, 0.01, 275)};
  --wash: ${oklchToHex(0.93, 0.03, hue)};
  --accent: ${oklchToHex(0.75, 0.16, hue)};
  --accent-ink: ${oklchToHex(0.5, 0.15, hue)};
}
@media (prefers-color-scheme: dark) {
  :root {
    --paper: ${oklchToHex(0.158, 0.018, 275)};
    --ink: ${oklchToHex(0.955, 0.006, 275)};
    --ink-2: ${oklchToHex(0.765, 0.014, 275)};
    --line: ${oklchToHex(0.3, 0.02, 275)};
    --wash: ${oklchToHex(0.24, 0.04, hue)};
    --accent-ink: ${oklchToHex(0.82, 0.12, hue)};
  }
}
* { box-sizing: border-box; }
html { background: var(--paper); color: var(--ink); }
body {
  margin: 0;
  font: 16px/1.6 -apple-system, BlinkMacSystemFont, "Segoe UI", system-ui, Ubuntu, "Helvetica Neue", Arial, sans-serif;
}
.mono, code { font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, "DejaVu Sans Mono", monospace; }
code { font-size: 0.9em; overflow-wrap: anywhere; }
a { color: var(--accent-ink); }
main { max-width: 72rem; margin: 0 auto; padding: 2rem 1.25rem 4rem; }
header { display: grid; grid-template-columns: minmax(0, 1fr); gap: 1rem; padding-bottom: 2rem; border-bottom: 1px solid var(--line); border-top: 4px solid var(--accent); padding-top: 1.5rem; }
h1 { margin: 0; font-size: 2.6rem; line-height: 1; letter-spacing: -0.02em; }
h2 { margin: 0; font-size: 1.6rem; }
h3 { margin: 0; font-size: 1.15rem; }
p { margin: 0; max-width: 68ch; }
.crumbs { display: flex; flex-wrap: wrap; gap: 0.5rem; font-size: 0.8rem; color: var(--ink-2); }
.crumbs a { color: inherit; text-decoration: none; }
.edition { font-size: 0.9rem; color: var(--ink-2); }
.lede { display: grid; gap: 0.75rem; font-size: 1.15rem; line-height: 1.45; max-width: 62ch; }
.note { max-width: 62ch; padding: 0.75rem 1rem; font-size: 0.9rem; border-left: 2px solid var(--accent); background: var(--wash); border-radius: 4px; }
nav ol { display: flex; flex-wrap: wrap; gap: 0.5rem 1.25rem; margin: 0; padding: 0; font-size: 0.9rem; list-style: none; }
.body { display: grid; grid-template-columns: minmax(0, 1fr); gap: 3.5rem; padding-top: 2.5rem; }
.body > section { display: grid; grid-template-columns: minmax(0, 1fr); gap: 1rem; align-content: start; }
.steps { display: grid; gap: 0.75rem; max-width: 68ch; margin: 0; padding-left: 1.5rem; }
.steps li::marker { color: var(--accent-ink); }
.track { display: grid; gap: 1.5rem; align-items: start; border-top: 1px solid var(--line); padding: 1.5rem 0; }
@media screen and (min-width: 60rem) {
  .track { grid-template-columns: 2fr 1fr; gap: 3rem; }
}
.track h3 a { color: inherit; text-decoration: none; }
.track h3 a:hover { text-decoration: underline; }
.work, .check { display: grid; gap: 0.75rem; }
.work .mono { font-size: 0.8rem; color: var(--accent-ink); }
.check { padding-left: 1rem; border-left: 2px solid var(--accent); font-size: 0.9rem; }
.check h4 { margin: 0; }
.check ul { display: flex; gap: 0.5rem 1rem; flex-wrap: wrap; list-style: none; padding: 0; margin: 0; }
tr:target { background: var(--wash); scroll-margin-top: 2rem; }
.page { display: grid; grid-template-columns: minmax(0, 1fr); gap: 0.75rem; padding-top: 1rem; }
.page-ref { font-size: 0.9rem; }
.ref { border-bottom: 1px solid var(--line); }
.ref:first-of-type { border-top: 1px solid var(--line); }
.ref summary { display: flex; justify-content: space-between; align-items: center; gap: 1rem; min-height: 3rem; cursor: pointer; font-weight: 650; }
.ref summary .mono { font-size: 0.8rem; font-weight: 400; }
.muted { color: var(--ink-2); }
.scroll { overflow-x: auto; padding-bottom: 1rem; }
table { width: 100%; border-collapse: collapse; font-size: 0.9rem; }
th, td { padding: 0.4rem 0.75rem; text-align: left; vertical-align: top; border-top: 1px solid var(--line); }
thead th { font-size: 0.75rem; font-weight: 400; color: var(--ink-2); text-transform: uppercase; letter-spacing: 0.06em; border-top: 0; }
tbody th { font-weight: 620; min-width: 10rem; }
td.mono { font-size: 0.8rem; max-width: 22rem; }
td.mono:nth-child(3) { white-space: nowrap; }
td:last-child:not(.mono) { min-width: 18rem; color: var(--ink-2); }
.tag { display: block; margin-top: 0.15rem; font-size: 0.75rem; font-weight: 400; color: var(--ink-2); }
.requirements { display: grid; gap: 0.75rem; margin: 0; font-size: 0.95rem; }
.requirements dt { font-weight: 650; }
.requirements dd { margin: 0; color: var(--ink-2); }
.visually-hidden { position: absolute; width: 1px; height: 1px; overflow: hidden; clip: rect(0 0 0 0); white-space: nowrap; }
@media screen and (max-width: 52rem) {
  thead { position: absolute; clip-path: inset(50%); width: 1px; height: 1px; overflow: hidden; }
  tbody tr { display: grid; gap: 0.5rem; padding: 0.75rem; border-top: 1px solid var(--line); overflow-wrap: anywhere; }
  tbody :is(th, td, td.mono, td:last-child:not(.mono)) { min-width: 0; max-width: none; white-space: normal; padding: 0; border: 0; }
  td[data-label] { display: grid; grid-template-columns: 9ch 1fr; }
  td[data-label]::before { content: attr(data-label); color: var(--ink-2); }
}
@media print {
  header { border-top: 0; }
  .track { break-inside: avoid; }
  .ref summary { min-height: 0; }
  a { color: inherit; }
}
`;

// `copy` makes the copy an installer carries, which says what version it describes and where the newest is.
export const manualHtml = (slug: ProductSlug, copy?: PackagedCopy): string => {
  const doc = manualDocument(slug, copy);
  const documentTitle =
    doc.packaged?.title ?? `${doc.title} · ${STUDIO.publisher}`;
  const crumbs = [
    ...doc.crumbs.map(
      ({ href, text }) => `${link(href, text)}<span aria-hidden="true">/</span>`
    ),
    `<span aria-current="page">${escape(doc.here)}</span>`,
  ].join("\n");
  const learn =
    doc.learn === undefined
      ? ""
      : `<p>${link(doc.learn.href, doc.learn.text)}</p>`;
  const pages =
    doc.pages === undefined
      ? ""
      : section(
          doc.pages.id,
          doc.pages.title,
          `${paragraphs(doc.pages.layout)}
${doc.pages.pages
  .map(
    (page) => `<section aria-labelledby="${escape(page.id)}" class="page">
<h3 id="${escape(page.id)}">${escape(page.title)}</h3>
${paragraphs(page.body)}
${page.references.map(({ href, text }) => `<p class="page-ref">${link(href, text)}</p>`).join("\n")}
</section>`
  )
  .join("\n")}`
        );
  return `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="color-scheme" content="light dark">
<meta name="description" content="${escape(doc.description)}">
<title>${escape(documentTitle)}</title>
<style>${css(doc.hue)}</style>
</head>
<body>
<main>
<header>
<nav aria-label="Breadcrumb" class="crumbs mono">
${crumbs}
</nav>
<h1>${escape(doc.title)}</h1>
${doc.packaged === undefined ? "" : `<p class="edition">${rich(doc.packaged.edition)}</p>`}
<div class="lede">
${paragraphs(doc.intro)}
${learn}
</div>
${doc.note === undefined ? "" : `<p class="note">${escape(doc.note)}</p>`}
<nav aria-label="Contents">
<ol>
${doc.contents.map(({ href, text }) => `<li>${link(href, text)}</li>`).join("\n")}
</ol>
</nav>
</header>
<div class="body">
${section(doc.quickStart.id, doc.quickStart.title, steps(doc.quickStart.steps))}
${trackExamples(doc)}
${pages}
${doc.shared.map(({ id, title, body }) => section(id, title, paragraphs(body))).join("\n")}
${reference(doc)}
${install(doc)}
${doc.credits === undefined ? "" : section(doc.credits.id, doc.credits.title, doc.credits.body.map((paragraph) => `<p>${rich(paragraph)}</p>`).join("\n"))}
</div>
</main>
</body>
</html>
`;
};
