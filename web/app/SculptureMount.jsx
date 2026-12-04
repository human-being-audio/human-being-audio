"use client";
import { usePathname } from "next/navigation";
import { useEffect, useRef } from "react";

// Mounts the site-wide sculpture once, from the root layout, and rebinds it to each page after a
// navigation: the page's shots, grab zones, catalogue cards and dock are found by their data
// attributes. The stage (renderer, compiled forms, camera) survives the navigation, so the
// sculpture glides from where it stood on the last page to its place on the next. Renders nothing.
export default function SculptureMount() {
  const pathname = usePathname();
  const sculpture = useRef(null);

  useEffect(() => {
    let cancelled = false;
    import("./sculpture.js")
      .then(({ createSculpture }) => {
        if (cancelled) return;
        sculpture.current = createSculpture();
        sculpture.current.bind();
      })
      .catch((err) => {
        // A chunk-load failure (e.g. deploy skew) would otherwise leave the dock on "3D: loading…".
        if (cancelled) return;
        document.documentElement.dataset.stage = "fallback";
        const backend = document.querySelector("[data-backend]");
        if (backend) backend.textContent = "3D unavailable";
        console.warn("[stage]", err);
      });
    return () => {
      cancelled = true;
      sculpture.current?.dispose();
      sculpture.current = null;
      delete document.documentElement.dataset.stage;
    };
  }, []);

  useEffect(() => {
    sculpture.current?.bind();
  }, [pathname]);

  return null;
}
