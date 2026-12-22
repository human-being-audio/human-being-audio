import { loadFont } from "@remotion/fonts";
import studio from "../../studio.json";

void loadFont({
  family: "Editor Inter",
  url: new URL(
    "../../modules/visage-ui/fonts/Inter-Medium.ttf",
    import.meta.url,
  ).href,
  weight: "500",
});

// The recorded editor’s 2560 × 1600 top bar keeps the mark beside the name.
export const Wordmark = ({ title, gain }: { title: string; gain: number }) => (
  <>
    <svg
      style={{
        position: "absolute",
        left: 110 * gain,
        top: 26 * gain,
        background: "#0c0b0e",
      }}
      width={300 * gain}
      height={60 * gain}
      viewBox="0 0 300 60"
    >
      <text
        x={6}
        y={41}
        fontFamily="Editor Inter"
        fontSize={31}
        fontWeight={500}
        fill="#f4f3ef"
      >
        {title.toLowerCase()}
      </text>
    </svg>
    {title === studio.products["kick-stencil"].name && (
      <svg
        style={{
          position: "absolute",
          left: 114 * gain,
          top: 146 * gain,
          background: "#100f11",
        }}
        width={108 * gain}
        height={37 * gain}
        viewBox="0 0 108 37"
      >
        <text
          x={6}
          y={27}
          fontFamily="Editor Inter"
          fontSize={20}
          fontWeight={500}
          letterSpacing={3}
          fill="#69686b"
        >
          KICK
        </text>
      </svg>
    )}
  </>
);
