"use client";

import dynamic from "next/dynamic";

// Next splits a client component from a page's code only where another client file imports it: this
// one keeps the guide out of every other lesson.
const LazyPoleFieldGuide = dynamic(
  async () => await import("./pole-field-guide.tsx")
);

export default LazyPoleFieldGuide;
