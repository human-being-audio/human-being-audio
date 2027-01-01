import { useEffect, useMemo, useRef, useState } from "react";
import type { Claude, Library, Showing, StageSet } from "./stage.d";
import { freePads } from "../main/pads.mjs";
import { useHub } from "./useHub";
import { OUTPUT, Output, type Audition, type OutputHandle } from "./Output";
import { Rail, noteName, type Pad } from "./Rail";
import { Knobs } from "./Knobs";
import { fileOf, runDraft, type Draft } from "./draft";
import { Making, Prompt } from "./Prompt";
import { LibraryView } from "./LibraryView";
import { ExportSheet } from "./ExportSheet";
import { SetMenu } from "./SetMenu";
import { ModelMenu } from "./ModelMenu";

const clock = (seconds: number) => `${Math.floor(seconds / 60)}:${String(Math.floor(seconds % 60)).padStart(2, "0")}`;

export function App() {
  const [set, setSet] = useState<StageSet | null>(null);
  const [library, setLibrary] = useState<Library>({ scenes: [], cuts: [], looks: [] });
  const [version, setVersion] = useState(0);              // bumps when the set changes, to reload the picture
  const [showing, setShowing] = useState<Showing>([]);
  const [hears, setHears] = useState(false);
  const [claude, setClaude] = useState<Claude | null>(null);
  const [layer, setLayer] = useState(0);                  // the layer the knobs show, and where new scenes go
  const [audition, setAudition] = useState<Audition>(null); // the pad held while no plugin plays
  const [picked, setPicked] = useState<Pad[]>([]);        // up to two pads: what the agent will work on
  const [view, setView] = useState<"stage" | "library" | "export">("stage");
  const [draft, setDraft] = useState<Draft | null>(null);
  const [recording, setRecording] = useState<number | null>(null);   // when the take started
  const [notRecorded, setNotRecorded] = useState("");                 // why the last take could not start, or ended early
  const [, tick] = useState(0);
  const output = useRef<OutputHandle>(null);
  const transport = useHub((line) => output.current?.line(line));

  const refresh = (next: StageSet) => { setSet(next); setVersion((n) => n + 1); window.stage.call("library:list").then(setLibrary); };
  useEffect(() => { window.stage.call("set:get").then(refresh); window.stage.call("claude:get").then(setClaude); }, []);
  useEffect(() => { window.stage.call("take:recording").then(setRecording); }, []);   // begun before the page was loaded again
  useEffect(() => window.stage.onTakeEnded((why) => { setRecording(null); setNotRecorded(`The take ended early: ${why}`); }), []);
  // A set opens on its first scene, so there is a picture before there is a DAW.
  useEffect(() => {
    const first = set?.layers.findIndex((entry) => Object.keys(entry.scenes).length > 0) ?? -1;
    setAudition(set && first >= 0 ? { layer: first, note: Math.min(...Object.keys(set.layers[first]!.scenes).map(Number)) } : null);
  }, [set?.file]);
  useEffect(() => {
    if (recording === null) return;
    const timer = setInterval(() => tick((n) => n + 1), 500);
    return () => clearInterval(timer);
  }, [recording]);

  const names = useMemo(() => new Map([...library.scenes, ...library.cuts, ...library.looks].map((item) => [item.url, item])), [library]);
  if (!set) return null;

  // The picture: the set, or the scene just made, playing against whatever the DAW is doing.
  const made = fileOf(draft?.made);
  const preview = made?.kind === "scenes" ? made.url : null;
  const src = preview
    ? `${OUTPUT}/index.html?live=port&fx=0&layers=${encodeURIComponent(preview)}`
    : `${OUTPUT}/index.html?live=port&fx=${set.look ? 1 : 0}&set=${encodeURIComponent(`/home/sets/${encodeURIComponent(set.file)}`)}&v=${version}`;

  const free = freePads(set.layers[layer]?.scenes ?? {})[0] ?? null;
  const target = draft?.target?.note ?? free;
  const full = free === null;
  const pick = (pad: Pad) => {
    setLayer(pad.layer);
    setPicked((now) => (now.some((p) => p.layer === pad.layer && p.note === pad.note) ? now.filter((p) => !(p.layer === pad.layer && p.note === pad.note)) : [...now, pad].slice(-2)));
    setAudition({ layer: pad.layer, note: pad.note });
  };

  // What is picked decides what the agent makes.
  const make = async (request: string) => {
    const [first, second] = picked;
    const work = first && second ? { pair: [first.url, second.url] as [string, string] } : first ? { change: first.url } : {};
    await runDraft(window.stage, setDraft, request, work, first && !second ? first : null);
    window.stage.call("library:list").then(setLibrary);
  };
  // Leaving a set leaves what was being made for it, so nothing is written, or billed, that nobody will see.
  const change = (next: StageSet) => {
    if (next.file !== set.file) { window.stage.call("agent:stop"); setPicked([]); setDraft(null); setLayer(0); setView("stage"); }
    refresh(next);
  };
  const keep = async () => {
    if (!made || (made.kind === "scenes" && target === null)) return;
    const next = made.kind === "cuts"
      ? await window.stage.call("set:choose", { cut: made.url })
      : await window.stage.call("set:assign", { layer: draft?.target?.layer ?? layer, note: draft?.target?.note, url: made.url });
    setDraft(null);
    setPicked([]);
    refresh(next);
  };
  const discard = async () => {
    if (made) await window.stage.call("agent:discard", { url: made.url });
    setDraft(null);
    window.stage.call("library:list").then(setLibrary);
  };
  const record = async () => {
    const starting = recording === null;
    const answer = await (starting ? window.stage.call("take:record", { soundId: transport.soundId }) : window.stage.call("take:finish"));
    const why = answer && "error" in answer ? answer.error : null;
    setNotRecorded(why === null ? "" : starting ? `Nothing is recorded: ${why}` : `The take may not be whole: ${why}`);
    setRecording(starting && why === null ? Date.now() : null);
  };

  const asks = picked.length === 2 ? `Make a cut from ${names.get(picked[0]!.url)?.name} to ${names.get(picked[1]!.url)?.name}`
    : picked.length === 1 ? `Change ${names.get(picked[0]!.url)?.name}` : "Make a scene";

  return (
    <div className="app">
      <header className="bar">
        <SetMenu set={set} onChange={change} />
        <div className="transport">
          <span className={transport.connected ? "link on" : "link"}><i />{transport.connected ? "Connected" : "No plugin"}</span>
          {transport.connected && <span>{transport.bpm} bpm</span>}
          {transport.connected && <span className="position">{transport.position}</span>}
          {transport.connected && <span className={hears ? "link on" : "link"} title={hears ? "Scenes hear the song" : "No track sends sound. Scenes follow the drum notes."}><i />{hears ? "Sound" : "Notes only"}</span>}
        </div>
        <nav>
          <button onClick={record} aria-pressed={recording !== null} disabled={!transport.connected && recording === null}>
            <i className={recording !== null ? "dot live" : "dot"} />{recording !== null ? clock((Date.now() - recording) / 1000) : "Record"}
          </button>
          <button onClick={() => setView(view === "library" ? "stage" : "library")} aria-pressed={view === "library"}>Library</button>
          <button onClick={() => setView("export")}>Export</button>
        </nav>
      </header>
      {notRecorded && <p className="unread notice" role="alert">{notRecorded}</p>}

      {full && <p className="notice" role="status">Layer full. Choose another layer to add a scene.</p>}
      <div className="body">
        <Rail set={set} names={names} showing={showing} transport={transport} layer={layer} picked={picked} landing={made?.kind === "scenes" && !draft?.target ? free : null}
          onLayer={setLayer} onPick={pick} onEmpty={(index) => { setLayer(index); setView("library"); }}
          onCut={() => { const urls = library.cuts.map((c) => c.url); window.stage.call("set:choose", { cut: urls[(urls.indexOf(set.cut ?? "") + 1) % urls.length] ?? null }).then(refresh); }}
          onLook={() => { const urls = [null, ...library.looks.map((l) => l.url)]; window.stage.call("set:choose", { look: urls[(urls.indexOf(set.look) + 1) % urls.length] ?? null }).then(refresh); }} />

        <main className="main">
          {view === "library"
            ? <LibraryView library={library} full={full} layerName={set.layers[layer]?.name ?? ""} cut={set.cut}
                onScene={(url) => window.stage.call("set:assign", { layer, url }).then((next) => { refresh(next); setView("stage"); })}
                onCut={(url) => window.stage.call("set:choose", { cut: url }).then(refresh)} />
            : <Output ref={output} src={src} audition={audition} onShowing={(layers, sound) => { setShowing(layers); setHears(sound); }} />}
          {draft
            ? <Making draft={draft} names={names} keepLabel={made?.kind === "cuts" ? "Keep as the cut" : target === null ? null : `Keep on ${noteName(target)}`} onKeep={keep} onDiscard={discard} />
            : <Knobs title={set.layers[layer]?.name ?? ""} scene={names.get(set.layers[layer]?.scenes[showing[layer]?.to ?? -1] ?? "")?.name ?? ""} names={showing[layer]?.knobs ?? []} values={transport.knobs[layer + 1] ?? []} />}
          {claude && <Prompt placeholder={claude.source ? asks : "Sign in to make scenes with Claude"} busy={(full && picked.length === 0) || (draft !== null && draft.made === null) || !claude.source} onSubmit={make}>
            <ModelMenu claude={claude} onChange={setClaude} />
          </Prompt>}
        </main>
      </div>

      {view === "export" && <ExportSheet onClose={() => setView("stage")} />}
    </div>
  );
}
