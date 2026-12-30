// Illuminated spectral astrolabe crest: 28 drum-band radial ticks, 8 phase-locked stem rings,
// and a mathematically bounded damped drum transient wave + mirror unity-null curve.

const BAND_ANGLES = Array.from(
  { length: 28 },
  (_, index) => (index * 360) / 28
);
const STEM_RADII = [
  { color: "var(--stem-kick)", label: "K", r: 30 },
  { color: "var(--stem-snare)", label: "MS", r: 39 },
  { color: "var(--stem-ghost)", label: "GH", r: 48 },
  { color: "var(--stem-hats)", label: "H", r: 57 },
  { color: "var(--stem-ride)", label: "RC", r: 66 },
  { color: "var(--stem-toms)", label: "TM", r: 75 },
  { color: "var(--stem-clap)", label: "CP", r: 84 },
  { color: "var(--stem-room)", label: "RM", r: 93 },
] as const;

const buildWavePath = (sign: 1 | -1): string => {
  const count = 64;
  const xStart = 28;
  const xEnd = 232;
  const points: string[] = [];
  for (let i = 0; i <= count; i += 1) {
    const u = i / count;
    const x = xStart + u * (xEnd - xStart);
    const centered = (u - 0.5) * 2;
    const envelope = Math.exp(-centered * centered * 6.5);
    const carrier =
      Math.sin(centered * Math.PI * 5) * 0.72 +
      Math.cos(centered * Math.PI * 2.5) * 0.28;
    const y = 130 - sign * envelope * carrier * 36;
    points.push(`${i === 0 ? "M" : "L"} ${x.toFixed(1)} ${y.toFixed(1)}`);
  }
  return points.join(" ");
};

const WAVE_PRIMARY = buildWavePath(1);
const WAVE_MIRROR = buildWavePath(-1);

export const CodexCrest = () => (
  <figure className="codex-crest-frame">
    <svg
      aria-label="Illuminated Breakbone spectral astrolabe diagram showing 28 drum frequency subbands and 8 phase-locked stem rings converging at an exact unity-null center"
      height="244"
      role="img"
      viewBox="0 0 260 260"
      width="244"
    >
      <title>
        Breakbone spectral astrolabe: 28 drum subbands and 8 phase-locked stems
      </title>
      {/* Outer manuscript framing reticle */}
      <rect
        fill="none"
        height="244"
        opacity="0.38"
        rx="4"
        stroke="var(--codex-gold)"
        strokeWidth="1"
        width="244"
        x="8"
        y="8"
      />
      <circle
        cx="130"
        cy="130"
        fill="none"
        opacity="0.55"
        r="112"
        stroke="var(--codex-gold)"
        strokeDasharray="2 4"
        strokeWidth="1"
      />

      {/* 28 drum-tuned STFT frequency subband radial ticks */}
      {BAND_ANGLES.map((deg, idx) => {
        const rad = (deg * Math.PI) / 180;
        const isMajor = idx % 7 === 0;
        const inner = isMajor ? 96 : 103;
        const outer = 112;
        const x1 = 130 + Math.cos(rad) * inner;
        const y1 = 130 + Math.sin(rad) * inner;
        const x2 = 130 + Math.cos(rad) * outer;
        const y2 = 130 + Math.sin(rad) * outer;
        return (
          <line
            key={deg}
            opacity={isMajor ? "0.9" : "0.45"}
            stroke="var(--codex-gold)"
            strokeWidth={isMajor ? "1.4" : "0.9"}
            x1={x1.toFixed(1)}
            x2={x2.toFixed(1)}
            y1={y1.toFixed(1)}
            y2={y2.toFixed(1)}
          />
        );
      })}

      {/* 8 phase-locked stem orbits */}
      {STEM_RADII.map(({ color, r }, index) => (
        <circle
          cx="130"
          cy="130"
          fill="none"
          key={r}
          opacity={index === 1 ? "0.92" : "0.58"}
          r={r}
          stroke={color}
          strokeDasharray={index === 7 ? "4 5" : undefined}
          strokeWidth={index === 1 ? "1.6" : "1.1"}
        />
      ))}

      {/* Cardinal harmonic crosshairs */}
      <line
        opacity="0.32"
        stroke="var(--codex-gold)"
        strokeWidth="0.9"
        x1="130"
        x2="130"
        y1="16"
        y2="244"
      />
      <line
        opacity="0.32"
        stroke="var(--codex-gold)"
        strokeWidth="0.9"
        x1="16"
        x2="244"
        y1="130"
        y2="130"
      />

      {/* Exact unity-null mirror wave */}
      <path
        d={WAVE_MIRROR}
        fill="none"
        opacity="0.52"
        stroke="var(--codex-lapis)"
        strokeDasharray="3 3"
        strokeLinecap="round"
        strokeLinejoin="round"
        strokeWidth="1.25"
      />
      {/* Phase-coherent damped transient waveform */}
      <path
        d={WAVE_PRIMARY}
        fill="none"
        stroke="var(--codex-gold)"
        strokeLinecap="round"
        strokeLinejoin="round"
        strokeWidth="1.95"
      />

      {/* Central illuminated monogram */}
      <circle
        cx="130"
        cy="130"
        fill="var(--codex-folio)"
        r="21"
        stroke="var(--codex-gold)"
        strokeWidth="1.5"
      />
      <text
        dominantBaseline="central"
        fill="var(--codex-gold)"
        fontFamily="var(--font-sans)"
        fontSize="15"
        fontWeight="700"
        textAnchor="middle"
        x="130"
        y="131"
      >
        BB
      </text>

      {/* Corner registration numerals */}
      <text
        fill="var(--codex-muted)"
        fontFamily="var(--font-mono)"
        fontSize="8.5"
        x="16"
        y="22"
      >
        48 kHz
      </text>
      <text
        fill="var(--codex-muted)"
        fontFamily="var(--font-mono)"
        fontSize="8.5"
        textAnchor="end"
        x="244"
        y="22"
      >
        28 BANDS
      </text>
      <text
        fill="var(--codex-muted)"
        fontFamily="var(--font-mono)"
        fontSize="8.5"
        x="16"
        y="246"
      >
        8 STEMS
      </text>
      <text
        fill="var(--codex-gold)"
        fontFamily="var(--font-mono)"
        fontSize="8.5"
        textAnchor="end"
        x="244"
        y="246"
      >
        −138 dB NULL
      </text>
    </svg>
    <figcaption className="codex-crest-caption">
      FIG. 0 · 28-Band Spectral Astrolabe &amp; 8-Stem Unity Null
    </figcaption>
  </figure>
);
