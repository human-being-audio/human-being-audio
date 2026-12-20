import type { ImageResponse } from "next/og";

import { PRODUCTS } from "../lib/catalog.ts";
import { rootShareCard } from "../lib/metadata.ts";
import { shareImage } from "./share-image.tsx";

export { SHARE_SIZE as size } from "./share-image.tsx";
export const alt = "Human Being Audio: source-available audio plugins";
export const contentType = "image/png";

const Image = (): ImageResponse => shareImage(rootShareCard(PRODUCTS));

export default Image;
