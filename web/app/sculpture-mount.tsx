"use client";

import { usePathname } from "next/navigation";
import { useEffect, useRef } from "react";

import type { SculptureController } from "./sculpture.ts";

const loadSculpture = async () => await import("./sculpture.ts");

// Mounts the site-wide sculpture lazily on the first route that actually renders a [data-shot]
// stage, then rebinds it on client-side navigations so the stage survives across pages while
// prose, FAQ, learn, and manual pages download zero bytes of sculpture code.
const SculptureMount = () => {
  const pathname = usePathname();
  const sculpture = useRef<SculptureController | null>(null);
  const loading = useRef(false);
  const unmounted = useRef(false);

  useEffect(() => {
    unmounted.current = false;
    return () => {
      unmounted.current = true;
      sculpture.current?.dispose();
      sculpture.current = null;
      delete document.documentElement.dataset.stage;
    };
  }, []);

  useEffect(() => {
    if (pathname.length === 0) {
      return;
    }
    if (sculpture.current !== null) {
      sculpture.current.bind();
      return;
    }
    if (document.querySelector("[data-shot]") === null || loading.current) {
      return;
    }
    loading.current = true;
    const mount = async () => {
      try {
        const { createSculpture } = await loadSculpture();
        if (unmounted.current) {
          loading.current = false;
          return;
        }
        sculpture.current = createSculpture();
        sculpture.current.bind();
      } catch (error) {
        // A chunk-load failure (e.g. deploy skew) would otherwise leave the dock on "3D: loading…".
        if (unmounted.current) {
          loading.current = false;
          return;
        }
        document.documentElement.dataset.stage = "fallback";
        const backend = document.querySelector("[data-backend]");
        if (backend !== null) {
          backend.textContent = "3D unavailable";
        }
        console.warn("[stage]", error);
      }
      loading.current = false;
    };
    mount().catch(() => {
      // Handled inside mount().
    });
  }, [pathname]);

  return null;
};

export default SculptureMount;
