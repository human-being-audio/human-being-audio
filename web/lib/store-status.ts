import { createHash } from "node:crypto";

import type { FetchLike } from "./checkout.ts";
import { polarHeaders } from "./checkout.ts";
import type { StoreEnv } from "./store.ts";
import {
  BUNDLE,
  PAID_SLUGS,
  polarApi,
  polarProductIds,
  storeKey,
} from "./store.ts";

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

interface PolarProductRecord {
  id: string;
  is_archived: boolean;
  is_recurring: boolean;
  prices: PolarPrice[];
  benefits: { id: string }[];
  checkout_fields: PolarCheckoutField[];
}

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null;

const parsePolarPrice = (value: unknown): PolarPrice | null => {
  if (
    !isRecord(value) ||
    typeof value.amount_type !== "string" ||
    typeof value.price_amount !== "number" ||
    typeof value.price_currency !== "string" ||
    typeof value.is_archived !== "boolean"
  ) {
    return null;
  }
  return {
    amount_type: value.amount_type,
    is_archived: value.is_archived,
    price_amount: value.price_amount,
    price_currency: value.price_currency,
  };
};

const parseCheckoutField = (value: unknown): PolarCheckoutField | null => {
  if (
    !isRecord(value) ||
    typeof value.required !== "boolean" ||
    !isRecord(value.custom_field) ||
    typeof value.custom_field.slug !== "string" ||
    typeof value.custom_field.type !== "string"
  ) {
    return null;
  }
  return {
    required: value.required,
    slug: value.custom_field.slug,
    type: value.custom_field.type,
  };
};

const parsePolarProduct = (value: unknown): PolarProductRecord | null => {
  if (
    !isRecord(value) ||
    typeof value.id !== "string" ||
    typeof value.is_archived !== "boolean" ||
    typeof value.is_recurring !== "boolean" ||
    !Array.isArray(value.prices) ||
    !Array.isArray(value.benefits)
  ) {
    return null;
  }
  const prices: PolarPrice[] = [];
  for (const item of value.prices) {
    const parsed = parsePolarPrice(item);
    if (parsed !== null) {
      prices.push(parsed);
    }
  }
  const benefits: { id: string }[] = [];
  for (const item of value.benefits) {
    if (isRecord(item) && typeof item.id === "string") {
      benefits.push({ id: item.id });
    }
  }
  const checkoutFields: PolarCheckoutField[] = [];
  if (Array.isArray(value.attached_custom_fields)) {
    for (const item of value.attached_custom_fields) {
      const parsed = parseCheckoutField(item);
      if (parsed !== null) {
        checkoutFields.push(parsed);
      }
    }
  }
  return {
    benefits,
    checkout_fields: checkoutFields,
    id: value.id,
    is_archived: value.is_archived,
    is_recurring: value.is_recurring,
    prices,
  };
};

const parsePolarProducts = (payload: unknown): PolarProductRecord[] => {
  if (!isRecord(payload) || !Array.isArray(payload.items)) {
    return [];
  }
  const parsed: PolarProductRecord[] = [];
  for (const item of payload.items) {
    const product = parsePolarProduct(item);
    if (product !== null) {
      parsed.push(product);
    }
  }
  return parsed;
};

// What GET /api/store reports, for the daily store watch (factory/release/store_watch.py) to judge
// against studio.json and the release pipeline's POLAR_BENEFITS: for each item the site offers,
// whether POLAR_PRODUCT_IDS names its Polar product, and what Polar tells this deployment's token
// about that product. Asking Polar is what shows the token still works.
//
// It never says the token or a product id. A benefit appears only as the SHA-256 of its id, enough
// for the watch to match it with POLAR_BENEFITS. A checkout field appears as its slug, its type and
// whether the checkout requires it, which the checkout page shows anyone: the watch looks for the
// email list's checkbox (OPT_IN_FIELD in email-list.ts) among them.
export const OFFERED: string[] = [...PAID_SLUGS, BUNDLE].map(storeKey);

const sha256 = (text: string): string =>
  createHash("sha256").update(text).digest("hex");

const facts = (product: PolarProductRecord): PolarProductFacts => ({
  benefits: product.benefits.map(({ id }) => sha256(id)),
  checkout_fields: product.checkout_fields.map(({ slug, type, required }) => ({
    required,
    slug,
    type,
  })),
  is_archived: product.is_archived,
  is_recurring: product.is_recurring,
  prices: product.prices.map(
    ({ amount_type, price_amount, price_currency, is_archived }) => ({
      amount_type,
      is_archived,
      price_amount,
      price_currency,
    })
  ),
});

// `polar` is the status of Polar's answer to one read of every configured product: 0 when Polar
// didn't answer, null when there was nothing to ask or no token to ask with.
export const storeStatus = async (
  env: StoreEnv = process.env,
  send: FetchLike = fetch,
  keys: readonly string[] = OFFERED
): Promise<StoreStatusReport> => {
  const ids = polarProductIds(env);
  const token = env.POLAR_ACCESS_TOKEN;
  const hasToken = typeof token === "string" && token.length > 0;
  const status: StoreStatusReport = {
    items: {},
    polar: null,
    server: env.POLAR_SERVER === "production" ? "production" : "sandbox",
    token: hasToken,
  };
  const asked = keys.filter((key) => {
    const id = ids[key];
    return typeof id === "string" && id.length > 0;
  });
  let products = new Map<string, PolarProductRecord>();
  if (hasToken && asked.length > 0) {
    const query = new URLSearchParams([
      ...asked.map((key): [string, string] => ["id", ids[key] ?? ""]),
      ["limit", "100"],
    ]);
    try {
      const response = await send(`${polarApi(env)}/products/?${query}`, {
        headers: polarHeaders(env),
        signal: AbortSignal.timeout(8000),
      });
      status.polar = response.status;
      if (response.ok) {
        const payload: unknown = await response.json();
        products = new Map(
          parsePolarProducts(payload).map((product) => [product.id, product])
        );
      }
    } catch (error) {
      console.error(error);
      status.polar = 0;
    }
  }
  for (const key of keys) {
    const id = ids[key];
    const configured = typeof id === "string" && id.length > 0;
    const product = configured ? products.get(id) : undefined;
    status.items[key] = {
      configured,
      product: product === undefined ? null : facts(product),
    };
  }
  return status;
};
