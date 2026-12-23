// A stand-in for Anthropic's API, for tests: it answers from a script and keeps what it was sent.
// Each entry of `turns` is one reply: { content, stop_reason } with whole content blocks.
import http from "node:http";

const sse = (events) => events.map((event) => `event: ${event.type}\ndata: ${JSON.stringify(event)}\n\n`).join("");
function stream({ content, stop_reason, model = "claude-opus-5-6" }) {
  const parts = content.flatMap((block, index) => {
    const start = block.type === "tool_use" ? { ...block, input: {} } : block.type === "text" ? { type: "text", text: "" } : block;
    const text = block.type === "tool_use" ? JSON.stringify(block.input) : block.text ?? "";
    const pieces = block.type === "thinking" ? [] : text.match(/[\s\S]{1,200}/g) ?? [];
    return [
      { type: "content_block_start", index, content_block: start },
      ...pieces.map((piece) => ({ type: "content_block_delta", index, delta: block.type === "tool_use" ? { type: "input_json_delta", partial_json: piece } : { type: "text_delta", text: piece } })),
      { type: "content_block_stop", index },
    ];
  });
  return sse([
    { type: "message_start", message: { id: "msg_test", type: "message", role: "assistant", model, content: [], stop_reason: null, stop_sequence: null, usage: { input_tokens: 10, output_tokens: 1 } } },
    ...parts, { type: "message_delta", delta: { stop_reason, stop_sequence: null }, usage: { output_tokens: 20 } }, { type: "message_stop" },
  ]);
}

export async function fakeAnthropic({ turns = [], goodKey = "sk-ant-test" } = {}) {
  const requests = [];
  const server = http.createServer(async (request, response) => {
    let body = "";
    for await (const chunk of request) body += chunk;
    const json = (status, value) => response.writeHead(status, { "content-type": "application/json" }).end(JSON.stringify(value));
    const key = request.headers["x-api-key"] ?? request.headers.authorization?.replace("Bearer ", "");
    if (key !== goodKey) return json(401, { type: "error", error: { type: "authentication_error", message: "invalid x-api-key" } });
    if (request.url.startsWith("/v1/models/")) return json(200, { type: "model", id: request.url.split("/").at(-1), display_name: "Test", created_at: "2026-12-01T00:00:00Z" });
    requests.push({ headers: request.headers, body: JSON.parse(body) });
    const turn = turns[requests.length - 1];
    if (!turn) return json(500, { type: "error", error: { type: "api_error", message: "the script ran out" } });
    if (turn.status) return json(turn.status, turn.body);
    response.writeHead(200, { "content-type": "text/event-stream" }).end(stream(turn));
  });
  await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));
  return { requests, url: `http://127.0.0.1:${server.address().port}`, close: () => new Promise((resolve) => { server.closeAllConnections(); server.close(resolve); }) };
}
