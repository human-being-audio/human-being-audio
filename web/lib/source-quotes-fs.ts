import { readRepoFile } from "./evidence-fs.ts";
import { POLE_FIELD_EXCERPTS } from "./pole-field-excerpts.ts";
import type { ExcerptName, ExcerptPart } from "./pole-field-excerpts.ts";
import { locateQuote, sourceHref } from "./source-quotes.ts";
import type { SourceLink, SourceQuote } from "./source-quotes.ts";

// Read when a guide is built, as lib/evidence-fs.ts is: the lines are those of the commit being built.
export const linkQuote = (
  repository: string,
  revision: string,
  quote: SourceQuote
): SourceLink => {
  const range = locateQuote(readRepoFile(quote.file), quote);
  return { href: sourceHref(repository, revision, quote.file, range), range };
};

// An excerpt as the page shows it: each part under a comment that says where it stands, and a link to the first.
export interface Excerpt {
  readonly code: string;
  readonly file: string;
  readonly href: string;
  readonly lines: string;
}

export const readExcerpt = (
  repository: string,
  revision: string,
  [main, ...others]: readonly [ExcerptPart, ...ExcerptPart[]]
): Excerpt => {
  const place = (part: ExcerptPart) => {
    const { href, range } = linkQuote(repository, revision, part);
    return { href, lines: `${range.first}-${range.last}` };
  };
  const { href, lines } = place(main);
  return {
    code: [
      `// ${main.file}:${lines}\n${main.lines}`,
      ...others.map(
        (part) =>
          `// ${part.note} (${part.file}:${place(part).lines}):\n${part.lines}`
      ),
    ].join("\n\n"),
    file: main.file,
    href,
    lines,
  };
};

export type Excerpts = Readonly<Record<ExcerptName, Excerpt>>;

export const readPoleFieldExcerpts = (
  repository: string,
  revision: string
): Excerpts => {
  const read = (name: ExcerptName) =>
    readExcerpt(repository, revision, POLE_FIELD_EXCERPTS[name]);
  return {
    adaa: read("adaa"),
    burg: read("burg"),
    dipole: read("dipole"),
    polar: read("polar"),
    subLock: read("subLock"),
  };
};
