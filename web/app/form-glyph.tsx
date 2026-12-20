import type { ReactNode } from "react";

import type { SculptureFormId } from "../lib/catalog.ts";

// A 16×16 line drawing of each plug-in's sculpture, for the hero's picker and the catalogue.
// Shapes take the text colour; strokes are set per shape so a glyph reads at 14 px.
const GLYPHS: Record<SculptureFormId, ReactNode> = {
  ribbons: (
    <path
      d="M1 4Q4 0 8 4T15 4M1 8Q4 4 8 8T15 8M1 12Q4 8 8 12T15 12"
      fill="none"
      strokeWidth="1.4"
      strokeLinecap="round"
    />
  ),
  tide: (
    <path
      d="M1 10Q4 1 8 8T15 6M1 14Q4 5 8 12T15 10M2 4L4 2"
      fill="none"
      strokeWidth="1.4"
      strokeLinecap="round"
    />
  ),
  fold: (
    <path
      d="M1 10L4 3L8 13L12 3L15 10M1 14L3 10M13 10L15 14"
      fill="none"
      strokeWidth="1.4"
      strokeLinecap="round"
    />
  ),
  clutch: (
    <path
      d="M1 6L6 4L8 2L10 4L15 6ZM1 10L6 12L8 14L10 12L15 10ZM8 1V15"
      fill="none"
      strokeWidth="1.4"
      strokeLinecap="round"
    />
  ),
  clusters: (
    <path
      d="M2 3h2M7 3h2M12 3h2M2 8h2M7 8h2M12 8h2M2 13h2M7 13h2M12 13h2"
      fill="none"
      strokeWidth="1.4"
      strokeLinecap="round"
    />
  ),
  roll: (
    <path
      d="M1 4h4m2 0h2M4 8h6m2 0h3M1 12h2m5 0h5M6 1v14"
      fill="none"
      strokeWidth="1.45"
      strokeLinecap="round"
    />
  ),
  caliper: (
    <>
      <path
        d="M1.6 3.2 H14.4 M2.6 3.2 V13.6 M10.4 6.7 V13.6"
        fill="none"
        strokeLinecap="round"
        strokeWidth="1.4"
      />
      <rect
        fill="none"
        height="2.6"
        rx="0.5"
        strokeWidth="1.1"
        width="4.8"
        x="9.8"
        y="4.1"
      />
      <path
        d="M4.6 3.2 V4.6 M6.6 3.2 V4.6 M8.6 3.2 V5"
        fill="none"
        opacity="0.55"
        strokeLinecap="round"
        strokeWidth="0.9"
      />
      <path
        d="M3.8 10.4 H5.2 V8 H6.6 V11.4 H8 V9.6 H9.2"
        fill="none"
        opacity="0.4"
        strokeLinejoin="round"
        strokeWidth="0.8"
      />
      <path
        d="M3.8 9.6 C4.6 6.8 5.6 6.8 6.4 9.6 S8.4 12.4 9.2 9.6"
        fill="none"
        strokeLinecap="round"
        strokeWidth="1.25"
      />
    </>
  ),
  dipole: (
    <>
      <path
        d="M8 2.2 C3.2 4.2 3.2 11.8 8 13.8"
        fill="none"
        strokeLinecap="round"
        strokeWidth="1.35"
      />
      <path
        d="M8 2.2 C12.8 4.2 12.8 11.8 8 13.8"
        fill="none"
        strokeLinecap="round"
        strokeWidth="1.35"
      />
      <path
        d="M8 2.2 C1.4 4.8 1.4 11.2 8 13.8"
        fill="none"
        opacity="0.45"
        strokeLinecap="round"
        strokeWidth="1"
      />
      <path
        d="M8 2.2 C14.6 4.8 14.6 11.2 8 13.8"
        fill="none"
        opacity="0.45"
        strokeLinecap="round"
        strokeWidth="1"
      />
      <circle cx="8" cy="2.6" r="1.4" />
      <circle cx="8" cy="13.4" r="1.4" />
      <line
        opacity="0.7"
        strokeLinecap="round"
        strokeWidth="1.2"
        x1="5.2"
        x2="10.8"
        y1="8"
        y2="8"
      />
    </>
  ),
  geodesic: (
    <>
      <path
        d="M2 3 C8 3 8 13 14 13 M2 8 C8 8 8 3 14 3 M2 13 C8 13 8 8 14 8"
        fill="none"
        strokeLinecap="round"
        strokeWidth="1.3"
      />
      <circle cx="2" cy="3" r="1.3" />
      <circle cx="2" cy="8" r="1.3" />
      <circle cx="2" cy="13" r="1.3" />
    </>
  ),
  helix: (
    <>
      <ellipse
        cx="8"
        cy="8"
        fill="none"
        rx="6.2"
        ry="3.2"
        strokeWidth="1.5"
        transform="rotate(-28 8 8)"
      />
      <ellipse
        cx="8"
        cy="8"
        fill="none"
        rx="6.2"
        ry="3.2"
        strokeWidth="1.5"
        transform="rotate(28 8 8)"
      />
      <circle cx="8" cy="8" r="1.5" />
    </>
  ),
  horizon: (
    <>
      <path
        d="M5.2 4.8 L8 2.2 L10.8 4.8"
        fill="none"
        opacity="0.45"
        strokeLinecap="round"
        strokeLinejoin="round"
        strokeWidth="1.25"
      />
      <line
        strokeLinecap="round"
        strokeWidth="1.6"
        x1="1.8"
        x2="14.2"
        y1="7"
        y2="7"
      />
      <path
        d="M2.2 13.4 C4.8 13.4 5.2 9.4 8 9.4 C10.8 9.4 11.2 13.4 13.8 13.4"
        fill="none"
        strokeLinecap="round"
        strokeWidth="1.35"
      />
    </>
  ),
  pendulum: (
    <>
      <line
        strokeLinecap="round"
        strokeWidth="1.25"
        x1="2.4"
        x2="2.4"
        y1="13.5"
        y2="10.4"
      />
      <line
        strokeLinecap="round"
        strokeWidth="1.25"
        x1="5.6"
        x2="5.6"
        y1="13.5"
        y2="9.2"
      />
      <line
        strokeLinecap="round"
        strokeWidth="1.25"
        x1="8.2"
        x2="8.2"
        y1="13.5"
        y2="7.2"
      />
      <path
        d="M2.2 11.2 Q7.8 9.6 11.2 4.2"
        fill="none"
        strokeLinecap="round"
        strokeWidth="1.45"
      />
      <line
        strokeLinecap="round"
        strokeWidth="1.7"
        x1="13.4"
        x2="13.4"
        y1="2.5"
        y2="13.5"
      />
    </>
  ),
  iris: (
    <>
      <circle cx="8" cy="8" fill="none" r="6.2" strokeWidth="1.3" />
      <circle cx="8" cy="8" fill="none" r="2.6" strokeWidth="1.2" />
      <line
        strokeLinecap="round"
        strokeWidth="1.2"
        x1="8"
        x2="11.2"
        y1="1.8"
        y2="5.8"
      />
      <line
        strokeLinecap="round"
        strokeWidth="1.2"
        x1="14.2"
        x2="10.2"
        y1="8"
        y2="11.2"
      />
      <line
        strokeLinecap="round"
        strokeWidth="1.2"
        x1="8"
        x2="4.8"
        y1="14.2"
        y2="10.2"
      />
      <line
        strokeLinecap="round"
        strokeWidth="1.2"
        x1="1.8"
        x2="5.8"
        y1="8"
        y2="4.8"
      />
    </>
  ),
  lattice: (
    <>
      <polygon
        fill="none"
        points="6.5,2 11.5,12.5 1.5,12.5"
        strokeLinejoin="round"
        strokeWidth="1.5"
      />
      <line
        strokeLinecap="round"
        strokeWidth="1.3"
        x1="9.2"
        x2="14.6"
        y1="7.2"
        y2="4.2"
      />
      <line
        strokeLinecap="round"
        strokeWidth="1.3"
        x1="9.8"
        x2="14.8"
        y1="8.6"
        y2="8.2"
      />
      <line
        strokeLinecap="round"
        strokeWidth="1.3"
        x1="10.4"
        x2="14.6"
        y1="10.0"
        y2="12.2"
      />
    </>
  ),
  membrane: (
    <>
      <circle cx="8" cy="8" fill="none" r="6.4" strokeWidth="1.4" />
      <circle cx="8" cy="8" fill="none" r="3.6" strokeWidth="1.3" />
      <circle cx="10.2" cy="6.2" r="1.5" />
    </>
  ),
  monoliths: (
    <>
      <rect height="9" rx="0.6" width="3" x="2" y="5" />
      <rect height="12" rx="0.6" width="3" x="6.5" y="2" />
      <rect height="7" rx="0.6" width="3" x="11" y="7" />
    </>
  ),
  octahedron: (
    <>
      <polygon
        fill="none"
        points="8,1.5 13.8,8 8,14.5 2.2,8"
        strokeLinejoin="round"
        strokeWidth="1.4"
      />
      <line
        opacity="0.7"
        strokeLinecap="round"
        strokeWidth="1.1"
        x1="2.2"
        x2="13.8"
        y1="8"
        y2="8"
      />
      <line
        opacity="0.7"
        strokeLinecap="round"
        strokeWidth="1.1"
        x1="8"
        x2="5.4"
        y1="1.5"
        y2="8"
      />
      <line
        opacity="0.7"
        strokeLinecap="round"
        strokeWidth="1.1"
        x1="8"
        x2="10.6"
        y1="14.5"
        y2="8"
      />
      <circle cx="5.4" cy="8" r="1.1" />
      <circle cx="10.6" cy="8" r="1.1" />
    </>
  ),
  panels: (
    <>
      <path
        d="M2.6 14 V6 Q2.6 2.6 5 2.6 Q7.3 2.6 7.3 6 V14 Z"
        fill="none"
        strokeLinejoin="round"
        strokeWidth="1.3"
      />
      <path
        d="M8.7 14 V6 Q8.7 2.6 11 2.6 Q13.4 2.6 13.4 6 V14 Z"
        fill="none"
        opacity="0.6"
        strokeLinejoin="round"
        strokeWidth="1.3"
      />
    </>
  ),
  piston: (
    <>
      <line opacity="0.45" strokeWidth="1.2" x1="1.5" x2="14.5" y1="8" y2="8" />
      <path
        d="M2.5 8 C4 2.2 5.6 2.2 7 8 C8.6 13.4 10.6 13.4 12.2 8 L13.8 8"
        fill="none"
        strokeLinecap="round"
        strokeWidth="1.8"
      />
      <circle cx="2.5" cy="8" r="1.4" />
    </>
  ),
  prisms: (
    <>
      <polygon points="8,1 14,8 8,15 2,8" />
      <line
        stroke="var(--paper)"
        strokeWidth="1"
        x1="2"
        x2="14"
        y1="8"
        y2="8"
      />
    </>
  ),
  rings: (
    <>
      <circle cx="8" cy="8" fill="none" r="6.2" strokeWidth="1.3" />
      <circle cx="8" cy="8" fill="none" r="3.4" strokeWidth="1.3" />
      <circle cx="8" cy="1.8" r="1.4" />
      <circle cx="13.4" cy="11.1" r="1.4" />
      <circle cx="5" cy="10.9" r="1.1" />
    </>
  ),
  strata: (
    <>
      <polygon points="3,4.2 13,2.8 14,5.0 2,6.4" />
      <polygon points="2,8.0 14,7.2 14,9.4 2,10.2" />
      <polygon points="3,11.6 13,11.2 12,13.4 4,13.8" />
    </>
  ),
  triad: (
    <>
      <polygon
        fill="none"
        opacity="0.5"
        points="8,2.5 13.2,11.5 2.8,11.5"
        strokeWidth="1"
      />
      <circle cx="8" cy="3.4" fill="none" r="2.2" strokeWidth="1.4" />
      <path d="M12.6 9.2 L13.4 11.2 L15.2 10.6 L14 12.4 L15 14.2 L13.2 13.4 L12 15 L11.8 12.8 L10 12.2 L11.8 11.4 Z" />
      <circle cx="2.6" cy="11.4" r="0.7" />
      <circle cx="4.4" cy="12.8" r="0.7" />
      <circle cx="2.2" cy="13.8" r="0.7" />
      <circle cx="4.2" cy="10.6" r="0.6" />
    </>
  ),
  tube: (
    <>
      <ellipse cx="8" cy="8" fill="none" rx="6.5" ry="4" strokeWidth="2" />
      <circle cx="8" cy="8" r="1.6" />
    </>
  ),
  vortex: (
    <>
      <path
        d="M8 2.2 C11.6 2.2 13.8 5 13.4 8.2 C13 10.6 11 11.8 9.2 11.2"
        fill="none"
        strokeLinecap="round"
        strokeWidth="1.45"
      />
      <path
        d="M8 13.8 C4.4 13.8 2.2 11 2.6 7.8 C3 5.4 5 4.2 6.8 4.8"
        fill="none"
        opacity="0.65"
        strokeLinecap="round"
        strokeWidth="1.45"
      />
      <circle cx="8" cy="8" r="1.65" />
    </>
  ),
  chladni: (
    <>
      <path
        d="M2 4.2 C4.8 11.6 11.2 11.6 14 4.2"
        fill="none"
        strokeLinecap="round"
        strokeWidth="1.5"
      />
      <line
        opacity="0.65"
        strokeLinecap="round"
        strokeWidth="1.2"
        x1="2.2"
        x2="13.8"
        y1="12.4"
        y2="12.4"
      />
      <circle cx="5.2" cy="12.4" r="1.1" />
      <circle cx="8" cy="9.2" r="1.3" />
      <circle cx="10.8" cy="12.4" r="1.1" />
    </>
  ),
  wavetable: (
    <>
      <path
        d="M1.5 6 L5 2.5 L5 6 L8.5 2.5 L8.5 6"
        fill="none"
        opacity="0.55"
        strokeLinejoin="round"
        strokeWidth="1.2"
      />
      <path
        d="M3.5 9.5 C5 6.5 6 6.5 7 9.5 S9 12.5 10.5 9.5"
        fill="none"
        opacity="0.8"
        strokeLinecap="round"
        strokeWidth="1.4"
      />
      <path
        d="M5.5 13.5 C7 10.5 8 10.5 9.5 13.5 S11.5 16 14.5 12.5"
        fill="none"
        strokeLinecap="round"
        strokeWidth="1.6"
      />
    </>
  ),
  spools: (
    <>
      <path
        d="M1.5 9.1Q3 1.4 7.6 3.7C13 5.8 15 8 14.6 10.7Q14.2 13.5 8 13C3.5 12.9 1 12.4 1.5 9.1Z"
        fill="none"
        strokeWidth="1.25"
      />
      <path
        d="M4.3 10.1 5.5 6.2 M6.6 10.3 7.6 7.1 M8.9 10.4 9.6 8.1 M11.1 10.5 11.6 9"
        strokeLinecap="round"
        strokeWidth="1.35"
      />
    </>
  ),
  voronoi: (
    <>
      <polygon
        fill="none"
        points="8,1.6 13.6,4.8 13.6,11.2 8,14.4 2.4,11.2 2.4,4.8"
        strokeLinejoin="round"
        strokeWidth="1.35"
      />
      <line
        opacity="0.7"
        strokeLinecap="round"
        strokeWidth="1.2"
        x1="7.2"
        x2="8"
        y1="7.4"
        y2="1.6"
      />
      <line
        opacity="0.7"
        strokeLinecap="round"
        strokeWidth="1.2"
        x1="7.2"
        x2="13.6"
        y1="7.4"
        y2="10.4"
      />
      <line
        opacity="0.7"
        strokeLinecap="round"
        strokeWidth="1.2"
        x1="7.2"
        x2="2.4"
        y1="7.4"
        y2="11.2"
      />
      <circle cx="7.2" cy="7.4" r="1.4" />
    </>
  ),
};

interface FormGlyphProps {
  readonly form: SculptureFormId;
  readonly className?: string;
}

const FormGlyph = ({ form, className = "glyph" }: FormGlyphProps) => (
  <svg
    aria-hidden="true"
    className={className}
    focusable="false"
    viewBox="0 0 16 16"
  >
    {GLYPHS[form]}
  </svg>
);

export default FormGlyph;
