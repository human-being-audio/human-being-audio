// The app page's only door to the main process. The output frame, where scene files run, gets none
// of this: Electron gives a preload to the top page only, and main.mjs keeps the app's page on top
// and refuses a call from any other.
const { contextBridge, ipcRenderer } = require("electron");

const CALLS = ["set:get", "set:list", "set:open", "set:new", "set:rename", "set:assign", "set:choose", "library:list", "agent:make", "agent:discard", "agent:stop", "claude:get", "claude:model", "claude:key", "claude:forget", "take:record", "take:finish", "take:recording", "take:list", "take:export", "take:stop", "reveal"];
const listen = (channel) => (handler) => {
  const listener = (_event, value) => handler(value);
  ipcRenderer.on(channel, listener);
  return () => ipcRenderer.off(channel, listener);
};

contextBridge.exposeInMainWorld("stage", {
  call: (name, payload) => (CALLS.includes(name) ? ipcRenderer.invoke(name, payload) : Promise.reject(new Error(`unknown call ${name}`))),
  onLine: listen("line"),
  onAgentEvent: listen("agent:event"),
  onWake: listen("wake"),
  onTakeEnded: listen("take:ended"),
});
