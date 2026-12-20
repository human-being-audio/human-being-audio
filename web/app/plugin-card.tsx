import Image from "next/image";
import Link from "next/link";
import type { CSSProperties } from "react";
import { ViewTransition } from "react";

import type { Product } from "../lib/catalog.ts";
import { manualPath } from "../lib/manuals.ts";
import { cardPicture } from "../lib/product-images.ts";
import type { ProductRelease } from "../lib/releases.ts";
import { formatPrice } from "../lib/store.ts";
import { pluginPath } from "../lib/structured-data.ts";
import FormGlyph from "./form-glyph.tsx";

type HueStyle = CSSProperties & { "--hue": number };
const hueStyle = (hue: number): HueStyle => ({ "--hue": hue });

export const releaseLabel = (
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

export interface PluginCardProps {
  readonly headingLevel: "h2" | "h3" | "h4";
  readonly isNew: boolean;
  readonly product: Product;
  readonly release: ProductRelease | undefined;
  readonly showLinks?: boolean;
  readonly unavailable: boolean;
}

// One plug-in card shared by the home page, /plugins, and every /plugins/<collection> hub.
// Clicking anywhere on the card opens the product page (via .card__link::after); optional manual
// and Field Guide links sit cleanly in a footer row above the stretched overlay. Hovering,
// focusing or scrolling to a card shows its sculpture on the stage (app/sculpture.ts).
const PluginCard = ({
  headingLevel,
  isNew,
  product,
  release,
  showLinks = false,
  unavailable,
}: PluginCardProps) => {
  const { slug } = product;
  const CardHeading = headingLevel;
  return (
    <article
      className={showLinks ? "card card--with-links plugin" : "card plugin"}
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
      {showLinks && (
        <div className="card__foot mono">
          <Link href={manualPath(slug)}>Manual →</Link>
          {product.learnHref !== undefined && (
            <Link href={product.learnHref}>Field Guide →</Link>
          )}
        </div>
      )}
    </article>
  );
};

export default PluginCard;
