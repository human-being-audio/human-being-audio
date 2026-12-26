// The picture. It is another origin in a sandboxed frame, so nothing in a scene file can reach the
// app. The app hands it a port for the plugins' lines, and it reports back what each layer is showing.
import { useEffect, useImperativeHandle, useRef, useState, type Ref } from "react";
import { openRebuilder } from "./rebuild";
import type { Showing } from "./stage.d";

export const OUTPUT = "stage://output";
export type OutputHandle = { line(line: string): void };
// The pad held while no plugin plays, so a set can be looked at without a DAW.
export type Audition = { layer: number; note: number } | null;

// `hears` is whether the scenes are getting a track's real sound, or shapes made from the drum notes.
export function Output({ src, audition, onShowing, ref }: { src: string; audition: Audition; onShowing(showing: Showing, hears: boolean): void; ref: Ref<OutputHandle> }) {
  const [problems, setProblems] = useState<string[]>([]);   // which files are not playing as written, and why
  const [build, setBuild] = useState(0);                    // bumps to load the picture again
  const rebuilder = useRef(openRebuilder(() => setBuild((n) => n + 1)));
  const frame = useRef<HTMLIFrameElement>(null);
  const port = useRef<MessagePort | null>(null);
  const report = useRef(onShowing);
  report.current = onShowing;
  const held = useRef(audition);
  held.current = audition;
  const hold = () => frame.current?.contentWindow?.postMessage({ type: "audition", layer: held.current?.layer ?? 0, note: held.current?.note ?? null }, OUTPUT);
  useEffect(hold, [audition]);

  useImperativeHandle(ref, () => ({
    line: (line) => port.current?.postMessage(line),
  }), []);

  // After a sleep a picture can stay black without being told it was lost.
  useEffect(() => {
    const stop = window.stage.onWake(rebuilder.current.now);
    return () => { stop(); rebuilder.current.stop(); };
  }, []);

  useEffect(() => {
    port.current = null;
    setProblems([]);
    const listen = (event: MessageEvent) => {
      if (event.source !== frame.current?.contentWindow) return;
      if (event.data?.type === "port?" && frame.current?.contentWindow) {
        const channel = new MessageChannel();
        port.current = channel.port1;
        frame.current.contentWindow.postMessage({ type: "port" }, OUTPUT, [channel.port2]);
      }
      // A picture just loaded has no pad held yet.
      if (event.data?.type === "audition?") hold();
      if (event.data?.type === "lost") {
        setProblems(["The graphics processor was reset. The picture is starting again."]);
        rebuilder.current.lost();
      }
      if (event.data?.type !== "state") return;
      report.current(event.data.layers, event.data.hears);
      setProblems(event.data.errors.map(String));
    };
    addEventListener("message", listen);
    return () => removeEventListener("message", listen);
  }, [src, build]);

  // Without allow-top-navigation, a click on the picture does not let a scene replace the app's page.
  return (
    <>
      <div className="stage"><iframe sandbox="allow-scripts allow-same-origin" ref={frame} key={`${build} ${src}`} src={src} title="Output" className="screen" /></div>
      {problems.length > 0 && <ul className="problems unread" role="status">{problems.map((problem) => <li key={problem}>{problem}</li>)}</ul>}
    </>
  );
}
