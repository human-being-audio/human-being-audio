import type { StaticImageData } from "next/image";

import mark from "../../design/studio/mark.svg";

const isStaticImageData = (value: unknown): value is StaticImageData =>
  typeof value === "object" &&
  value !== null &&
  "src" in value &&
  typeof value.src === "string" &&
  "width" in value &&
  typeof value.width === "number" &&
  "height" in value &&
  typeof value.height === "number";

const markAsset: unknown = mark;
export const markImage: StaticImageData = isStaticImageData(markAsset)
  ? markAsset
  : { height: 24, src: "", width: 24 };
