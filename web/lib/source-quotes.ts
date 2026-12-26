// The guides quote C++ from this repository and link to it on GitHub. A quote names its file and holds the code
// itself. Where that code stands is found when the page is built (lib/source-quotes-fs.ts), so code moving
// up or down its file changes no quote, and changing the quoted code fails the tests.

export type SourceQuote =
  // Whole lines, one after another, as the page shows them.
  | { readonly file: string; readonly lines: string }
  // Part of one line, enough of it to tell it from the rest of the file.
  | { readonly file: string; readonly fragment: string };

export interface SourceRange {
  readonly first: number;
  readonly last: number;
}

export interface SourceLink {
  readonly href: string;
  readonly range: SourceRange;
}

// A line without its indentation or the comment after its code, so neither has to match.
const normalise = (line: string): string => {
  const trimmed = line.trim();
  const code = trimmed.startsWith("//")
    ? trimmed
    : (trimmed.split("//")[0] ?? "");
  return code.replaceAll(/\s+/gu, " ").trim();
};

// The lines the quote stands on, counted from 1. Throws unless the file holds it exactly once.
export const locateQuote = (
  source: string,
  quote: SourceQuote
): SourceRange => {
  const lines = source.split("\n").map(normalise);
  const whole = "lines" in quote;
  const text = whole ? quote.lines : quote.fragment;
  const wanted = (whole ? text.split("\n") : [text]).map(normalise);
  const starts = lines.flatMap((line, at) => {
    const found = wanted.every((want, n) =>
      whole ? lines[at + n] === want : line.includes(want)
    );
    return found ? [at + 1] : [];
  });
  const [first] = starts;
  if (first === undefined) {
    throw new Error(
      `${quote.file} no longer holds the code a guide quotes. If the code changed, quote it as it is now and check that the words around it on the page are still true; if it moved to another file, name that file. The quote is:\n${text}`
    );
  }
  if (starts.length > 1) {
    throw new Error(
      `${quote.file} holds this quote at lines ${starts.join(", ")}: quote more of the code, so that it stands in one place. The quote is:\n${text}`
    );
  }
  return { first, last: first + wanted.length - 1 };
};

// `revision` is the commit the lines were counted in: on a branch they would point elsewhere after the next push.
export const sourceHref = (
  repository: string,
  revision: string,
  file: string,
  { first, last }: SourceRange
): string =>
  `${repository}/blob/${revision}/${file}#L${first}${last === first ? "" : `-L${last}`}`;
