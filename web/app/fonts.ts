import localFont from "next/font/local";

// next/font serves the files under a hashed name and preloads them, so on a quick connection they
// arrive before the first paint. The family names stay the ones app/globals.css asks for; the
// fallbacks are app/font-fallbacks.css, sized to these files.
export const anybody = localFont({
  adjustFontFallback: false,
  declarations: [
    { prop: "font-family", value: "Anybody" },
    { prop: "font-stretch", value: "50% 150%" },
  ],
  display: "swap",
  src: "../node_modules/@fontsource-variable/anybody/files/anybody-latin-standard-normal.woff2",
  variable: "--font-anybody",
  weight: "100 900",
});

export const martianMono = localFont({
  adjustFontFallback: false,
  declarations: [
    { prop: "font-family", value: "Martian Mono" },
    { prop: "font-stretch", value: "75% 112.5%" },
  ],
  display: "swap",
  src: "../node_modules/@fontsource-variable/martian-mono/files/martian-mono-latin-standard-normal.woff2",
  variable: "--font-martian-mono",
  weight: "100 800",
});
