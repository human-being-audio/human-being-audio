import { ImageResponse } from "next/og";
import { oklchToHex } from "../lib/color.mjs";
import { SHARE_SIZE } from "../lib/metadata.mjs";

// The 1200×630 card a link to the site unfurls into: the studio's dark screen, a glow in the
// plug-in's own colour, its name, what it is and its price. Drawn by next/og at build time.
export { SHARE_SIZE };

export function shareImage({ kicker, title, line, hue, tag }) {
  const accent = oklchToHex(0.78, 0.16, hue);
  return new ImageResponse(
    (
      <div
        style={{
          width: "100%",
          height: "100%",
          display: "flex",
          flexDirection: "column",
          justifyContent: "space-between",
          padding: "72px 80px",
          color: "#eeedf5",
          backgroundColor: "#0f0e17",
          backgroundImage: `radial-gradient(circle at 78% 42%, ${accent}66 0%, ${accent}22 28%, transparent 60%)`,
        }}
      >
        <div style={{ display: "flex", alignItems: "center", gap: 16, fontSize: 28, color: "#b9b7cc" }}>
          <div style={{ width: 22, height: 22, borderRadius: 11, backgroundColor: accent }} />
          Human Being Audio
        </div>
        <div style={{ display: "flex", flexDirection: "column", gap: 20 }}>
          <div style={{ fontSize: 30, color: accent, textTransform: "uppercase", letterSpacing: 2 }}>{kicker}</div>
          <div style={{ fontSize: 112, fontWeight: 700, lineHeight: 1, letterSpacing: -3 }}>{title}</div>
          <div style={{ fontSize: 36, lineHeight: 1.3, color: "#d5d3e3", maxWidth: 900 }}>{line}</div>
        </div>
        <div style={{ display: "flex", gap: 18, fontSize: 28, color: "#b9b7cc" }}>
          <div style={{ display: "flex", padding: "6px 18px", border: `2px solid ${accent}`, borderRadius: 999, color: accent }}>{tag}</div>
          <div style={{ display: "flex", padding: "6px 0" }}>Open source · VST3 · AU · Standalone</div>
        </div>
      </div>
    ),
    SHARE_SIZE,
  );
}
