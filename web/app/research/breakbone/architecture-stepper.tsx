"use client";

import type { KeyboardEvent } from "react";
import { useRef, useState } from "react";

import { PIPELINE_STEPS } from "../../../lib/breakbone-paper.ts";

interface NodeSpec {
  readonly index: number;
  readonly x: number;
  readonly width: number;
  readonly roman: string;
  readonly line1: string;
  readonly line2: string;
}

const DIAGRAM_NODES: readonly NodeSpec[] = [
  {
    index: 0,
    line1: "4-Ch Stereo",
    line2: "Front-End",
    roman: "I",
    width: 118,
    x: 16,
  },
  {
    index: 1,
    line1: "6-L 9-Class",
    line2: "Conformer",
    roman: "II",
    width: 126,
    x: 164,
  },
  {
    index: 2,
    line1: "27-Ch Roll +",
    line2: "3× FiLM",
    roman: "III",
    width: 126,
    x: 320,
  },
  {
    index: 3,
    line1: "U-Net De-Mix",
    line2: "+ FIS-RoPE",
    roman: "IV",
    width: 126,
    x: 476,
  },
  {
    index: 4,
    line1: "Exact-Null",
    line2: "Proj + BBM2",
    roman: "V",
    width: 132,
    x: 632,
  },
] as const;

const PANEL_ID = "pipeline-panel";
const LAST_STEP = PIPELINE_STEPS.length - 1;

// Where a key moves the tabs' focus, wrapping at the ends, or null for a key that isn't theirs.
const stepForKey = (key: string, from: number): number | null => {
  switch (key) {
    case "ArrowLeft": {
      return from === 0 ? LAST_STEP : from - 1;
    }
    case "ArrowRight": {
      return from === LAST_STEP ? 0 : from + 1;
    }
    case "Home": {
      return 0;
    }
    case "End": {
      return LAST_STEP;
    }
    default: {
      return null;
    }
  }
};

export const ArchitectureStepper = () => {
  const [active, setActive] = useState(0);
  const tabs = useRef<(HTMLButtonElement | null)[]>([]);
  const current = PIPELINE_STEPS[active] ?? PIPELINE_STEPS[0];

  const stepBy = (delta: number) => {
    setActive(
      (prev) => (prev + delta + PIPELINE_STEPS.length) % PIPELINE_STEPS.length
    );
  };

  const handleKeyDown = (event: KeyboardEvent<HTMLButtonElement>) => {
    const next = stepForKey(event.key, active);
    if (next === null || event.altKey || event.ctrlKey || event.metaKey) {
      return;
    }
    event.preventDefault();
    setActive(next);
    tabs.current[next]?.focus();
  };

  return (
    <div className="codex-stepper">
      <div
        aria-label="Breakbone pipeline stages"
        className="codex-stepper__tabs"
        role="tablist"
      >
        {PIPELINE_STEPS.map((step, index) => (
          <button
            aria-controls={PANEL_ID}
            aria-selected={index === active}
            className="codex-step-btn"
            id={`pipeline-tab-${step.id}`}
            key={step.id}
            onClick={() => {
              setActive(index);
            }}
            onKeyDown={handleKeyDown}
            ref={(tab) => {
              tabs.current[index] = tab;
            }}
            role="tab"
            tabIndex={index === active ? 0 : -1}
            type="button"
          >
            <span>{step.roman}.</span>
            <span>{step.title}</span>
          </button>
        ))}
      </div>

      <div className="codex-stepper__canvas">
        <svg
          aria-label={`Breakbone pipeline diagram highlighting stage ${current.roman}: ${current.title}`}
          className="codex-stepper__svg"
          role="img"
          viewBox="0 0 780 186"
        >
          <title>
            Breakbone five-stage event-conditioned 8-stem De-Mix separation
            pipeline
          </title>

          {/* Top skip bus: raw 48 kHz complex STFT feeding De-Mix Trunk and Mixture Projection */}
          <path
            d="M 75 44 L 75 20 L 539 20 L 539 44"
            fill="none"
            opacity={active === 3 || active === 4 ? "0.95" : "0.42"}
            stroke="var(--codex-lapis)"
            strokeDasharray="4 3"
            strokeWidth="1.5"
          />
          <path
            d="M 539 20 L 698 20 L 698 44"
            fill="none"
            opacity={active === 4 ? "1" : "0.45"}
            stroke="var(--codex-lapis)"
            strokeDasharray="4 3"
            strokeWidth="1.5"
          />
          <text
            fill="var(--codex-lapis)"
            fontFamily="var(--font-mono)"
            fontSize="9.5"
            textAnchor="middle"
            x="388"
            y="14"
          >
            48 kHz Stereo Complex STFT Z_mix (513 bins · hop 256 = 5.33 ms) →
            Exact 8-Stem Mixture Consistency
          </text>

          {/* Connecting arrows between the 5 sequential modules */}
          {DIAGRAM_NODES.slice(0, -1).map((node, i) => {
            const x1 = node.x + node.width;
            const x2 = (DIAGRAM_NODES[i + 1]?.x ?? x1 + 30) - 4;
            const lit = active === i || active === i + 1;
            return (
              <g key={node.roman}>
                <line
                  opacity={lit ? "1" : "0.45"}
                  stroke={lit ? "var(--codex-gold)" : "var(--codex-muted)"}
                  strokeWidth={lit ? "2" : "1.3"}
                  x1={x1}
                  x2={x2}
                  y1="96"
                  y2="96"
                />
                <polygon
                  fill={lit ? "var(--codex-gold)" : "var(--codex-muted)"}
                  opacity={lit ? "1" : "0.45"}
                  points={`${x2 + 4},96 ${x2 - 3},92 ${x2 - 3},100`}
                />
              </g>
            );
          })}

          {/* Five illuminated pipeline blocks */}
          {DIAGRAM_NODES.map((node) => {
            const isSelected = node.index === active;
            return (
              <g key={node.roman}>
                <rect
                  fill={
                    isSelected ? "var(--codex-gold-soft)" : "var(--codex-folio)"
                  }
                  height="98"
                  rx="4"
                  stroke={
                    isSelected ? "var(--codex-gold)" : "var(--codex-hairline)"
                  }
                  strokeWidth={isSelected ? "2" : "1.1"}
                  width={node.width}
                  x={node.x}
                  y="46"
                />
                <text
                  fill={isSelected ? "var(--codex-gold)" : "var(--codex-muted)"}
                  fontFamily="var(--font-mono)"
                  fontSize="10"
                  fontWeight="600"
                  textAnchor="middle"
                  x={node.x + node.width / 2}
                  y="68"
                >
                  STAGE {node.roman}
                </text>
                <text
                  fill="var(--codex-ink)"
                  fontFamily="var(--font-sans)"
                  fontSize="12"
                  fontWeight="700"
                  textAnchor="middle"
                  x={node.x + node.width / 2}
                  y="95"
                >
                  {node.line1}
                </text>
                <text
                  fill="var(--codex-ink)"
                  fontFamily="var(--font-sans)"
                  fontSize="12"
                  fontWeight="700"
                  textAnchor="middle"
                  x={node.x + node.width / 2}
                  y="113"
                >
                  {node.line2}
                </text>
              </g>
            );
          })}

          {/* Bottom annotation bar showing MIDI branch and 8-stem output */}
          <path
            d="M 227 144 L 227 168 L 246 168"
            fill="none"
            opacity={active === 1 ? "1" : "0.55"}
            stroke="var(--codex-rubric)"
            strokeWidth="1.4"
          />
          <text
            className="codex-svg-midi-label"
            fill="var(--codex-rubric)"
            fontFamily="var(--font-mono)"
            fontSize="8.6"
            x="252"
            y="171"
          >
            Sub-ms GM MIDI + Event Pills (9 classes)
          </text>
          <text
            className="codex-svg-stem-label"
            fill="var(--codex-gold)"
            fontFamily="var(--font-mono)"
            fontSize="8.6"
            textAnchor="end"
            x="764"
            y="171"
          >
            8 Stems · ∑ S̃_k ≡ Z_mix
          </text>
        </svg>
      </div>

      <div
        aria-labelledby={`pipeline-tab-${current.id}`}
        className="codex-stepper__panel"
        id={PANEL_ID}
        role="tabpanel"
      >
        <div>
          <div className="codex-stepper__meta">
            <span>{current.summary}</span>
            <span>{current.tensorShape}</span>
            <span>{current.costNote}</span>
          </div>
          <p className="codex-stepper__desc">{current.detail}</p>
        </div>
        <div className="codex-stepper__controls">
          <button
            className="codex-copy-btn"
            onClick={() => {
              stepBy(-1);
            }}
            type="button"
          >
            Prev
          </button>
          <button
            className="codex-copy-btn"
            onClick={() => {
              stepBy(1);
            }}
            type="button"
          >
            Next
          </button>
        </div>
      </div>
    </div>
  );
};
