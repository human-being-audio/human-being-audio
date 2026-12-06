import Link from "next/link";

import { REFUND_PROMISE } from "../lib/legal.ts";
import FaqLink from "./faq-link.tsx";

interface SaleTermsProps {
  className?: string;
}

// Wherever a paid plug-in or the bundle is offered, whether or not this deployment's store sells
// it: the terms are what a buyer agrees to, and the FAQ answers what they ask first.
const SaleTerms = ({ className }: SaleTermsProps) => (
  <p className={className}>
    {REFUND_PROMISE} <FaqLink /> · <Link href="/terms">Terms of sale</Link> ·{" "}
    <Link href="/privacy">Privacy</Link>
  </p>
);

export default SaleTerms;
