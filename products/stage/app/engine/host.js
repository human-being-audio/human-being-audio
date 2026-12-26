// The scene host: everything the draft skill promises a scene, in about forty lines.
// Used unchanged by the compositor (stage.js) and by the scoring page (score.html).
const HOOKS = ["beat", "phase", "bar", "bpm", "t", "age", "level", "low", "mid", "high", "onset", "bright", "noise", "pitch", "hears", "kick", "snare", "hat", "progress"];

const register = (win, name, initialValue) => {
  try {
    win.CSS.registerProperty({ name: `--${name}`, syntax: "<number>", inherits: true, initialValue: String(initialValue) });
  } catch {
    // The scene registered it itself with @property. Its definition stands.
  }
};

// The scene file an address names under the person's own folder, or null. A set names its scenes, and a set is a file
// a person may have been given: a javascript: or data: address would run here, outside the policy a scene is served with.
export function sceneFile(url, base) {
  const [address, page] = [URL.parse(url, base), new URL(base)];
  const mine = address?.protocol === page.protocol && address.host === page.host && address.pathname.startsWith("/home/") && address.pathname.endsWith(".html");
  return mine ? address.pathname.slice("/home/".length) + address.search : null;
}

// A null address loads an empty scene. One that is not there, or not a scene file, is refused.
export async function loadScene(iframe, url) {
  const file = url === null ? null : sceneFile(url, location.href);
  if (url !== null && file === null) throw new Error(`not a scene file: ${String(url).slice(0, 80)}`);
  await new Promise((resolve, reject) => {
    iframe.addEventListener("load", resolve, { once: true });
    iframe.addEventListener("error", reject, { once: true });
    iframe.src = file === null ? "about:blank" : `/home/${file}`;
  });
  const win = iframe.contentWindow;
  const doc = win.document;
  const errors = win.stageErrors ?? [];   // collected from the page's first line on (main/scene-page.mjs)
  if (file !== null && !win.stageErrors) throw new Error("the file is missing");   // the server's own "Not found"

  const manifest = JSON.parse(doc.getElementById("scene")?.textContent ?? "{}");
  const params = Object.fromEntries((manifest.params ?? []).map((p) => [p.name, p.default]));
  HOOKS.forEach((name) => register(win, name, 0));
  Object.entries(params).forEach(([name, value]) => register(win, name, value));

  await doc.fonts.ready;
  if (win.ready) await win.ready;
  return { iframe, win, doc, manifest, params, errors, url };
}

// One frame: properties, then the event, then the animation clock (1 s of animation = 1 beat).
// A scene's own clock starts at its cut: `age` in beats, `t` in seconds, and `progress` across the
// `bars` its manifest declares.
export function drive(scene, heard) {
  const story = (scene.manifest.bars ?? 0) * ((heard.sig[0] * 4) / heard.sig[1]);
  const frame = { ...heard, t: (heard.age * 60) / heard.bpm, progress: story ? Math.min(1, Math.max(0, heard.age / story)) : 0 };
  const style = scene.doc.documentElement.style;
  for (const name of HOOKS) style.setProperty(`--${name}`, Number(frame[name] ?? 0));
  for (const [name, value] of Object.entries(scene.params)) style.setProperty(`--${name}`, value);
  try {
    scene.win.dispatchEvent(new CustomEvent("frame", { detail: { own: null, ...frame, params: scene.params } }));
  } catch (error) {
    scene.errors.push(String(error));
  }
  for (const animation of scene.doc.getAnimations()) {
    if (animation.playState !== "paused") animation.pause();
    animation.currentTime = frame.beat * 1000;
  }
}
