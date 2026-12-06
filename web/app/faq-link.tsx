import Link from "next/link";

import { FAQ_PATH } from "../lib/faq.ts";

// Beside every Buy button, through SaleTerms or on its own in the plug-in page's buy bar.
const FaqLink = () => <Link href={FAQ_PATH}>Questions before buying</Link>;

export default FaqLink;
