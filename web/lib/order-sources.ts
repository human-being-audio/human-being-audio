// Orders and revenue by where each buyer came from, read from Polar's orders
// (GET /v1/orders/, https://polar.sh/docs/api-reference/orders/list). The checkout's utm_*
// metadata is copied to its order; Polar's CSV export has no metadata column, so this reads the
// API's JSON. Amounts are Polar's, in cents of the order's own currency.

const NONE = "(none)";

// Orders that kept some money. Pending, draft, void and wholly refunded ones didn't.
const SOLD = new Set(["paid", "partially_refunded"]);

export interface SoldOrder {
  source: string;
  medium: string;
  campaign: string;
  currency: string;
  // net_amount less refunded_amount: what the order earned before tax.
  revenue: number;
}

export interface SourceRow {
  source: string;
  medium: string;
  campaign: string;
  orders: number;
  revenue: Record<string, number>;
}

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null && !Array.isArray(value);

const label = (metadata: Record<string, unknown>, key: string): string => {
  const value = metadata[key];
  return typeof value === "string" && value.length > 0 ? value : NONE;
};

const cents = (value: unknown): number =>
  typeof value === "number" && Number.isFinite(value) ? value : 0;

// The orders in one saved API answer: a page ({ items: [...] }), a list of pages, or a list of
// orders. Anything that isn't an order that kept some money is skipped.
export const soldOrders = (payload: unknown): SoldOrder[] => {
  const entries: unknown[] = Array.isArray(payload) ? payload : [payload];
  return entries.flatMap((entry): SoldOrder[] => {
    if (!isRecord(entry)) {
      return [];
    }
    if (Array.isArray(entry.items) && !("status" in entry)) {
      return soldOrders(entry.items);
    }
    if (
      typeof entry.status !== "string" ||
      !SOLD.has(entry.status) ||
      typeof entry.currency !== "string"
    ) {
      return [];
    }
    const metadata = isRecord(entry.metadata) ? entry.metadata : {};
    return [
      {
        campaign: label(metadata, "utm_campaign"),
        currency: entry.currency.toUpperCase(),
        medium: label(metadata, "utm_medium"),
        revenue: cents(entry.net_amount) - cents(entry.refunded_amount),
        source: label(metadata, "utm_source"),
      },
    ];
  });
};

// One row per source, medium and campaign, the most orders first: revenue in different
// currencies doesn't add up.
export const bySource = (orders: readonly SoldOrder[]): SourceRow[] => {
  const rows = new Map<string, SourceRow>();
  for (const order of orders) {
    const key = JSON.stringify([order.source, order.medium, order.campaign]);
    const row = rows.get(key) ?? {
      campaign: order.campaign,
      medium: order.medium,
      orders: 0,
      revenue: {},
      source: order.source,
    };
    row.orders += 1;
    row.revenue[order.currency] =
      (row.revenue[order.currency] ?? 0) + order.revenue;
    rows.set(key, row);
  }
  return [...rows.values()].toSorted(
    (a, b) =>
      b.orders - a.orders ||
      a.source.localeCompare(b.source) ||
      a.medium.localeCompare(b.medium) ||
      a.campaign.localeCompare(b.campaign)
  );
};

const money = (revenue: Record<string, number>): string =>
  Object.entries(revenue)
    .toSorted(([a], [b]) => a.localeCompare(b))
    .map(([currency, amount]) => `${currency} ${(amount / 100).toFixed(2)}`)
    .join(", ");

// A plain table for a terminal, columns padded to their widest cell.
export const formatReport = (rows: readonly SourceRow[]): string => {
  const table = [
    ["source", "medium", "campaign", "orders", "revenue"],
    ...rows.map((row) => [
      row.source,
      row.medium,
      row.campaign,
      String(row.orders),
      money(row.revenue),
    ]),
  ];
  const widths = table[0]?.map((_, column) =>
    Math.max(...table.map((cells) => cells[column]?.length ?? 0))
  );
  return table
    .map((cells) =>
      cells
        .map((cell, column) => cell.padEnd(widths?.[column] ?? 0))
        .join("  ")
        .trimEnd()
    )
    .join("\n");
};
