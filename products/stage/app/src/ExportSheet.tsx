// A take to video: pick the take, the size and the frame rate.
import { useEffect, useState } from "react";
import type { Exported, Take } from "./stage.d";

const length = (seconds: number | null) => {
  if (seconds === null) return "no sound";
  const whole = Math.round(seconds);
  return `${Math.floor(whole / 60)}:${String(whole % 60).padStart(2, "0")}`;
};

export function ExportSheet({ onClose }: { onClose(): void }) {
  const [takes, setTakes] = useState<Take[] | null>(null);
  const [take, setTake] = useState("");
  const [height, setHeight] = useState(1080);
  const [fps, setFps] = useState(60);
  const [state, setState] = useState<"idle" | "working" | Exported>("idle");

  useEffect(() => { window.stage.call("take:list").then((list) => { setTakes(list); setTake(list.find((entry) => !entry.error && !entry.recording)?.name ?? ""); }); }, []);
  const run = async () => {
    setState("working");
    setState(await window.stage.call("take:export", { take, height, fps }).catch((error) => ({ error: String(error.message ?? error) })));
  };
  const done = typeof state === "object" ? state : null;
  const file = done && !("error" in done) ? done : null;
  const failed = done && "error" in done ? done.error : null;

  return (
    <div className="scrim" onClick={(event) => event.target === event.currentTarget && state !== "working" && onClose()}>
      <form className="sheet" role="dialog" aria-label="Export" onSubmit={(event) => { event.preventDefault(); run(); }}>
        <h1>Export</h1>
        {takes?.length === 0 && <p className="quiet">No takes yet. Press Record while the song plays.</p>}
        {takes && takes.length > 0 && (
          <fieldset disabled={state === "working"}>
            <legend>Take</legend>
            <div className="takes">
              {takes.map((entry) => (
                <label key={entry.name} className={entry.name === take ? "choice on" : "choice"} title={entry.error}>
                  <input type="radio" name="take" checked={entry.name === take} disabled={Boolean(entry.error) || entry.recording} onChange={() => { setTake(entry.name); setState("idle"); }} />
                  <span>{entry.name}</span>{entry.error ? <span className="unread">can’t be read</span> : <code>{entry.recording ? "recording" : length(entry.seconds)}</code>}
                </label>
              ))}
            </div>
          </fieldset>
        )}
        <div className="pair">
          <div><span id="size">Size</span>
            <div className="segments" role="group" aria-labelledby="size">
              {[1080, 2160].map((value) => <button type="button" key={value} aria-pressed={height === value} disabled={state === "working"} onClick={() => { if (value !== height) { setHeight(value); setState("idle"); } }}>{value}p</button>)}
            </div>
          </div>
          <div><span id="rate">Frames a second</span>
            <div className="segments" role="group" aria-labelledby="rate">
              {[30, 60, 90, 120].map((value) => <button type="button" key={value} aria-pressed={fps === value} disabled={state === "working"} onClick={() => { if (value !== fps) { setFps(value); setState("idle"); } }}>{value}</button>)}
            </div>
          </div>
        </div>
        <div className="row">
          <code>{state === "working" ? "Exporting" : failed ?? (file ? `${file.megabytes} MB · ${fps} fps` : "")}</code>
          <div className="actions">
            {state === "working"
              ? <button type="button" onClick={() => window.stage.call("take:stop")}>Stop</button>
              : <button type="button" onClick={onClose}>{file ? "Done" : "Cancel"}</button>}
            {file
              ? <button type="button" className="primary" onClick={() => window.stage.call("reveal", { file: file.file })}>Show in Finder</button>
              : <button type="submit" className="primary" disabled={!take || state === "working"}>Export</button>}
          </div>
        </div>
      </form>
    </div>
  );
}
