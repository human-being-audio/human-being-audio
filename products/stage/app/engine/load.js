// What a set names, loaded so that one bad file spoils nothing else. What goes wrong is added to `errors`, by the
// file's name.
import { loadScene } from "./host.js";

const nameOf = (url) => String(url).split("?")[0].split("/").at(-1);
const didNotLoad = (url, error) => `${nameOf(url)} did not load: ${error?.message ?? error}`;

// A scene that does not load plays as an empty one.
export async function sceneOrEmpty(iframe, url, errors) {
  try {
    return await loadScene(iframe, url);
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
