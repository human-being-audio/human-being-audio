"use client";

import Link from "next/link";
import type { CSSProperties } from "react";
import { useState } from "react";

import { REPO } from "./components/guide-primitives.tsx";
import Lab1UnitCircle from "./components/lab1-unit-circle.tsx";
import Lab2MorphStability from "./components/lab2-morph-stability.tsx";
import Lab3MorphCube from "./components/lab3-morph-cube.tsx";
import Lab4AdaaDrive from "./components/lab4-adaa-drive.tsx";
import Lab5BurgImprint from "./components/lab5-burg-imprint.tsx";
import { usePoleFieldAudio } from "./components/use-pole-field-audio.ts";
import type {
  AudioLabId,
  ReadingDepth,
  SharedLabProps,
} from "./components/use-pole-field-audio.ts";

type HueStyle = CSSProperties & { "--hue": number };

const hueStyle = (hue: number): HueStyle => ({ "--hue": hue });

const DEPTH_OPTIONS: readonly (readonly [ReadingDepth, string])[] = [
  ["musician", "Musician"],
  ["both", "Both Layers"],
  ["engineer", "DSP Engineer"],
];

const getAudioButtonLabel = (
  activeAudioLab: AudioLabId | null,
  audioStatus: string
): string => {
  if (activeAudioLab !== null) {
    return `Stop Audio (${audioStatus})`;
  }
  if (audioStatus === "Idle") {
    return "Audition Pole Field";
  }
  return `Audition Pole Field (${audioStatus})`;
};

export interface PoleFieldGuideProps {
  hue: number;
  presetCount: number;
}

// The server page passes the catalogue's hue and preset count, keeping lib/catalog.ts off the client.
const PoleFieldGuide = ({ hue, presetCount }: PoleFieldGuideProps) => {
  const [depth, setDepth] = useState<ReadingDepth>("both");
  const {
    activeAudioLab,
    audioStatus,
    toggleLabAudio,
    stopAllAudio,
    postAudioState,
  } = usePoleFieldAudio();

  const showMusician = depth === "musician" || depth === "both";
  const showEngineer = depth === "engineer" || depth === "both";
  const sharedLabProps: SharedLabProps = {
    depth,
    showMusician,
    showEngineer,
    activeAudioLab,
    toggleLabAudio,
    postAudioState,
  };

  return (
    <main id="main" className="fg-main" style={hueStyle(hue)}>
      {/* Hero */}
      <section className="fg-hero">
        <div className="wrap fg-hero__grid">
          <div>
            <p className="fg-eyebrow">
              <Link href="/learn">DSP Field Guides</Link> · Chapter 01 · Pole
              Field
            </p>
            <h1 className="fg-title">Painting With Poles.</h1>
            <p className="fg-lede">
              An interactive guide to{" "}
              <strong>14-pole Z-plane morphing filters</strong>, passive
              nonlinear resonance, anti-aliased inter-stage drive, and
              14th-order Burg LPC audio imprinting. Play with live Web Audio
              models right in your browser, then trace every concept down to the
              real shipping C++20 engine.
            </p>
          </div>
          <aside className="fg-manifesto" aria-label="How to read this guide">
            <p
              className="fg-eyebrow"
              style={{ color: `oklch(0.82 0.14 ${hue})` }}
            >
              Two Layers · One Instrument
            </p>
            <p>
              <strong>Layer 1 (Musician):</strong> Plain English, musical
              intuition, and playable live synth benches. Learn <em>why</em> a
              Z-plane filter talks like a vocal tract and chews through neuro
              bass.
            </p>
            <p>
              <strong>Layer 2 (DSP Engineer):</strong> Complex roots on the unit
              circle, Cytomic TPT equations, ADAA2 antiderivatives, and
              line-linked C++20 excerpts straight from{" "}
              <code>products/pole-field/</code>.
            </p>
          </aside>
        </div>
      </section>

      {/* Sticky reading-depth switch and master audio toggle (starts Lab 3, or stops whichever lab is playing) */}
      <section
        className="fg-toolbar"
        aria-label="Guide reading depth and audio control"
      >
        <div className="wrap fg-toolbar__inner">
          <fieldset className="fg-depth-group" aria-label="Reading depth">
            {DEPTH_OPTIONS.map(([id, label]) => (
              <button
                key={id}
                type="button"
                className="fg-depth-btn"
                aria-pressed={depth === id}
                onClick={() => {
                  setDepth(id);
                }}
              >
                {label}
              </button>
            ))}
          </fieldset>

          <button
            type="button"
            className={`fg-audio-pill${activeAudioLab === null ? "" : " fg-audio-pill--on"}`}
            onClick={() => {
              if (activeAudioLab === null) {
                toggleLabAudio("lab3");
              } else {
                stopAllAudio();
              }
            }}
          >
            <span className="fg-led" aria-hidden="true" />
            <span aria-live="polite">
              {getAudioButtonLabel(activeAudioLab, audioStatus)}
            </span>
          </button>
        </div>
      </section>

      <div className="wrap">
        <Lab1UnitCircle {...sharedLabProps} />
        <Lab2MorphStability
          depth={depth}
          showMusician={showMusician}
          showEngineer={showEngineer}
        />
        <Lab3MorphCube {...sharedLabProps} />
        <Lab4AdaaDrive {...sharedLabProps} />
        <Lab5BurgImprint {...sharedLabProps} />

        {/* Closing Copyleft & Studio Download CTA */}
        <section className="fg-chapter" style={{ borderBlockEnd: 0 }}>
          <div className="fg-cta">
            <p
              className="fg-eyebrow"
              style={{ color: `oklch(0.82 0.14 ${hue})` }}
            >
              Open Copyleft Craft · Built by Sean Dearnaley
            </p>
            <h2 style={{ fontSize: "var(--step-2)" }}>
              Read the Code, Compile It Yourself — or Grab the Signed Studio
              Build
            </h2>
            <div className="fg-cta__grid">
              <div
                style={{
                  display: "grid",
                  gap: "0.75rem",
                  alignContent: "start",
                }}
              >
                <p>
                  Everything you just played with runs straight inside{" "}
                  <strong>Pole Field</strong> as a zero-allocation{" "}
                  <code>[[clang::nonblocking]]</code> C++20 VST3, AU, and
                  Standalone morphing filterbank with a 60fps Visage GPU
                  interface, 12 morph cubes, {presetCount} presets, audio-rate
                  FM, and 4 drawable modulation lanes.
                </p>
                <div className="fg-chips">
                  <Link
                    className="fg-cta__btn"
                    href="/plugins/pole-field#offer"
                  >
                    Download Signed macOS / Win / Linux Build
                  </Link>
                  <a
                    className="fg-cta__btn fg-cta__btn--ghost"
                    href={`${REPO}/tree/main/products/pole-field`}
                  >
                    Browse Pole Field C++ on GitHub ↗
                  </a>
                </div>
              </div>
              <div className="fg-code-card">
                <div className="fg-code-card__bar">
                  <span>Compile from source (AGPL-3.0-or-later)</span>
                  <Link href="/learn">All Field Guides →</Link>
                </div>
                <pre>
                  <code>{`git clone ${REPO}.git
cd human-being-audio/products/pole-field
cmake --preset dev
cmake --build --preset dev && ctest --preset dev`}</code>
                </pre>
              </div>
            </div>
          </div>
        </section>
      </div>
    </main>
  );
};

export default PoleFieldGuide;
