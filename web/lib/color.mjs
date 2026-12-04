// OKLCH, the space the site's CSS picks every plug-in's colour in (lib/catalog.mjs `hue`), for the
// places CSS can't reach: the 3D stage's lights (linear sRGB) and the share images (hex sRGB).
// Björn Ottosson's OKLab matrices; out-of-gamut channels clip.

const clip = (v) => Math.min(1, Math.max(0, v));

export function oklchToLinearSrgb(L, C, hueDeg) {
  const h = (hueDeg * Math.PI) / 180;
  const a = C * Math.cos(h);
  const b = C * Math.sin(h);
  const l = (L + 0.3963377774 * a + 0.2158037573 * b) ** 3;
  const m = (L - 0.1055613458 * a - 0.0638541728 * b) ** 3;
  const s = (L - 0.0894841775 * a - 1.291485548 * b) ** 3;
  return [
    clip(4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s),
    clip(-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s),
    clip(-0.0041960863 * l - 0.7034186147 * m + 1.707614701 * s),
  ];
}

const encode = (v) => (v <= 0.0031308 ? 12.92 * v : 1.055 * v ** (1 / 2.4) - 0.055);

export function oklchToHex(L, C, hueDeg) {
  return (
    "#" +
    oklchToLinearSrgb(L, C, hueDeg)
      .map((v) => Math.round(encode(v) * 255).toString(16).padStart(2, "0"))
      .join("")
  );
}
