"use client";

import { track } from "@vercel/analytics";
import { useEffect } from "react";

export default function TrackOnce({ name }) {
  useEffect(() => {
    track(name);
  }, [name]);
  return null;
}
