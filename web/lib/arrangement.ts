// The Blind Corner track as its players show it: the stems and where each section starts, by bar.
// The browser loads this file, so it stays apart from the lessons, which read the catalogue.
export const stems = [
  ["kick", "Kick"],
  ["snare", "Snare"],
  ["tops", "Tops"],
  ["sub", "Sub"],
  ["reese", "Reese"],
  ["keys", "Keys"],
  ["return", "Tape"],
  ["fx", "Room + lifts"],
] as const;

export const locations = [
  [1, "DJ intro"],
  [17, "Hook"],
  [25, "Build A"],
  [33, "Drop A"],
  [49, "Switch"],
  [65, "Break"],
  [81, "Build B"],
  [89, "Drop B"],
  [105, "Turn"],
  [113, "Outro"],
] as const;
