// What a set names, loaded so that one bad file spoils nothing else. A file that does not load is added to `faults`:
// the address the set has for it, and a message with its name.
import { loadScene } from "./host.js";

const nameOf = (url) => String(url).split("?")[0].split("/").at(-1);
const fault = (url, error) => ({ url, message: `${nameOf(url)} did not load: ${error?.message ?? error}` });

// A page counts these seconds only while it can run, so a scene that is slow to start does not use up another's.
const LIMIT = 8;
function limited(loading) {
  let timer, seconds = 0;
  const late = new Promise((_resolve, reject) => {
    timer = setInterval(() => { seconds += 1; if (seconds === LIMIT) reject(new Error(`it had not finished after ${LIMIT} seconds`)); }, 1000);
  });
  return Promise.race([loading, late]).finally(() => clearInterval(timer));
}

// A scene that does not load, or never finishes loading, plays as an empty one.
export async function sceneOrEmpty(iframe, url, faults) {
  try {
    return await limited(loadScene(iframe, url));
  } catch (error) {
    faults.push(fault(url, error));
    return { ...(await loadScene(iframe, null)), url, errors: [] };
  }
}

// A Cut or a Look: its own source and the built-in one it gives way to.
export async function shaderOrBuiltIn(url, builtInUrl, faults) {
  const builtIn = await (await fetch(builtInUrl)).text();
  if (url) {
    try {
      const response = await fetch(url);
      if (!response.ok) throw new Error("the file is missing");
      return { url, source: await response.text(), builtIn };
    } catch (error) {
      faults.push(fault(url, error));
    }
  }
  return { url: null, source: builtIn, builtIn };
}

// The Cut and the Look are compiled as one with the Stage's own shader, so one that is broken would leave no picture
// at all. `compile` takes their sources and gives { module, error, code }, with the error's line counted in `code`.
export async function compileParts(compile, parts, faults) {
  const withBuiltIns = (kept) => compile(...parts.map((part) => (kept.includes(part) ? part.source : part.builtIn)));
  const giveWay = (part, { error, code }) => {
    const line = error.lineNum - code.slice(0, code.indexOf(part.source)).split("\n").length + 1;
    const inside = line >= 1 && line <= part.source.split("\n").length;
    faults.push(fault(part.url, `${inside ? `line ${line}: ` : ""}${error.message}`));
  };
  let kept = parts.filter((part) => part.url !== null);
  let built = await withBuiltIns(kept);
  if (built.error) {
    const whole = [];
    for (const part of kept) {
      const alone = await withBuiltIns([part]);
      if (alone.error) giveWay(part, alone);
      else whole.push(part);
    }
    kept = whole;
    built = await withBuiltIns(kept);
  }
  // Each compiles without the other: they use one name twice.
  if (built.error && kept.length > 1) {
    giveWay(kept.at(-1), built);
    built = await withBuiltIns(kept.slice(0, -1));
  }
  return built;
}

// All that is wrong with the picture: the files that did not load, `errors`, then what each scene has thrown.
export const problems = (faults, errors, scenes) => [...new Set([...faults.map(({ message }) => message), ...errors, ...scenes.flatMap((scene) => scene.errors.map((why) => `${nameOf(scene.url)}: ${why}`))])];
