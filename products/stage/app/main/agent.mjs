// The built-in agent: one writer, two tools, a plain loop over Anthropic's own SDK. It only ever
// writes one file, whose path the app chose. Every save plays the file and hands back the checks and
// a few frames, so the model sees what it made.
//
// The conversation only grows: each reply goes back exactly as it came, thinking and all, because
// the API refuses a thinking block whose history was edited. A reply that a second model took over
// part way is the exception: see `standing`.
import Anthropic from "@anthropic-ai/sdk";
import { z } from "zod";
import fs from "node:fs/promises";

export const SCENE_JOB = `
# Your job here

You are the scene writer inside Stage. The person typed one request. Write one scene file that does it, following the contract above.

Call \`write\` with the complete file. Stage saves it, plays it against a drum pattern you have not seen, and returns the checks and four frames from one bar: just after a kick, just after a snare, a quiet moment, and the end of the bar. Look at the frames and judge whether they show what was asked for.

If a check fails or the picture is wrong, fix it with \`edit\`, or with \`write\` for a large change. When the checks pass and the picture is right, stop and reply with one short sentence saying what you made.

The checks: \`lint\` lists what the file must not contain. \`errors\` lists what the scene threw, shader errors included. \`blank\` means nothing was drawn. \`sameTwice\` means two replays gave the same frames. \`followsDrums\` means the picture moves when the kick and snare hit, wherever they hit.`;

export const CUT_JOB = `
# Your job here

You are the Cut writer inside Stage. The person selected two scenes and typed one request. Write the Cut between them, following the contract above.

Call \`write\` with the complete file. Stage compiles it, plays it between the two scenes, and returns the checks and five frames, at progress 0.1, 0.3, 0.5, 0.7 and 0.9. Look at the frames and judge whether they show what was asked for, and whether the cut starts on the outgoing picture and ends on the incoming one.

If a check fails or the picture is wrong, fix it with \`edit\`, or with \`write\` for a large change. When the checks pass and the picture is right, stop and reply with one short sentence saying what you made.

The checks: \`lint\` lists what the file must not contain. \`errors\` lists what the shader compiler said; its line numbers count from the start of Stage's whole shader, not of your file. \`changesAcrossTheCut\` means the five frames all differ. \`sameTwice\` means two replays gave the same frames.`;

const TURNS = 10;
const LIMIT_MS = 600000;   // a job that stalls must not hang the app
const REQUEST = {
  max_tokens: 128000,      // thinking counts towards it, and a cut-off file is worthless
  output_config: { effort: "medium" },
  cache_control: { type: "ephemeral" },
  // A safety classifier can decline a harmless request. The API then runs it on the model Anthropic
  // names for that, inside the same call.
  betas: ["server-side-fallback-2026-07-01"],
  fallbacks: "default",
};

// Why a job ended before the model said it was done, in the person's words.
const STOPPED = {
  refusal: "Claude declined this request. Try describing the picture another way.",
  max_tokens: "The file grew too long to finish. Ask for something simpler.",
  turns: `Stopped after ${TURNS} tries without passing every check.`,
};

// What to send back of a reply: https://platform.claude.com/docs/en/build-with-claude/refusals-and-fallback/server-side-fallback/responses#send-the-turn-back
// The model that declined leaves its thinking and its calls before the last `fallback` block. The model that took
// over never read them, so they are neither sent nor run.
const LEFT_BEHIND = ["tool_use", "thinking", "redacted_thinking", "connector_text"];
function standing(content) {
  const handover = content.findLastIndex((block) => block.type === "fallback");
  return content.filter((block, i) => i >= handover || !LEFT_BEHIND.includes(block.type));
}

const tool = (name, description, properties) => ({
  name, description, eager_input_streaming: true,
  input_schema: { type: "object", properties: Object.fromEntries(properties.map((key) => [key, { type: "string" }])), required: properties, additionalProperties: false },
});

// Writes or changes one file. `instructions` is the contract plus the job; `field` names the tool
// input that carries the file ("html" for a scene, "wgsl" for a Cut).
export async function writeFile({ client, model, instructions, field, request, file, url, existing, check, signal, onEvent = () => {} }) {
  const started = Date.now();
  const limit = AbortSignal.any([AbortSignal.timeout(LIMIT_MS), ...(signal ? [signal] : [])]);
  const attempts = [], usage = { input: 0, output: 0, cached: 0 };
  const say = (what) => onEvent({ seconds: Number(((Date.now() - started) / 1000).toFixed(1)), what });
  const inputs = { write: z.object({ [field]: z.string().min(1) }), edit: z.object({ find: z.string().min(1), replace: z.string() }) };
  const tools = [
    tool("write", "Save the whole file and play it. Returns the checks and frames.", [field]),
    tool("edit", "Replace one exact piece of the saved file, then play it. `find` must match exactly once.", ["find", "replace"]),
  ];
  const messages = [{ role: "user", content: existing ? `This is the file to change:\n\n${existing}\n\nThe change asked for: ${request}` : request }];
  let saved = existing ?? "", played = null, pictures = [], stopped = "turns", said = "";
  let kept = null, failure = null;   // the last save that passed every check, or the last save while none has

  // One reply, streamed so a long file shows progress. A tool input the SDK cannot parse at all, or a
  // connection dropped part way, is asked for again; what the API itself refuses is not.
  async function reply() {
    for (let tries = 0; ; tries += 1) {
      const stream = client.beta.messages.stream({ ...REQUEST, model, system: instructions, tools, messages }, { signal: limit });
      let lines = 0, shown = 0;
      stream.on("inputJson", (part) => {
        lines += part.split("\\n").length - 1;
        if (lines >= shown + 10) { shown = lines; say(`Writing, ${lines} lines`); }
      });
      try {
        return await stream.finalMessage();
      } catch (error) {
        if (limit.aborted || error instanceof Anthropic.APIError || tries >= 2) throw error;
      }
    }
  }
  // Applies one call to the text. Returns what was wrong with it, or null.
  function apply(call) {
    const input = inputs[call.name]?.safeParse(call.input);
    if (!input?.success) return `INVALID_JSON: ${JSON.stringify(call.input).slice(0, 400)}`;
    if (call.name === "write") { saved = input.data[field]; return null; }
    const matches = saved.split(input.data.find).length - 1;
    if (matches !== 1) return `find matched ${matches} times; it must match exactly once`;
    saved = saved.replace(input.data.find, () => input.data.replace);
    return null;
  }

  // A job cut short keeps what it had saved, unless the person stopped it.
  const orCutShort = (work) => work.catch((error) => {
    if (signal?.aborted || !kept) throw error;
    failure = error;
    return null;
  });

  for (let turn = 0; turn < TURNS; turn += 1) {
    say(turn ? "Looking at the frames" : "Thinking");
    const message = await orCutShort(reply());
    if (!message) break;
    usage.input += message.usage.input_tokens + (message.usage.cache_creation_input_tokens ?? 0);
    usage.cached += message.usage.cache_read_input_tokens ?? 0;
    usage.output += message.usage.output_tokens;
    said = message.content.filter((block) => block.type === "text").map((block) => block.text).join("").trim();
    // Only a reply that ended on its tool calls may run them: any other ending can have cut one short.
    if (message.stop_reason !== "tool_use") { stopped = message.stop_reason; break; }
    const content = standing(message.content);
    messages.push({ role: "assistant", content });

    // Several edits in one reply cost one play, of the file they all leave behind.
    const results = content.filter((block) => block.type === "tool_use").map((call) => ({ call, wrong: apply(call) }));
    const last = results.findLast((result) => !result.wrong);
    if (last && saved !== played?.text) {
      await fs.writeFile(file, saved);
      say("Saved, checking it");
      const result = await orCutShort(check(`${url}?v=${attempts.length}`, saved, signal));
      if (!result) break;
      signal?.throwIfAborted();
      played = { ...result, text: saved };
      attempts.push(played.report);
      if (played.report.passed || !kept?.report.passed) kept = played;
      if (played.pictures.length) pictures = played.pictures;
      say(played.report.passed ? "Passed every check" : "Fixing what a check found");
    }
    messages.push({
      role: "user",
      content: !results.length ? [{ type: "text", text: "Stage received no call. Call `write` or `edit`, or reply with one short sentence if the file is done." }] : results.map(({ call, wrong }) => ({
        type: "tool_result", tool_use_id: call.id, ...(wrong && { is_error: true }),
        content: wrong ?? (call !== last.call ? "Applied. The result of the last change in this turn has the checks." : [
          { type: "text", text: JSON.stringify(played.report) },
          ...played.pictures.map((data) => ({ type: "image", source: { type: "base64", media_type: "image/jpeg", data } })),
        ]),
      })),
    });
  }
  if (failure) {
    if (saved !== kept.text) await fs.writeFile(file, kept.text);
    saved = kept.text;
    pictures = kept.pictures;
  }
  const checks = (failure ? kept : played)?.report ?? null, passed = checks?.passed ?? false;
  return {
    passed, checks, attempts, pictures, usage, said, seconds: Math.round((Date.now() - started) / 1000), bytes: saved.length,
    note: failure ? explain(failure) : stopped === "end_turn" || (stopped === "turns" && passed) ? (attempts.length ? null : "Claude replied without making anything.") : (STOPPED[stopped] ?? `Claude stopped early (${stopped}).`),
  };
}

// What went wrong with a call, in the person's words. Nothing here repeats a key.
export function explain(error, stoppedByPerson = false) {
  if (stoppedByPerson) return "Stopped.";
  if (error.name === "TimeoutError" || error instanceof Anthropic.APIUserAbortError) return "That took more than ten minutes, so Stage stopped it.";
  if (error instanceof Anthropic.AuthenticationError) return "Anthropic did not accept this sign-in. Enter a new key, or sign in again.";
  if (error instanceof Anthropic.PermissionDeniedError) return "This key may not use the chosen model.";
  if (error instanceof Anthropic.RateLimitError) return "Anthropic's rate limit was reached. Wait a minute and try again.";
  if (error instanceof Anthropic.APIConnectionError) return "Stage could not reach Anthropic. Check the connection and try again.";
  if (error instanceof Anthropic.APIError) return error.error?.error?.message ?? error.message;
  return String(error.message ?? error);
}
