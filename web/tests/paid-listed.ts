import { registerHooks } from "node:module";

// The second test pass exercises the opposite of the checked-in storefront state.
const OFF = "export const PAID_PRODUCTS_LISTED: boolean = false;";
const ON = "export const PAID_PRODUCTS_LISTED: boolean = true;";

registerHooks({
  load(url, context, nextLoad) {
    const loaded = nextLoad(url, context);
    if (!url.endsWith("/web/lib/listing.ts")) {
      return loaded;
    }
    const { source: raw } = loaded;
    const source =
      typeof raw === "string" ? raw : new TextDecoder().decode(raw);
    const current = source.includes(ON) ? ON : OFF;
    if (!source.includes(current)) {
      throw new Error(
        "Update the listing test hook to match web/lib/listing.ts"
      );
    }
    return {
      ...loaded,
      source: source.replace(current, current === ON ? OFF : ON),
    };
  },
});
