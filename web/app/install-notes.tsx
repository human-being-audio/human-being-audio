import type { Product } from "../lib/catalog.ts";
import { plainText } from "../lib/inline.ts";
import { installNotes } from "../lib/install-notes.ts";
import RichText from "./rich-text.tsx";

interface InstallNotesProps {
  product?: Pick<Product, "family" | "name" | "slug">;
}

// The same notes on the home page (#install) and under every plug-in's downloads.
const InstallNotes = ({ product }: InstallNotesProps) => (
  <div className="faq">
    {installNotes(product).map(({ id, title, paragraphs }) => (
      <details key={id}>
        <summary>{title}</summary>
        <div className="faq__body">
          {paragraphs.map((paragraph) => (
            <p key={plainText(paragraph)}>
              <RichText text={paragraph} />
            </p>
          ))}
        </div>
      </details>
    ))}
  </div>
);

export default InstallNotes;
