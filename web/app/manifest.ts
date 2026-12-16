import type { MetadataRoute } from "next";

import { STUDIO } from "../lib/catalog.ts";
import { SITE_DESCRIPTION } from "../lib/metadata.ts";

const manifest = (): MetadataRoute.Manifest => ({
  background_color: "#09090b",
  description: SITE_DESCRIPTION,
  display: "standalone",
  icons: [
    {
      sizes: "any",
      src: "/favicon.ico",
      type: "image/x-icon",
    },
    {
      sizes: "192x192",
      src: "/logo.png",
      type: "image/png",
    },
  ],
  name: STUDIO.publisher,
  short_name: "HBA",
  start_url: "/",
  theme_color: "#09090b",
});

export default manifest;
