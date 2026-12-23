// The order a player of aligned loops loads its tracks in, and what is heard meanwhile. The tracks
// heard first load first and sound as soon as they are in; the rest follow and join silently, so
// choosing one is then immediate. app/aligned-loop.ts gives it the network and Web Audio.

export type Levels = Readonly<Record<string, number>>;

export interface Hearing {
  // The tracks heard, each at its level. None sounds until all have loaded.
  readonly levels: Levels;
  // Heard while `levels` loads. It has to be the same music, or the listener is told one thing and
  // played another.
  readonly standIn?: Levels;
  // Tracks a blind test switches between: were one heard before the others had loaded, the wait
  // for another would say which it is.
  readonly together?: readonly string[];
}

export type LoopStatus = "loading" | "playing" | "standing-in";

export interface LoopOrderOptions<Sound> {
  readonly tracks: readonly string[];
  // What earlier plays loaded; every track that arrives is added to it.
  readonly loaded: Map<string, Sound>;
  readonly load: (id: string) => Promise<Sound>;
  // Starts a track silently, in time with those already playing.
  readonly join: (id: string, sound: Sound) => void;
  // Every track not named is silent.
  readonly setLevels: (levels: Levels) => void;
  readonly onStatus: (status: LoopStatus) => void;
  // A track being listened to can't be loaded.
  readonly onError: () => void;
}

export interface LoopOrder {
  readonly hear: (next: Hearing) => void;
  readonly stop: () => void;
}

// How many tracks nobody has asked to hear load at once: few, so one chosen meanwhile gets most of
// the connection.
const REST_AT_ONCE = 2;

export const startLoopOrder = <Sound>(
  options: LoopOrderOptions<Sound>,
  first: Hearing
): LoopOrder => {
  const { join, load, loaded, onError, onStatus, setLevels, tracks } = options;
  const loading = new Set<string>();
  const failed = new Set<string>();
  let hearing = first;
  let status: LoopStatus | null = null;
  let begun = false;
  let stopped = false;

  const missing = (ids: readonly string[]) =>
    ids.filter((id) => !loaded.has(id));
  const wanted = () =>
    missing([...Object.keys(hearing.levels), ...(hearing.together ?? [])]);
  const standingIn = () => missing(Object.keys(hearing.standIn ?? {}));
  // What the listener is waiting for: the stand-in first, then what it stands in for.
  const urgent = () => {
    const wait = wanted();
    const standIn = wait.length > 0 ? standingIn() : [];
    return standIn.length > 0 ? standIn : wait;
  };

  const sound = (next: LoopStatus, levels: Levels) => {
    if (next !== "loading" && !begun) {
      begun = true;
      for (const [id, track] of loaded) {
        join(id, track);
      }
    }
    if (begun) {
      setLevels(levels);
    }
    if (next !== status) {
      status = next;
      onStatus(next);
    }
  };

  const update = () => {
    if (wanted().length === 0) {
      sound("playing", hearing.levels);
    } else if (hearing.standIn !== undefined && standingIn().length === 0) {
      sound("standing-in", hearing.standIn);
    } else {
      sound("loading", {});
    }

    const next = urgent();
    for (const id of next) {
      fetchTrack(id);
    }
    if (next.length === 0) {
      for (const id of missing(tracks)) {
        if (loading.size < REST_AT_ONCE && !failed.has(id)) {
          fetchTrack(id);
        }
      }
    }
  };

  const receive = async (id: string) => {
    try {
      const track = await load(id);
      loading.delete(id);
      if (stopped) {
        return;
      }
      loaded.set(id, track);
      if (begun) {
        join(id, track);
      }
    } catch {
      loading.delete(id);
      if (stopped) {
        return;
      }
      if (urgent().includes(id)) {
        stopped = true;
        onError();
        return;
      }
      failed.add(id);
    }
    update();
  };

  const fetchTrack = (id: string) => {
    if (loading.has(id)) {
      return;
    }
    loading.add(id);
    void receive(id);
  };

  update();
  return {
    hear: (next) => {
      hearing = next;
      if (!stopped) {
        update();
      }
    },
    stop: () => {
      stopped = true;
    },
  };
};
