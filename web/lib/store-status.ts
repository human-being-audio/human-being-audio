import { createHash } from "node:crypto";

import type { PolarProduct } from "../server/polar.ts";
import { BUNDLE, isOffered, PAID_SLUGS, storeKey } from "./store.ts";

export interface PolarPrice {
  amount_type: string;
  price_amount: number;
  price_currency: string;
  is_archived: boolean;
}

// A custom field the product's checkout asks for (Polar's attached_custom_fields).
export interface PolarCheckoutField {
  slug: string;
  type: string;
  required: boolean;
}

export interface PolarProductFacts {
  name: string;
  is_archived: boolean;
  is_recurring: boolean;
  prices: PolarPrice[];
  benefits: string[];
  checkout_fields: PolarCheckoutField[];
}

export interface StoreItemStatus {
  configured: boolean;
  product: PolarProductFacts | null;
}

export interface StoreStatusReport {
  server: "production" | "sandbox";
  token: boolean;
  polar: number | null;
  items: Record<string, StoreItemStatus>;
}

// What GET /api/store reports, for the daily store watch (factory/release/store_watch.py) to judge
// against studio.json and the release pipeline's POLAR_BENEFITS: for each item the site offers,
// whether POLAR_PRODUCT_IDS names its Polar product, and what Polar tells this deployment's token
// about that product. Asking Polar is what shows the token still works.
//
// It never says the token or a product id. A benefit appears only as the SHA-256 of its id, enough
// for the watch to match it with POLAR_BENEFITS. A checkout field appears as its slug, its type and
// whether the checkout requires it, which the checkout page shows anyone: the watch looks for the
// email list's checkbox (OPT_IN_FIELD in email-list.ts) among them.
// While lib/listing.ts hides the paid plug-ins it offers nothing, and asks Polar nothing.
export const OFFERED: string[] = [
  ...PAID_SLUGS,
  ...(isOffered(BUNDLE) ? [BUNDLE] : []),
].map(storeKey);

const sha256 = (text: string): string =>
  createHash("sha256").update(text).digest("hex");

const facts = (product: PolarProduct): PolarProductFacts => ({
  benefits: product.benefits.map(({ id }) => sha256(id)),
  checkout_fields: (product.attached_custom_fields ?? []).map(
    ({ custom_field: { slug, type }, required }) => ({ required, slug, type })
  ),
  is_archived: product.is_archived,
  is_recurring: product.is_recurring,
  name: product.name,
  prices: product.prices.map(
    ({ amount_type, price_amount, price_currency, is_archived }) => ({
      amount_type,
      is_archived,
      price_amount,
      price_currency,
    })
  ),
});

export interface StoreReading {
  readonly server: "production" | "sandbox";
  readonly token: boolean;
  readonly productIds: Readonly<Record<string, string>>;
  // The status of Polar's answer to one read of every configured product: 0 when Polar didn't
  // answer, null when there was nothing to ask or no token to ask with.
  readonly polar: number | null;
  readonly products: readonly PolarProduct[];
}

// The ids POLAR_PRODUCT_IDS gives these keys, in their order, for the keys it names.
export const configuredIds = (
  productIds: Readonly<Record<string, string>>,
  keys: readonly string[]
): string[] =>
  keys.flatMap((key) => {
    const id = productIds[key] ?? "";
    return id.length > 0 ? [id] : [];
  });

export const storeReport = (
  { polar, productIds, products, server, token }: StoreReading,
  keys: readonly string[]
): StoreStatusReport => {
  const byId = new Map(products.map((product) => [product.id, product]));
  return {
    items: Object.fromEntries(
      keys.map((key) => {
        const id = productIds[key] ?? "";
        const product = id.length > 0 ? byId.get(id) : undefined;
        return [
          key,
          {
            configured: id.length > 0,
            product: product === undefined ? null : facts(product),
          },
        ];
      })
    ),
    polar,
    server,
    token,
  };
};
