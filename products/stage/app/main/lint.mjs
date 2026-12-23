// What a scene file may not contain, read from its text before it is played.
// A scene draws from what Stage gives it, so a replay is identical: no clock, timer, loop or dice of
// its own, nothing from outside the file but the modules Stage serves.
const MODULES = /^(three|stage\/3d|three\/addons\/(?!.*\.\.)[\w/.-]+\.js)$/;
const IMPORTS = /\b(?:import|export)\s*(?:[\w$*{}\s,]*?\bfrom\s*)?["']([^"']+)["']|\bimport\s*\(\s*["'`]?([^"'`)]*)/g;
const BANNED = [
  ["Date", /\bDate\s*[.(]|new\s+Date\b/], ["performance.now", /performance\s*\.\s*now/], ["requestAnimationFrame", /requestAnimationFrame/],
  ["setTimeout", /setTimeout/], ["setInterval", /setInterval/], ["setAnimationLoop", /setAnimationLoop/], ["THREE.Clock or THREE.Timer", /\bnew\s+(?:THREE\s*\.\s*)?(?:Clock|Timer)\b/],
  ["Math.random", /Math\s*\.\s*random/], ["transition", /(^|[\s;{"'])transition(-[a-z]+)?\s*:/m],
  ["external URL", /(src|href)\s*=\s*["']?https?:|url\(\s*["']?https?:|@import|\bfetch\s*\(/], ["importmap (Stage adds it)", /type\s*=\s*["']?importmap/],
];

export function lintScene(source) {
  const imports = [...source.matchAll(IMPORTS)].map((match) => match[1] ?? match[2]).filter((name) => !MODULES.test(name));
  return [...BANNED.filter(([, pattern]) => pattern.test(source)).map(([name]) => name), ...imports.map((name) => `import of "${name}" (only three, three/addons/... and stage/3d)`)];
}
