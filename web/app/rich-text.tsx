import Link from "next/link";
import { Fragment } from "react";

import type { Paragraph } from "../lib/inline.ts";
import { isCode, keyed } from "../lib/inline.ts";

interface RichTextProps {
  text: Paragraph;
}

const RichText = ({ text }: RichTextProps) => (
  <>
    {keyed(text).map(({ key, part }) => {
      if (typeof part === "string") {
        return <Fragment key={key}>{part}</Fragment>;
      }
      if (isCode(part)) {
        return <code key={key}>{part.code}</code>;
      }
      if (part.href.startsWith("/")) {
        return (
          <Link href={part.href} key={key}>
            {part.text}
          </Link>
        );
      }
      return (
        <a href={part.href} key={key}>
          {part.text}
        </a>
      );
    })}
  </>
);

export default RichText;
