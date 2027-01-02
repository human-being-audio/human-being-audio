// The site and factory/catalog.py share this switch for paid pages, checkout and Store watch.
// oxlint-disable-next-line typescript/no-inferrable-types -- keep both listing states testable
export const PAID_PRODUCTS_LISTED: boolean = true;

// Whether the site lists a released product of this tier.
export const listsTier = (
  tier: string,
  paidListed: boolean = PAID_PRODUCTS_LISTED
): boolean => tier !== "paid" || paidListed;
