import Link from "next/link";
import { REFUND_PROMISE } from "../lib/legal.mjs";

// Wherever a paid plug-in or the bundle is offered, whether or not this deployment's store sells
// it: the terms are what a buyer agrees to.
export default function SaleTerms({ className }) {
  return (
    <p className={className}>
      {REFUND_PROMISE} <Link href="/terms">Terms of sale</Link> · <Link href="/privacy">Privacy</Link>
    </p>
  );
}
