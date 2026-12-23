// Who writes, and how Stage signs in. Both live beside the prompt, since that is where they matter.
// With no sign-in the button says so, and the menu says plainly what to do.
import { useEffect, useRef, useState } from "react";
import type { Claude } from "./stage.d";

const SOURCES = { key: "Using the key you saved in Stage", environment: "Using the key set on this computer", login: "Using this computer's Anthropic login" };

export function ModelMenu({ claude, onChange }: { claude: Claude; onChange(next: Claude): void }) {
  const [open, setOpen] = useState(false);
  const [key, setKey] = useState("");
  const [checking, setChecking] = useState(false);
  const box = useRef<HTMLDivElement>(null);
  useEffect(() => {
    if (!open) return;
    const shut = (event: Event) => { if (event instanceof KeyboardEvent ? event.key === "Escape" : !box.current?.contains(event.target as Node)) setOpen(false); };
    addEventListener("pointerdown", shut);
    addEventListener("keydown", shut);
    return () => { removeEventListener("pointerdown", shut); removeEventListener("keydown", shut); };
  }, [open]);

  // The key leaves this page's memory as soon as it is handed over, kept or not.
  const save = async () => {
    setChecking(true);
    const typed = key;
    setKey("");
    onChange(await window.stage.call("claude:key", { key: typed }));
    setChecking(false);
  };
  const name = claude.models.find((model) => model.id === claude.model)?.name;

  return (
    <div className="model" ref={box}>
      <button type="button" aria-haspopup="dialog" aria-expanded={open} className={claude.source ? "" : "needed"} onClick={() => setOpen(!open)}>
        {claude.source ? name : "Sign in"}
        <svg aria-hidden="true" width="12" height="12" viewBox="0 0 12 12" fill="none" stroke="currentColor" strokeWidth="1.5" strokeLinecap="round" strokeLinejoin="round"><path d="M3 7.5 6 4.5 9 7.5" /></svg>
      </button>
      {open && (
        <div className="model-sheet" role="dialog" aria-label="Model and sign-in">
          <div className="segments" role="group" aria-label="Model">
            {claude.models.map((model) => <button type="button" key={model.id} aria-pressed={model.id === claude.model} onClick={() => window.stage.call("claude:model", { id: model.id }).then(onChange)}>{model.name}</button>)}
          </div>
          {claude.source
            ? <p>{SOURCES[claude.source]}.{" "}{claude.source === "key" && <button type="button" className="plain" onClick={() => window.stage.call("claude:forget").then(onChange)}>Remove it</button>}</p>
            : <>
                <p>Stage makes scenes with Claude, billed to your own Anthropic account.</p>
                <p>With Anthropic's command-line tool, run <code>ant auth login</code> in a terminal, then <button type="button" className="plain" onClick={() => window.stage.call("claude:get").then(onChange)}>check again</button>.</p>
                <p>Or paste an API key from the Claude Console. Stage keeps it encrypted on this computer.</p>
                <div className="key">
                  <input type="password" aria-label="Anthropic API key" placeholder="sk-ant-" autoComplete="off" value={key} disabled={checking}
                    onChange={(event) => setKey(event.target.value)} onKeyDown={(event) => { if (event.key === "Enter") { event.preventDefault(); if (key.trim()) save(); } }} />
                  <button type="button" className="primary" disabled={!key.trim() || checking} onClick={save}>{checking ? "Checking" : "Save"}</button>
                </div>
              </>}
          {claude.error && <p className="check failed" role="alert">{claude.error}</p>}
        </div>
      )}
    </div>
  );
}
