"use client";

import { useEffect, useRef, useState } from "react";

interface CopyButtonProps {
  readonly label: string;
  readonly text: string;
}

export const CopyButton = ({ label, text }: CopyButtonProps) => {
  const [copied, setCopied] = useState(false);
  const timerRef = useRef<ReturnType<typeof setTimeout> | null>(null);

  useEffect(
    () => () => {
      if (timerRef.current !== null) {
        clearTimeout(timerRef.current);
      }
    },
    []
  );

  const handleCopy = async () => {
    try {
      await navigator.clipboard.writeText(text);
      setCopied(true);
      if (timerRef.current !== null) {
        clearTimeout(timerRef.current);
      }
      timerRef.current = setTimeout(() => {
        setCopied(false);
      }, 2200);
    } catch {
      setCopied(false);
    }
  };

  return (
    <span>
      <button
        aria-label={label}
        className="codex-copy-btn"
        onClick={() => {
          void handleCopy();
        }}
        type="button"
      >
        {copied ? "Copied" : "Copy"}
      </button>
      <span aria-live="polite" className="codex-sr">
        {copied ? `${label} copied to clipboard.` : ""}
      </span>
    </span>
  );
};
