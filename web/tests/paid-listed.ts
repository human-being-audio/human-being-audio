import { registerHooks } from "node:module";

// `node --import ./tests/paid-listed.ts --test` runs the suite as the site runs once
// lib/listing.ts's PAID_PRODUCTS_LISTED is true, so `npm test` holds the store, the bundle and
// every paid plug-in's pages to their tests while they are hidden, and the pull request that
// lists them again changes one line.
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
    if (source.includes(ON)) {
      return loaded;
    }
    if (!source.includes(OFF)) {
      throw new Error(
        `web/lib/listing.ts no longer says "${OFF}": update tests/paid-listed.ts to turn it on`
      );
    }
    return { ...loaded, source: source.replace(OFF, ON) };
  },
});
