import Image from "next/image";
import Link from "next/link";
import type { CSSProperties } from "react";
import { ViewTransition } from "react";

import type { Product, ProductFamily, ProductSlug } from "../lib/catalog.ts";
import { FAMILIES, PRODUCTS } from "../lib/catalog.ts";
import { collectionPath, shelfCollectionSlug } from "../lib/collections.ts";
import { cardPicture } from "../lib/product-images.ts";
import type { ProductRelease } from "../lib/releases.ts";
import { formatPrice } from "../lib/store.ts";
import { STOCKED_SHELVES } from "../lib/storefront.ts";
import { pluginPath } from "../lib/structured-data.ts";
import FormGlyph from "./form-glyph.tsx";

type HueStyle = CSSProperties & { "--hue": number };
const hueStyle = (hue: number): HueStyle => ({ "--hue": hue });

const releaseLabel = (
  release: ProductRelease | undefined,
  unavailable: boolean
): string => {
  if (release !== undefined) {
    return `v${release.version}`;
  }
  return unavailable ? "Status unavailable" : "Coming soon";
};

export const priceLabel = (product: Product): string =>
  product.tier === "free" ? "Free" : formatPrice(product.price);

// What the Show chips offer besides everything: each family, then the free plug-ins.
const FILTERS: readonly { id: ProductFamily | "free"; label: string }[] = [
  ...FAMILIES,
  { id: "free", label: "Free" },
];

const countIn = (filter: ProductFamily | "free"): number =>
  PRODUCTS.filter(({ family, tier }) => family === filter || tier === filter)
    .length;

interface CardProps {
  headingLevel: "h2" | "h3";
  isNew: boolean;
  product: Product;
  release: ProductRelease | undefined;
  unavailable: boolean;
}

// One plug-in in the catalogue: a link to its page. Hovering, focusing or scrolling to it shows its
// sculpture on the stage (app/sculpture.ts reads the data attributes).
const Card = ({
  headingLevel,
  isNew,
  product,
  release,
  unavailable,
}: CardProps) => {
  const { slug } = product;
  const CardHeading = headingLevel === "h2" ? "h3" : "h4";
  return (
    <article
      className="card plugin"
      data-bpm={product.bpm}
      data-family={product.family}
      data-form={product.form}
      data-href={pluginPath(slug)}
      data-hue={product.hue}
      data-kind={product.kind}
      data-plugin={slug}
      data-tier={product.tier}
      id={slug}
      style={hueStyle(product.hue)}
    >
      <div className="card__frame">
        <Image
          alt={`${product.name} ${product.kind} plugin interface`}
          className="card__shot"
          sizes="(max-width: 46rem) 92vw, (max-width: 72rem) 46vw, 26rem"
          src={cardPicture(slug)}
        />
        {isNew && <span className="flag mono">New</span>}
      </div>
      <div className="card__body">
        <p className="card__kind mono">
          <FormGlyph form={product.form} />
          <span>{product.kind}</span>
        </p>
        <CardHeading className="card__name">
          <Link
            className="card__link"
            href={pluginPath(slug)}
            transitionTypes={["nav-forward"]}
          >
            <ViewTransition
              default="none"
              name={`plugin-${slug}`}
              share="morph"
            >
              <span>{product.name}</span>
            </ViewTransition>
          </Link>
        </CardHeading>
        <p className="card__tagline">{product.tagline}</p>
        <p className="card__meta mono">
          <span className="badge" data-tier={product.tier}>
            {priceLabel(product)}
          </span>
          <span className="muted">{releaseLabel(release, unavailable)}</span>
        </p>
      </div>
    </article>
  );
};

export interface PluginCatalogProps {
  errors: ReadonlyMap<ProductSlug, unknown>;
  headingLevel?: "h2" | "h3";
  isNew: ReadonlySet<ProductSlug>;
  releases: readonly ProductRelease[];
  unavailable: boolean;
}

const PluginCatalog = ({
  errors,
  headingLevel = "h3",
  isNew,
  releases,
  unavailable,
}: PluginCatalogProps) => {
  const ShelfHeading = headingLevel;
  return (
    <>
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
                <Card
                  headingLevel={headingLevel}
                  isNew={isNew.has(product.slug)}
                  key={product.slug}
                  product={product}
                  release={releases.find((r) => r.product === product.slug)}
                  unavailable={unavailable || errors.has(product.slug)}
                />
              ))}
            </div>
          ))}
        </div>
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
            <b data-window-name="">{PRODUCTS[0].name}</b>
            <span className="mono muted" data-window-kind="" />
          </p>
        </div>
      </div>
    </>
  );
};

export default PluginCatalog;
