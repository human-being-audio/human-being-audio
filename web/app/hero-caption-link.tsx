"use client";

import Link from "next/link";
import { useEffect, useState } from "react";

export interface HeroPluginDetail {
  readonly href: string;
  readonly kind: string;
  readonly name: string;
}

export const HERO_PLUGIN_EVENT = "hba:hero-plugin";

const isHeroPluginDetail = (value: unknown): value is HeroPluginDetail =>
  typeof value === "object" &&
  value !== null &&
  "href" in value &&
  typeof value.href === "string" &&
  "kind" in value &&
  typeof value.kind === "string" &&
  "name" in value &&
  typeof value.name === "string";

interface HeroCaptionLinkProps {
  readonly initialHref: string;
  readonly initialKind: string;
  readonly initialName: string;
}

const HeroCaptionLink = ({
  initialHref,
  initialKind,
  initialName,
}: HeroCaptionLinkProps) => {
  const [plugin, setPlugin] = useState<HeroPluginDetail>({
    href: initialHref,
    kind: initialKind,
    name: initialName,
  });

  useEffect(() => {
    const onPluginChange = (event: Event): void => {
      if (event instanceof CustomEvent && isHeroPluginDetail(event.detail)) {
        setPlugin(event.detail);
      }
    };
    globalThis.addEventListener(HERO_PLUGIN_EVENT, onPluginChange);
    return () => {
      globalThis.removeEventListener(HERO_PLUGIN_EVENT, onPluginChange);
    };
  }, []);

  return (
    <Link className="grab__now" data-hero-link="" href={plugin.href}>
      <span aria-hidden="true" className="grab__dot" />
      <span className="grab__name" data-hero-name="">
        {plugin.name}
      </span>
      <span className="grab__kind mono" data-hero-kind="">
        {plugin.kind}
      </span>
    </Link>
  );
};

export default HeroCaptionLink;
