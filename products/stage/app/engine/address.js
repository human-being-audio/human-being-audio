// Addresses under /home/, the person's own folder. A file's name can hold what an address gives a meaning to (%, #, ?),
// so each part of its path is encoded.
export const homeAddress = (...parts) => `/home/${parts.flatMap((part) => part.split("/")).map(encodeURIComponent).join("/")}`;

const plain = (part) => { try { return decodeURIComponent(part); } catch { return part; } };

// An address as a set has it, in that one form. Sets saved before addresses were encoded hold plain names.
function encoded(address) {
  const [, file, version = ""] = /^\/home\/(.*?\.(?:html|wgsl))(\?.*)?$/s.exec(address) ?? [];
  return file === undefined ? address : homeAddress(...file.split("/").map(plain)) + version;
}

// The set with every address it holds in that form.
export function withAddresses(set) {
  const scenesOf = (layer) => (layer?.scenes ? { ...layer, scenes: Object.fromEntries(Object.entries(layer.scenes).map(([note, url]) => [note, encoded(url)])) } : layer);
  const files = Object.fromEntries(["cut", "look"].filter((kind) => set[kind]).map((kind) => [kind, encoded(set[kind])]));
  return { ...scenesOf(set), ...files, ...(set.layers && { layers: set.layers.map(scenesOf) }) };
}
