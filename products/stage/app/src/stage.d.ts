// The shapes that cross between the app's page, the main process and the output frame.
export type Layer = { name: string; cutBeats: number; scenes: Record<string, string> };
export type StageSet = { file: string; name: string; cut: string | null; look: string | null; layers: Layer[] };
// `error` on an item, a set or a take is why its file could not be read.
export type SetEntry = { file: string; name: string; error?: string };
export type Item = { kind: "scenes" | "cuts" | "looks"; url: string; name: string; bars: number | null; thumb: string | null; error?: string };
export type Library = { scenes: Item[]; cuts: Item[]; looks: Item[] };
export type Checks = { passed: boolean; lint?: string[]; errors?: string[]; blank?: boolean; followsDrums?: boolean; sameTwice?: boolean; changesAcrossTheCut?: boolean; scriptMsPerFrame?: number };
export type MadeFile = { url: string; kind: "scenes" | "cuts"; passed: boolean; said: string; note: string | null; seconds: number; saves: number; checks: Checks | null };
export type Made = MadeFile | { error: string };
export type Take = { name: string; set: string | null; made: number; seconds: number | null; recording: boolean; error?: string };
export type ExportedFile = { file: string; frames: number; framesPerSecond: number; megabytes: number };
export type Exported = ExportedFile | { error: string };
// The model that writes, and where its sign-in comes from: a key typed here, the environment, or an
// Anthropic login on this computer. `error` is why the last thing asked did not work.
export type Claude = { model: string; models: { id: string; name: string }[]; source: "key" | "environment" | "login" | null; error?: string };
// What the output frame says is on screen: per layer, the notes showing and the knobs its scene declares.
export type Showing = { from: number | null; to: number | null; knobs: string[] }[];

type Calls = {
  "set:get": [undefined, StageSet];
  "set:list": [undefined, SetEntry[]];
  "set:open": [{ file: string }, StageSet];
  "set:new": [undefined, StageSet];
  "set:rename": [{ name: string }, StageSet];
  "set:assign": [{ layer: number; note?: number; url: string }, StageSet];
  "set:choose": [{ cut?: string | null; look?: string | null }, StageSet];
  "library:list": [undefined, Library];
  "agent:make": [{ request: string; change?: string; pair?: [string, string] }, Made];
  "agent:discard": [{ url: string }, void];
  "agent:stop": [undefined, void];
  "claude:get": [undefined, Claude];
  "claude:model": [{ id: string }, Claude];
  "claude:key": [{ key: string }, Claude];
  "claude:forget": [undefined, Claude];
  "take:record": [{ soundId: string | null }, { name: string } | { error: string }];
  "take:finish": [undefined, { lines: number; seconds: number | null } | { error: string } | null];
  "take:recording": [undefined, number | null];
  "take:list": [undefined, Take[]];
  "take:export": [{ take: string; height: number; fps: number }, Exported];
  "take:stop": [undefined, void];
  reveal: [{ file: string }, void];
};

// The page's side of preload.cjs.
export type Bridge = {
  call<Name extends keyof Calls>(name: Name, ...payload: Calls[Name][0] extends undefined ? [] : [Calls[Name][0]]): Promise<Calls[Name][1]>;
  onLine(handler: (line: string) => void): () => void;
  onAgentEvent(handler: (event: { seconds: number; what: string }) => void): () => void;
  onWake(handler: () => void): () => void;
  onTakeEnded(handler: (why: string) => void): () => void;
};
declare global {
  interface Window { stage: Bridge }
}
