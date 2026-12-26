// Which Claude writes, and the sign-in it uses. The key a person types is encrypted with the system's
// own key store before it touches the disk, and no page is ever given it back.
import Anthropic from "@anthropic-ai/sdk";
import { defaultCredentials } from "@anthropic-ai/sdk/lib/credentials/credential-chain";
import fs from "node:fs/promises";
import path from "node:path";
import { saveFile } from "./files.mjs";

export const MODELS = [{ id: "claude-opus-5-6", name: "Opus 5.6" }, { id: "claude-sonnet-5-6", name: "Sonnet 5.6" }];

// `folder` is the app's own data folder; `vault` is Electron's safeStorage.
export function openClaude(folder, vault, env = process.env) {
  const keyFile = path.join(folder, "anthropic.key"), settingsFile = path.join(folder, "settings.json");
  const settings = async () => { try { return JSON.parse(await fs.readFile(settingsFile, "utf8")) ?? {}; } catch { return {}; } };
  // On Linux without a password manager the store would only scramble the key, so it does not count.
  const safe = async () => (await vault.isAsyncEncryptionAvailable()) && (process.platform !== "linux" || vault.getSelectedStorageBackend() !== "basic_text");
  async function savedKey() {
    const sealed = await fs.readFile(keyFile).catch(() => null);
    if (!sealed) return null;
    return vault.decryptStringAsync(sealed).then(({ result }) => result, () => null);
  }
  // Where the sign-in comes from. A key typed here comes first, because the person chose it here;
  // after that, whatever Anthropic's SDK finds by itself.
  async function source() {
    if (await savedKey()) return "key";
    if (env.ANTHROPIC_API_KEY || env.ANTHROPIC_AUTH_TOKEN) return "environment";
    const found = await defaultCredentials({ baseURL: "https://api.anthropic.com", fetch }).catch(() => null);
    return found ? "login" : null;
  }
  const model = async () => { const chosen = (await settings()).model; return MODELS.some(({ id }) => id === chosen) ? chosen : MODELS[0].id; };
  const state = async () => ({ model: await model(), models: MODELS, source: await source() });

  return {
    state, model,
    async client() {
      const key = await savedKey();
      return key ? new Anthropic({ apiKey: key }) : new Anthropic();
    },
    async choose(id) {
      if (!MODELS.some((entry) => entry.id === id)) throw new Error("no such model");
      await saveFile(settingsFile, JSON.stringify({ ...(await settings()), model: id }));
      return state();
    },
    // Asks Anthropic whether the key works before keeping it. That request is free.
    async saveKey(typed) {
      const key = typed.trim();
      if (!key) return { ...(await state()), error: "Paste a key first." };
      if (!(await safe())) return { ...(await state()), error: "This computer has no safe place to keep a key. Set ANTHROPIC_API_KEY instead." };
      try {
        await new Anthropic({ apiKey: key, maxRetries: 1, timeout: 15000 }).models.retrieve(await model());
      } catch (error) {
        const why = error instanceof Anthropic.AuthenticationError ? "Anthropic did not accept that key."
          : error instanceof Anthropic.APIConnectionError ? "Stage could not reach Anthropic to check the key. Try again when you are online." : null;
        if (why) return { ...(await state()), error: why };
      }
      await saveFile(keyFile, await vault.encryptStringAsync(key), { mode: 0o600 });
      return state();
    },
    async forgetKey() {
      await fs.rm(keyFile, { force: true });
      return state();
    },
  };
}
