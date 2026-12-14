import { startCheckout } from "../../../server/checkout.ts";
import { route } from "../../../server/runtime.ts";

// GET /api/checkout?item=<paid slug | bundle>: opens a Polar checkout for that one item ("bundle"
// is the All Plugins edition on sale) and redirects the buyer to it. A plain link, so Buy works without JavaScript. Polar is the
// merchant of record: it takes payment, charges tax and delivers the installers. Polar returns
// the buyer to the deployment they bought from, so a Preview's sandbox checkout never lands on
// (and is never counted by) the production site. It passes Polar the buyer's address, which sets
// the billing country, tax display and currency, and the page to go back to. The link's utm_*,
// which the site's Buy links carry from the page the visitor landed on, go on the order.
export const dynamic = "force-dynamic";

export const GET = route("GET /api/checkout", startCheckout);
