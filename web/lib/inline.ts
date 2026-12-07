// Text that may hold a path or command (code) or a link: a site path, a #fragment or a full URL. The website
// renders it with app/rich-text.tsx, and an installer's copy of a manual with lib/manual-html.ts.
export interface InlineCode {
  code: string;
}

export interface InlineLink {
  href: string;
  text: string;
}

export type Inline = string | InlineCode | InlineLink;
export type Paragraph = readonly Inline[];

export const isCode = (part: Inline): part is InlineCode =>
  typeof part === "object" && "code" in part;

const partText = (part: Inline): string => {
  if (typeof part === "string") {
    return part;
  }
  return isCode(part) ? part.code : part.text;
};

export const plainText = (paragraph: Paragraph): string =>
  paragraph.map(partText).join("");

// Each part with a key made of its text and how often that text came before, since ", " can recur.
export const keyed = (
  paragraph: Paragraph
): { key: string; part: Inline }[] => {
  const seen = new Map<string, number>();
  return paragraph.map((part) => {
    const text = partText(part);
    const count = seen.get(text) ?? 0;
    seen.set(text, count + 1);
    return { key: `${text}#${count}`, part };
  });
};
