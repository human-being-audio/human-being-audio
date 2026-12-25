// A draft: one request to the agent, how it is going, and what came of it.
import type { Bridge, Made, MadeFile } from "./stage.d";
import type { Pad } from "./Rail";

export type Draft = { job: number; request: string; events: { seconds: number; what: string }[]; made: Made | null; target: Pad | null };
// What the agent works on: one scene, two, or nothing yet.
export type Work = { change?: string; pair?: [string, string] };

// The file the agent made, if it made one.
export const fileOf = (made: Made | null | undefined): MadeFile | null => (made && !("error" in made) ? made : null);

let jobs = 0;
// Puts a draft on screen and fills it as its job runs. By the time the job ends the person may have left it for
// another, so a job changes no draft but its own.
export async function runDraft(stage: Bridge, setDraft: (change: (now: Draft | null) => Draft | null) => void, request: string, work: Work, target: Pad | null) {
  const job = (jobs += 1);
  const update = (change: (mine: Draft) => Partial<Draft>) => setDraft((now) => (now?.job === job ? { ...now, ...change(now) } : now));
  setDraft(() => ({ job, request, events: [], made: null, target }));
  const stop = stage.onAgentEvent((event) => update((mine) => ({ events: [...mine.events, event] })));
  const made = await stage.call("agent:make", { request, ...work });
  stop();
  update(() => ({ made }));
}
