import { ImageResponse } from "next/og";

import { oklchToHex } from "../lib/color.ts";
import { SHARE_SIZE } from "../lib/metadata.ts";
import { ALL_FORMATS } from "../lib/requirements.ts";

// The 1200×630 card a link to the site unfurls into: the studio's dark screen, a glow in the
// plug-in's own colour, its name, what it is and its price. Drawn by next/og at build time.
export { SHARE_SIZE } from "../lib/metadata.ts";

export interface ShareImageInput {
  kicker: string;
  title: string;
  line: string;
  hue: number;
  tag: string;
}

export const shareImage = ({
  kicker,
  title,
  line,
  hue,
  tag,
}: ShareImageInput): ImageResponse => {
  const accent = oklchToHex(0.78, 0.16, hue);
  return new ImageResponse(
    <div
      style={{
        backgroundColor: "#0f0e17",
        backgroundImage: `radial-gradient(circle at 78% 42%, ${accent}66 0%, ${accent}22 28%, transparent 60%)`,
        color: "#eeedf5",
        display: "flex",
        flexDirection: "column",
        height: "100%",
        justifyContent: "space-between",
        padding: "72px 80px",
        width: "100%",
      }}
    >
      <div
        style={{
          alignItems: "center",
          color: "#b9b7cc",
          display: "flex",
          fontSize: 28,
          gap: 16,
        }}
      >
        <div
          style={{
            backgroundColor: accent,
            borderRadius: 11,
            height: 22,
            width: 22,
          }}
        />
        Human Being Audio
      </div>
      <div style={{ display: "flex", flexDirection: "column", gap: 20 }}>
        <div
          style={{
            color: accent,
            fontSize: 30,
            letterSpacing: 2,
            textTransform: "uppercase",
          }}
        >
          {kicker}
        </div>
        <div
          style={{
            fontSize: title.length > 18 ? 84 : 112,
            fontWeight: 700,
            letterSpacing: title.length > 18 ? -2 : -3,
            lineHeight: title.length > 18 ? 1.06 : 1,
          }}
        >
          {title}
        </div>
        <div
          style={{
            color: "#d5d3e3",
            fontSize: 36,
            lineHeight: 1.3,
            maxWidth: 900,
          }}
        >
          {line}
        </div>
      </div>
      <div
        style={{
          color: "#b9b7cc",
          display: "flex",
          fontSize: 28,
          gap: 18,
        }}
      >
        <div
          style={{
            border: `2px solid ${accent}`,
            borderRadius: 999,
            color: accent,
            display: "flex",
            padding: "6px 18px",
          }}
        >
          {tag}
        </div>
        <div style={{ display: "flex", padding: "6px 0" }}>
          Source-available · {ALL_FORMATS.join(" · ")}
        </div>
      </div>
    </div>,
    SHARE_SIZE
  );
};
