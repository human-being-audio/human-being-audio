export function freePads(scenes, limit = 1) {
  const pads = [];
  for (let note = 60; note <= 127 && pads.length < limit; ++note) {
    if (!Object.hasOwn(scenes, note)) pads.push(note);
  }
  return pads;
}
