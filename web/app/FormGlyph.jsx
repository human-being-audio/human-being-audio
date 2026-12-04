// A 16×16 line drawing of each plug-in's sculpture, for the hero's picker and the catalogue.
// Shapes take the text colour; strokes are set per shape so a glyph reads at 14 px.
const GLYPHS = {
  monoliths: (
    <>
      <rect x="2" y="5" width="3" height="9" rx="0.6" />
      <rect x="6.5" y="2" width="3" height="12" rx="0.6" />
      <rect x="11" y="7" width="3" height="7" rx="0.6" />
    </>
  ),
  prisms: (
    <>
      <polygon points="8,1 14,8 8,15 2,8" />
      <line x1="2" y1="8" x2="14" y2="8" stroke="var(--paper)" strokeWidth="1" />
    </>
  ),
  rings: (
    <>
      <circle cx="8" cy="8" r="6.2" fill="none" strokeWidth="1.3" />
      <circle cx="8" cy="8" r="3.4" fill="none" strokeWidth="1.3" />
      <circle cx="8" cy="1.8" r="1.4" />
      <circle cx="13.4" cy="11.1" r="1.4" />
      <circle cx="5" cy="10.9" r="1.1" />
    </>
  ),
  tube: (
    <>
      <ellipse cx="8" cy="8" rx="6.5" ry="4" fill="none" strokeWidth="2" />
      <circle cx="8" cy="8" r="1.6" />
    </>
  ),
  helix: (
    <>
      <ellipse cx="8" cy="8" rx="6.2" ry="3.2" fill="none" strokeWidth="1.5" transform="rotate(-28 8 8)" />
      <ellipse cx="8" cy="8" rx="6.2" ry="3.2" fill="none" strokeWidth="1.5" transform="rotate(28 8 8)" />
      <circle cx="8" cy="8" r="1.5" />
    </>
  ),
  membrane: (
    <>
      <circle cx="8" cy="8" r="6.4" fill="none" strokeWidth="1.4" />
      <circle cx="8" cy="8" r="3.6" fill="none" strokeWidth="1.3" />
      <circle cx="10.2" cy="6.2" r="1.5" />
    </>
  ),
  strata: (
    <>
      <polygon points="3,4.2 13,2.8 14,5.0 2,6.4" />
      <polygon points="2,8.0 14,7.2 14,9.4 2,10.2" />
      <polygon points="3,11.6 13,11.2 12,13.4 4,13.8" />
    </>
  ),
  piston: (
    <>
      <line x1="1.5" y1="8" x2="14.5" y2="8" strokeWidth="1.2" opacity="0.45" />
      <path d="M2.5 8 C4 2.2 5.6 2.2 7 8 C8.6 13.4 10.6 13.4 12.2 8 L13.8 8" fill="none" strokeWidth="1.8" strokeLinecap="round" />
      <circle cx="2.5" cy="8" r="1.4" />
    </>
  ),
  lattice: (
    <>
      <polygon points="6.5,2 11.5,12.5 1.5,12.5" fill="none" strokeWidth="1.5" strokeLinejoin="round" />
      <line x1="9.2" y1="7.2" x2="14.6" y2="4.2" strokeWidth="1.3" strokeLinecap="round" />
      <line x1="9.8" y1="8.6" x2="14.8" y2="8.2" strokeWidth="1.3" strokeLinecap="round" />
      <line x1="10.4" y1="10.0" x2="14.6" y2="12.2" strokeWidth="1.3" strokeLinecap="round" />
    </>
  ),
  knot: (
    <>
      <ellipse cx="8" cy="5.4" rx="2.5" ry="4" fill="none" strokeWidth="1.4" />
      <ellipse cx="8" cy="5.4" rx="2.5" ry="4" fill="none" strokeWidth="1.4" transform="rotate(120 8 8)" />
      <ellipse cx="8" cy="5.4" rx="2.5" ry="4" fill="none" strokeWidth="1.4" transform="rotate(240 8 8)" />
    </>
  ),
  wavetable: (
    <>
      <path d="M1.5 6 L5 2.5 L5 6 L8.5 2.5 L8.5 6" fill="none" strokeWidth="1.2" strokeLinejoin="round" opacity="0.55" />
      <path d="M3.5 9.5 C5 6.5 6 6.5 7 9.5 S9 12.5 10.5 9.5" fill="none" strokeWidth="1.4" strokeLinecap="round" opacity="0.8" />
      <path d="M5.5 13.5 C7 10.5 8 10.5 9.5 13.5 S11.5 16 14.5 12.5" fill="none" strokeWidth="1.6" strokeLinecap="round" />
    </>
  ),
  geodesic: (
    <>
      <path d="M2 3 C8 3 8 13 14 13 M2 8 C8 8 8 3 14 3 M2 13 C8 13 8 8 14 8" fill="none" strokeWidth="1.3" strokeLinecap="round" />
      <circle cx="2" cy="3" r="1.3" />
      <circle cx="2" cy="8" r="1.3" />
      <circle cx="2" cy="13" r="1.3" />
    </>
  ),
  triad: (
    <>
      <polygon points="8,2.5 13.2,11.5 2.8,11.5" fill="none" strokeWidth="1" opacity="0.5" />
      <circle cx="8" cy="3.4" r="2.2" fill="none" strokeWidth="1.4" />
      <path d="M12.6 9.2 L13.4 11.2 L15.2 10.6 L14 12.4 L15 14.2 L13.2 13.4 L12 15 L11.8 12.8 L10 12.2 L11.8 11.4 Z" />
      <circle cx="2.6" cy="11.4" r="0.7" />
      <circle cx="4.4" cy="12.8" r="0.7" />
      <circle cx="2.2" cy="13.8" r="0.7" />
      <circle cx="4.2" cy="10.6" r="0.6" />
    </>
  ),
  dipole: (
    <>
      <path d="M8 2.2 C3.2 4.2 3.2 11.8 8 13.8" fill="none" strokeWidth="1.35" strokeLinecap="round" />
      <path d="M8 2.2 C12.8 4.2 12.8 11.8 8 13.8" fill="none" strokeWidth="1.35" strokeLinecap="round" />
      <path d="M8 2.2 C1.4 4.8 1.4 11.2 8 13.8" fill="none" strokeWidth="1" opacity="0.45" strokeLinecap="round" />
      <path d="M8 2.2 C14.6 4.8 14.6 11.2 8 13.8" fill="none" strokeWidth="1" opacity="0.45" strokeLinecap="round" />
      <circle cx="8" cy="2.6" r="1.4" />
      <circle cx="8" cy="13.4" r="1.4" />
      <line x1="5.2" y1="8" x2="10.8" y2="8" strokeWidth="1.2" opacity="0.7" strokeLinecap="round" />
    </>
  ),
  panels: (
    <>
      <path d="M2.6 14 V6 Q2.6 2.6 5 2.6 Q7.3 2.6 7.3 6 V14 Z" fill="none" strokeWidth="1.3" strokeLinejoin="round" />
      <path d="M8.7 14 V6 Q8.7 2.6 11 2.6 Q13.4 2.6 13.4 6 V14 Z" fill="none" strokeWidth="1.3" strokeLinejoin="round" opacity="0.6" />
    </>
  ),
};

export const GLYPH_FORMS = Object.keys(GLYPHS);

export default function FormGlyph({ form, className = "glyph" }) {
  return (
    <svg className={className} viewBox="0 0 16 16" aria-hidden="true" focusable="false">
      {GLYPHS[form]}
    </svg>
  );
}
