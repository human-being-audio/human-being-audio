// The tracks heard, in the order the output page takes them (engine/link.js): playing before stopped, then as they connected.
export const playingFirst = <T extends { playing: boolean }>(tracks: T[]): T[] => tracks.toSorted((a, b) => Number(b.playing) - Number(a.playing));

// What each layer's knobs show: of two tracks on one layer, the first, which is the one the output plays.
export const knobsByRole = (tracks: { role: number; knobs: number[] }[]): Record<number, number[]> => Object.fromEntries(tracks.toReversed().map(({ role, knobs }) => [role, knobs.map((value) => Math.round(value * 100) / 100)]));
