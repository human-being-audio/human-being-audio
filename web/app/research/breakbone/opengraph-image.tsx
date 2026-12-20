import { ImageResponse } from "next/og";

import { SHARE_SIZE } from "../../../lib/metadata.ts";

export { SHARE_SIZE as size } from "../../../lib/metadata.ts";
export const alt =
  "Breakbone: Event-Conditioned Exact-Null 8-Stem Neural Drum Break Decompilation research manuscript";
export const contentType = "image/png";

const Image = (): ImageResponse =>
  new ImageResponse(
    <div
      style={{
        backgroundColor: "#080b14",
        backgroundImage:
          "radial-gradient(circle at 82% 24%, rgba(229, 190, 106, 0.22) 0%, transparent 52%), radial-gradient(circle at 14% 84%, rgba(110, 196, 255, 0.18) 0%, transparent 48%)",
        border: "14px solid #0e1322",
        color: "#efe9da",
        display: "flex",
        flexDirection: "column",
        height: "100%",
        justifyContent: "space-between",
        padding: "56px 72px",
        width: "100%",
      }}
    >
      <div
        style={{
          alignItems: "center",
          color: "#f07d63",
          display: "flex",
          fontSize: 22,
          gap: 14,
          letterSpacing: 1.5,
        }}
      >
        <div
          style={{
            backgroundColor: "#f07d63",
            borderRadius: 7,
            height: 14,
            width: 14,
          }}
        />
        SEAN DEARNALEY (SOLE DEV · HUMAN BEING AUDIO) × GEMINI NEON (XHIGH)
      </div>

      <div style={{ display: "flex", flexDirection: "column", gap: 18 }}>
        <div
          style={{
            color: "#e5be6a",
            fontSize: 26,
            letterSpacing: 2,
          }}
        >
          FOLIO I · BREAKBONE TECHNICAL MONOGRAPH
        </div>
        <div
          style={{
            fontSize: 70,
            fontWeight: 700,
            letterSpacing: -2,
            lineHeight: 1.04,
          }}
        >
          Event-Conditioned Exact-Null 8-Stem Neural Drum Decompilation
        </div>
        <div
          style={{
            color: "#a5aec6",
            fontSize: 27,
            lineHeight: 1.35,
            maxWidth: 980,
          }}
        >
          8 phase-coherent stems (Main vs. Ghost Snare, Toms, Clap/Perc) ·
          9-class MIDI · −138.7 dB unity null · 23.83 MB pure C++20 De-Mix
          engine.
        </div>
      </div>

      <div
        style={{
          alignItems: "center",
          color: "#a5aec6",
          display: "flex",
          fontSize: 22,
          gap: 18,
          whiteSpace: "nowrap",
        }}
      >
        <div
          style={{
            border: "2px solid #e5be6a",
            borderRadius: 6,
            color: "#e5be6a",
            display: "flex",
            padding: "6px 16px",
          }}
        >
          +8.81 dB R3 Studio · +5.70 dB 8-Stem R6
        </div>
        <div style={{ display: "flex" }}>48 kHz CC0 Demos · Open Weights</div>
      </div>
    </div>,
    SHARE_SIZE
  );

export default Image;
