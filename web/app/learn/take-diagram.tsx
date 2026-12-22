import { phases, delays, hits, room } from "../../lib/practice-charts.json";
import type { GuideSlug } from "../../lib/practice.ts";

const steps = Array.from({ length: 16 }, (_, n) => n);
const bars = (at: number[]) =>
  at.map((x) => (
    <path
      key={x}
      d={`M${x * 20 + 1} 0v60`}
      stroke="white"
      opacity=".8"
      strokeWidth={2}
    />
  ));
const chart = (slug: GuideSlug, take: number) => {
  switch (slug) {
    case "pole-field": {
      const points = Array.from({ length: 161 }, (_, i) => {
        const wave = Math.sin(2 * Math.PI * (i / 80 + phases[take] / 360));
        return `${i * 2},${(30 - 24 * wave).toFixed(2)}`;
      });
      return (
        <>
          {bars([4, 12])}
          <polyline
            points={points.join(" ")}
            fill="none"
            stroke="currentColor"
            strokeWidth="3"
          />
        </>
      );
    }
    case "tract-form": {
      const start = delays[take] * 20;
      return (
        <>
          {bars([0, 10])}
          <rect x={start + 2} width={188 - start} y="32" height="17" rx="3" />
          <rect x={202 + start} width={108 - start} y="11" height="17" rx="3" />
        </>
      );
    }
    case "cutline": {
      return hits[take].map((row, i) => (
        <g key={["kick", "snare", "hats", "ghosts"][i]}>
          {steps.slice(0, 8).map((j) => (
            <rect
              key={j}
              x={j * 40 + 2}
              y={i * 15 + 1}
              width="36"
              height="12"
              rx="2"
              opacity={row[j] === "1" ? 1 : 0.11}
            />
          ))}
        </g>
      ));
    }
    case "lumenverb": {
      return steps.map((i) => {
        const height = (110 + room[take][i]) * 0.54;
        return (
          <rect
            x={20 * i + 1}
            y={60 - height}
            height={height}
            width="17"
            key={i}
            opacity={i < 12 ? 0.58 : 1}
          />
        );
      });
    }
    default: {
      throw new Error("Add a diagram for this exercise");
    }
  }
};

export const TakeDiagram = ({
  slug,
  take,
}: {
  slug: GuideSlug;
  take: number;
}) => (
  <svg aria-hidden="true" viewBox="0 0 320 60" fill="currentColor">
    {steps.map((i) => (
      <path
        key={i}
        d={`M${i * 20} 0v60`}
        stroke="white"
        opacity={i % 4 === 0 ? 0.2 : 0.06}
      />
    ))}
    {chart(slug, take)}
  </svg>
);
