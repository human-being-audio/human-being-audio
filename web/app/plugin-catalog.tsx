import Link from "next/link";

import type { Product, ProductFamily, ProductSlug } from "../lib/catalog.ts";
import { FAMILIES, PRODUCTS } from "../lib/catalog.ts";
import { collectionPath, shelfCollectionSlug } from "../lib/collections.ts";
import type { ProductRelease } from "../lib/releases.ts";
import { STOCKED_SHELVES } from "../lib/storefront.ts";
import PluginCard from "./plugin-card.tsx";

export { priceLabel } from "./plugin-card.tsx";

// What the Show chips offer besides everything: each family, then the free plug-ins.
const FILTERS: readonly { id: ProductFamily | "free"; label: string }[] = [
  ...FAMILIES,
  { id: "free", label: "Free" },
];

const countIn = (filter: ProductFamily | "free"): number =>
  PRODUCTS.filter(({ family, tier }) => family === filter || tier === filter)
    .length;

export const StageWindow = ({ firstProduct }: { firstProduct: Product }) => (
  <div
    aria-hidden="true"
    className="stage-window grab"
    data-az="0.65"
    data-elv="0.3"
    data-grab=""
    data-shot=""
    data-zoom="1.08"
  >
    <p className="window-label">
      <b data-window-name="">{firstProduct.name}</b>
      <span className="mono muted" data-window-kind="" />
    </p>
  </div>
);

export interface PluginCatalogProps {
  errors: ReadonlyMap<ProductSlug, unknown>;
  headingLevel?: "h2" | "h3";
  isNew: ReadonlySet<ProductSlug>;
  releases: readonly ProductRelease[];
  showFilter?: boolean;
  showLinks?: boolean;
  unavailable: boolean;
}

const PluginCatalog = ({
  errors,
  headingLevel = "h3",
  isNew,
  releases,
  showFilter = true,
  showLinks = false,
  unavailable,
}: PluginCatalogProps) => {
  const ShelfHeading = headingLevel;
  const cardHeadingLevel = headingLevel === "h2" ? "h3" : "h4";
  return (
    <>
      {showFilter && (
        <fieldset aria-label="Show" className="filter">
          <label className="chip">
            <input defaultChecked name="show" type="radio" value="all" />
            All <span className="chip__count">{PRODUCTS.length}</span>
          </label>
          {FILTERS.map(({ id, label }) => (
            <label className="chip" key={id}>
              <input name="show" type="radio" value={id} />
              {label} <span className="chip__count">{countIn(id)}</span>
            </label>
          ))}
        </fieldset>
      )}
      <div className="catalog__grid">
        <div className="catalog__list">
          {STOCKED_SHELVES.map(({ shelf, products }) => (
            <div className="shelf" data-family={shelf.family} key={shelf.id}>
              <div className="shelf__head">
                <ShelfHeading className="shelf__title">
                  <Link href={collectionPath(shelfCollectionSlug(shelf.id))}>
                    {shelf.label}
                  </Link>
                </ShelfHeading>
                <p className="shelf__meta mono">
                  {FAMILIES.find(({ id }) => id === shelf.family)?.label}
                  <span className="shelf__count"> · {products.length}</span>
                </p>
              </div>
              {products.map((product) => (
                <PluginCard
                  headingLevel={cardHeadingLevel}
                  isNew={isNew.has(product.slug)}
                  key={product.slug}
                  product={product}
                  release={releases.find((r) => r.product === product.slug)}
                  showLinks={showLinks}
                  unavailable={unavailable || errors.has(product.slug)}
                />
              ))}
            </div>
          ))}
        </div>
        <StageWindow firstProduct={PRODUCTS[0]} />
      </div>
    </>
  );
};

export default PluginCatalog;
