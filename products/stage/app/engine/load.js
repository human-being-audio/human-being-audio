// What a set names, loaded so that one bad file spoils nothing else. What goes wrong is added to `errors`, by the
// file's name.
import { loadScene } from "./host.js";

const nameOf = (url) => String(url).split("?")[0].split("/").at(-1);
const didNotLoad = (url, error) => `${nameOf(url)} did not load: ${error?.message ?? error}`;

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
export async function sceneOrEmpty(iframe, url, errors) {
  try {
    return await limited(loadScene(iframe, url));
  } catch (error) {
    errors.push(didNotLoad(url, error));
    return { ...(await loadScene(iframe, null)), url, errors: [] };
  }
}

// A Cut or a Look that does not load gives way to the built-in one.
export async function shaderOrBuiltIn(url, builtIn, errors) {
  if (url) {
    try {
      const response = await fetch(url);
      if (!response.ok) throw new Error("the file is missing");
      return await response.text();
    } catch (error) {
      errors.push(didNotLoad(url, error));
    }
  }
  return (await fetch(builtIn)).text();
}

// All that is wrong with the picture: `errors`, then what each scene has thrown.
export const problems = (errors, scenes) => [...new Set([...errors, ...scenes.flatMap((scene) => scene.errors.map((why) => `${nameOf(scene.url)}: ${why}`))])];
