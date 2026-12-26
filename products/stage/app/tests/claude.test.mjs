// The sign-in and the model: what is kept, where, and what a page is told.
import test from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs/promises";
import os from "node:os";
import path from "node:path";
import { openClaude } from "../main/claude.mjs";
import { fakeAnthropic } from "./anthropic.mjs";

// The SDK looks for a login in this folder. An empty one keeps the machine's own out of the test.
process.env.ANTHROPIC_CONFIG_DIR = await fs.mkdtemp(path.join(os.tmpdir(), "stage-config-"));
for (const name of ["ANTHROPIC_API_KEY", "ANTHROPIC_AUTH_TOKEN", "ANTHROPIC_PROFILE"]) delete process.env[name];
const vault = (available = true) => ({
  isAsyncEncryptionAvailable: async () => available, getSelectedStorageBackend: () => "gnome_libsecret",
  encryptStringAsync: async (text) => Buffer.from([...text].reverse().join("")), decryptStringAsync: async (sealed) => ({ result: [...sealed.toString()].reverse().join("") }),
});
const open = async (options = {}) => { const folder = await fs.mkdtemp(path.join(os.tmpdir(), "stage-claude-")); return { folder, claude: openClaude(folder, vault(options.available), options.env ?? {}) }; };
const withApi = async (work) => { const api = await fakeAnthropic(); process.env.ANTHROPIC_BASE_URL = api.url; try { return await work(); } finally { delete process.env.ANTHROPIC_BASE_URL; await api.close(); } };

test("Opus writes until the person chooses Sonnet, and no other model can be chosen", async () => {
  const { claude, folder } = await open();
  assert.equal((await claude.state()).model, "claude-opus-5-6");
  assert.equal((await claude.choose("claude-sonnet-5-6")).model, "claude-sonnet-5-6");
  await assert.rejects(claude.choose("claude-haiku-5-5"));
  await fs.writeFile(path.join(folder, "settings.json"), JSON.stringify({ model: "claude-opus-4-8" }));
  assert.equal((await claude.state()).model, "claude-opus-5-6");
});
test("with nothing to sign in with, the state says so", async () => {
  assert.equal((await (await open()).claude.state()).source, null);
  assert.equal((await (await open({ env: { ANTHROPIC_API_KEY: "x" } })).claude.state()).source, "environment");
});
test("a key is checked, sealed on disk for this user alone, and never in what a page is told", () => withApi(async () => {
  const { claude, folder } = await open();
  const state = await claude.saveKey("  sk-ant-test \n");
  assert.equal(state.source, "key");
  assert.doesNotMatch(JSON.stringify(state), /sk-ant/);
  const file = path.join(folder, "anthropic.key");
  assert.doesNotMatch(await fs.readFile(file, "utf8"), /sk-ant/);
  if (process.platform !== "win32") assert.equal((await fs.stat(file)).mode & 0o777, 0o600);
  assert.equal((await claude.client()).apiKey, "sk-ant-test");
  assert.equal((await claude.forgetKey()).source, null);
}));
test("a key Anthropic refuses is not kept", () => withApi(async () => {
  const { claude, folder } = await open();
  assert.match((await claude.saveKey("sk-ant-wrong")).error, /did not accept/);
  assert.deepEqual(await fs.readdir(folder), []);
}));
test("without a safe place to keep it, a key is not kept", async () => {
  const { claude, folder } = await open({ available: false });
  assert.match((await claude.saveKey("sk-ant-test")).error, /no safe place/);
  assert.deepEqual(await fs.readdir(folder), []);
});
test("settings that cannot be read are no settings, and the next choice mends them", async () => {
  for (const text of ["", "{", "null"]) {
    const { claude, folder } = await open();
    await fs.writeFile(path.join(folder, "settings.json"), text);
    assert.equal((await claude.state()).model, "claude-opus-5-6");
    assert.equal((await claude.choose("claude-sonnet-5-6")).model, "claude-sonnet-5-6");
    assert.deepEqual(await fs.readdir(folder), ["settings.json"]);
  }
});
