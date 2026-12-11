import {
  createContext,
  useContext,
  useEffect,
  useState,
  type ReactNode,
} from "react";
import { staticFile, useDelayRender } from "remotion";

type Measurements = {
  names: Record<string, string>;
  traces: Record<string, number[][]>;
};
const Data = createContext<Measurements | null>(null);

export const Recordings = ({ children }: { children: ReactNode }) => {
  const [record, setRecord] = useState<Measurements>();
  const { delayRender, continueRender, cancelRender } = useDelayRender();
  const [id] = useState(() =>
    delayRender("Read catalog and measured stem envelopes"),
  );
  useEffect(() => {
    const get = async (file: string) => {
      const response = await fetch(staticFile(file));
      if (!response.ok) throw new Error("Run finish.py to create " + file);
      return response.json();
    };
    Promise.all([get("names.json"), get("traces.json")])
      .then(([names, traces]) => {
        setRecord({ names, traces });
        continueRender(id);
      })
      .catch(cancelRender);
  }, [cancelRender, continueRender, id]);
  if (!record) return null;
  return <Data.Provider value={record}>{children}</Data.Provider>;
};

export const useMusic = () => {
  const data = useContext(Data);
  if (!data) throw new Error("Mount inside Recordings");
  return data;
};

export const Trace = ({
  track,
  frame,
  tint,
  width,
  height,
  speed = 2,
}: {
  track: string;
  frame: number;
  tint: string;
  width: number;
  height: number;
  speed?: number;
}) => {
  const { traces } = useMusic();
  const count = Math.round(width / 5);
  const mid = Math.round(count * 0.4);
  const peaks = traces[track];
  const lines = Array.from({ length: count }, (_, i) => {
    const pos = frame * 8 + (i - mid) * speed;
    const row = peaks[Math.floor(pos / 8)];
    const peak = row ? Math.max(...row.slice(pos % 8, (pos % 8) + speed)) : 0;
    const h = Math.max(1, (peak * height) / 518);
    return (
      "M" +
      (i * 5 + 1) +
      " " +
      (height / 2 - h).toFixed(1) +
      "v" +
      (2 * h).toFixed(1)
    );
  });
  return (
    <svg width={width} height={height}>
      <path stroke={tint} strokeWidth="2.75" d={lines.slice(0, mid).join("")} />
      <path
        stroke={tint}
        opacity=".34"
        strokeWidth="2.75"
        d={lines.slice(mid).join("")}
      />
      <path
        stroke="#fff"
        strokeWidth="2"
        d={"M" + (mid * 5 + 1) + " 0v" + height}
      />
    </svg>
  );
};
