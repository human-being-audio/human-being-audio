import { ImageResponse } from "next/og";

import { SHARE_SIZE } from "../../../lib/metadata.ts";

export { SHARE_SIZE as size } from "../../../lib/metadata.ts";
export const alt =
  "Breakbone: Event-Conditioned Exact-Null Neural Drum Break Decompilation research manuscript";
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
        AI-AUTHORED RESEARCH MANUSCRIPT · GEMINI NEON (XHIGH) × HUMAN BEING
        AUDIO
      </div>

      <div style={{ display: "flex", flexDirection: "column", gap: 18 }}>
        <div
          style={{
            color: "#e5be6a",
            fontSize: 26,
            letterSpacing: 2,
          }}
        >
          FOLIO I · BREAKBONE v2 TECHNICAL MONOGRAPH
        </div>
        <div
          style={{
            fontSize: 74,
            fontWeight: 700,
            letterSpacing: -2,
            lineHeight: 1.04,
          }}
        >
          Event-Conditioned Exact-Null Neural Drum Break Decompilation
        </div>
        <div
          style={{
            color: "#a5aec6",
            fontSize: 28,
            lineHeight: 1.35,
            maxWidth: 960,
          }}
        >
          6 phase-coherent stems (Main vs. Ghost Snare) · sub-ms MIDI · −138.4
          dB unity null · 20.72 MB pure C++20 engine at 15.4× realtime CPU.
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
          +5.91 dB R4 Vintage · 0.21 dB from Oracle
        </div>
        <div style={{ display: "flex" }}>48 kHz CC0 Demos · Open Weights</div>
      </div>
    </div>,
    SHARE_SIZE
  );

export default Image;
