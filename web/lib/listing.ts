// Whether the site lists the plug-ins studio.json marks `tier: "paid"`. Off, none of them has a
// page, card, manual, changelog, price or Buy link, nothing links to one, the store sells nothing
// and the bundle isn't offered; the free plug-ins are unchanged. The studio doesn't sell plug-ins
// before 2027, so it stays off until then. It never turns itself on: setting it to true, in a pull
// request, brings every paid plug-in back. factory/catalog.py reads this line, so the store watch
// and the release scripts follow it too.
// oxlint-disable-next-line typescript/no-inferrable-types -- a boolean, not the literal false, so the code reads both states
export const PAID_PRODUCTS_LISTED: boolean = false;

// Whether the site lists a released product of this tier.
export const listsTier = (
  tier: string,
  paidListed: boolean = PAID_PRODUCTS_LISTED
): boolean => tier !== "paid" || paidListed;
