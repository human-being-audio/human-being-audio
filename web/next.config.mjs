import path from "node:path";
const root = path.resolve(import.meta.dirname, "..");
export default {
  turbopack: { root },
  outputFileTracingRoot: root,
  poweredByHeader: false,
  images: {
    formats: ["image/avif", "image/webp"],
  },
  // The addresses people guess for the policies lead to the section that answers them. Temporary,
  // so any of them can become a page of its own later without browsers remembering the redirect.
  async redirects() {
    return [
      { source: "/legal", destination: "/terms", permanent: false },
      { source: "/refunds", destination: "/terms#refunds", permanent: false },
      ...["/license", "/licence", "/eula"].map((source) => ({
        source,
        destination: "/terms#license",
        permanent: false,
      })),
    ];
  },
};
