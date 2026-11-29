"use client";
import { useEffect } from "react";

// Mounts the interactive sculpture onto the server-rendered hero dock and stage. It renders
// nothing, so the hero markup and the product catalogue it reads stay out of the client bundle.
export default function SculptureMount() {
  useEffect(() => {
    let teardown = null;
    let cancelled = false;
    import("./sculpture.js")
      .then((mod) => {
        if (cancelled) return;
        teardown = mod.mountSculpture?.() ?? null;
      })
      .catch((err) => {
        // A chunk-load failure (e.g. deploy skew) would otherwise leave the dock on "3D: loading…".
        if (cancelled) return;
        const root = document.documentElement;
        root.dataset.stage = "fallback";
        const backend = document.querySelector("[data-backend]");
        if (backend) backend.textContent = "3D unavailable";
        teardown = () => delete root.dataset.stage;
        console.warn("[stage]", err);
      });
    return () => {
      cancelled = true;
      teardown?.();
    };
  }, []);
  return null;
}
