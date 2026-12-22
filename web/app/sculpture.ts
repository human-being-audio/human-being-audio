// The site-wide sculpture. One 3D stage lives in the root layout for the whole visit; each page
// binds to it by markup alone:
//   [data-shot]           where the sculpture stands while that part of the page is in view
//                         (data-zoom, data-az, data-elv tune the camera), in document order
//   [data-grab]           a surface the hand plays the sculpture on: most forms twist when dragged
//                         and are hit when tapped, some play their own gesture (sculpture/gestures.ts)
//   [data-grab-hint]      says what the hand does to the form on show
//   [data-plugin]         a plug-in (data-form, data-hue, data-bpm, data-kind); cards in the
//                         catalogue show theirs when hovered, focused or scrolled to the centre
//   [data-stage-plugin]   the plug-in a page pins (its product page)
//   .hero__dock           the hero's expandable console: picker, vowel pad, macros, Hit and Freeze
// The catalogue and every download stay server-rendered; none of this is needed to use the site.

import { HERO_PLUGIN_EVENT } from "./hero-caption-link.tsx";
import { mountDockControls } from "./sculpture/dock-controls.ts";
import type { SculptureStageState } from "./sculpture/forms/index.ts";
import { gestureHint } from "./sculpture/gestures.ts";
import { startHoberman } from "./sculpture/hoberman.ts";
import {
  evaluateStagePolicy,
  readStagePolicyEnv,
  skipReasonStatus,
} from "./sculpture/stage-policy.ts";
import type { StageApi } from "./sculpture/stage3d.ts";

const loadStage3d = async () => await import("./sculpture/stage3d.ts");

export interface SculptureController {
  bind: () => void;
  dispose: () => void;
}

interface PluginMeta {
  readonly id: string;
  readonly href: string;
  readonly name: string;
  readonly form: string;
  readonly hue: number;
  readonly bpm: number;
  readonly kind: string;
}

// Visually distinct hero reel order (starts on Livecut Redux so SSR matches first paint).
const HERO_REEL_ORDER: readonly string[] = [
  "livecut-redux",
  "tract-form",
  "pole-field",
  "torus-glide",
  "resolvent",
  "prism-vein",
  "hba-2x9",
  "strike-body",
  "cutline",
  "kick-stencil",
  "subprint",
  "backplane",
  "phase-weld",
  "diptych",
];
const HERO_CYCLE_MS = 6500;

const queryEl = (
  selector: string,
  scope: ParentNode = document
): HTMLElement | null => {
  const el = scope.querySelector(selector);
  return el instanceof HTMLElement ? el : null;
};

const queryEls = (
  selector: string,
  scope: ParentNode = document
): HTMLElement[] => {
  const result: HTMLElement[] = [];
  for (const el of scope.querySelectorAll(selector)) {
    if (el instanceof HTMLElement) {
      result.push(el);
    }
  }
  return result;
};

const xorUint32 = (a: number, b: number): number => {
  let result = 0;
  let bit = 1;
  let x = a;
  let y = b;
  while (x > 0 || y > 0) {
    if (x % 2 !== y % 2) {
      result += bit;
    }
    x = Math.floor(x / 2);
    y = Math.floor(y / 2);
    bit *= 2;
  }
  return result;
};

const seedOf = (id: string): number => {
  let hash = 2_166_136_261;
  for (const ch of id) {
    const signed = Math.imul(
      xorUint32(hash, ch.codePointAt(0) ?? 0),
      16_777_619
    );
    hash = signed < 0 ? signed + 4_294_967_296 : signed;
  }
  return hash / 2 ** 32;
};

const logStageError = (reason: unknown): void => {
  console.warn("[stage]", reason);
};

// Hands this page's shots and grab zones to a running stage.
const attach = (
  stageApi: StageApi | null,
  shots: readonly HTMLElement[],
  signal: AbortSignal
): void => {
  if (stageApi === null || signal.aborted || shots.length === 0) {
    return;
  }
  stageApi.setShots(shots);
  stageApi.bindGrab(queryEls("[data-grab]"), signal);
};

const buildReel = (plugins: Map<string, PluginMeta>): string[] => {
  const ordered: string[] = [];
  for (const id of HERO_REEL_ORDER) {
    if (plugins.has(id)) {
      ordered.push(id);
    }
  }
  for (const id of plugins.keys()) {
    if (!ordered.includes(id)) {
      ordered.push(id);
    }
  }
  return ordered;
};

interface HeroCycleOptions {
  hero: HTMLElement;
  grab: HTMLElement | null;
  reel: readonly string[];
  formOf: (id: string) => string | null;
  stage: SculptureStageState;
  reducedMotion: MediaQueryList;
  show: (id: string) => boolean;
  signal: AbortSignal;
}

const createHeroCycler = ({
  hero,
  grab,
  reel,
  formOf,
  stage,
  reducedMotion,
  show,
  signal,
}: HeroCycleOptions) => {
  const caption = queryEl("[data-hero-caption]", hero);
  const progress = queryEl("[data-hero-progress]", hero);
  const nextBtn = queryEl("[data-hero-next]", hero);
  let heroInView = true;
  let dockOpen = false;
  let timer: ReturnType<typeof globalThis.setTimeout> | null = null;

  const stopTimer = (): void => {
    if (timer !== null) {
      globalThis.clearTimeout(timer);
      timer = null;
    }
  };

  const restartProgressBar = (active: boolean): void => {
    if (caption !== null) {
      caption.dataset.cycling = String(active);
    }
    if (progress === null) {
      return;
    }
    progress.style.animation = "none";
    if (active) {
      progress.getBoundingClientRect();
      progress.style.animation = "";
    }
  };

  const canCycle = (): boolean =>
    reel.length > 1 &&
    heroInView &&
    !dockOpen &&
    !stage.frozen &&
    !reducedMotion.matches &&
    !document.hidden;

  const nextId = (): string | null => {
    if (reel.length < 2) {
      return null;
    }
    const currentIndex =
      stage.pluginId === null ? 0 : reel.indexOf(stage.pluginId);
    return reel[(currentIndex + 1) % reel.length] ?? null;
  };

  const stepNext = (): void => {
    const id = nextId();
    if (id !== null) {
      show(id);
    }
  };

  const syncCycle = (): void => {
    const active = canCycle();
    const upNext = nextId();
    stage.autoShowcase = heroInView && !dockOpen;
    stage.next = heroInView && upNext !== null ? formOf(upNext) : null;
    stopTimer();
    restartProgressBar(active);
    if (active) {
      timer = globalThis.setTimeout(() => {
        stepNext();
        syncCycle();
      }, HERO_CYCLE_MS);
    }
  };

  const observer = new IntersectionObserver(
    (entries) => {
      for (const entry of entries) {
        if (entry.target === hero) {
          heroInView = entry.isIntersecting;
          syncCycle();
        }
      }
    },
    { threshold: 0.25 }
  );
  observer.observe(hero);

  if (nextBtn !== null) {
    nextBtn.addEventListener(
      "click",
      () => {
        stepNext();
        syncCycle();
      },
      { signal }
    );
  }
  if (grab !== null) {
    grab.addEventListener(
      "pointerdown",
      (e) => {
        if (
          e.target instanceof Element &&
          e.target.closest("button, a") !== null
        ) {
          return;
        }
        // Give the visitor a fresh cycle window after dragging or tapping the hero sculpture.
        if (canCycle()) {
          syncCycle();
        }
      },
      { signal }
    );
  }
  document.addEventListener(
    "visibilitychange",
    () => {
      syncCycle();
    },
    { signal }
  );

  signal.addEventListener("abort", () => {
    stopTimer();
    observer.disconnect();
    stage.next = null;
  });

  syncCycle();

  return {
    setDockOpen: (open: boolean): void => {
      dockOpen = open;
      syncCycle();
    },
    sync: syncCycle,
  };
};

export const createSculpture = (): SculptureController => {
  const root = document.documentElement;
  const reducedMotion = globalThis.matchMedia(
    "(prefers-reduced-motion: reduce)"
  );
  const lifetime = new AbortController();
  const plugins = new Map<string, PluginMeta>();
  const stage: SculptureStageState = {
    autoShowcase: false,
    bpm: 120,
    form: null,
    frozen: reducedMotion.matches,
    hit: 0,
    hue: 43,
    macros: { chaos: 0.15, formant: 0.6, open: 0.8, slice: 0.5 },
    next: null,
    pluginId: null,
    seed: 0,
    wake: () => {
      // Replaced with the live stage wake callback once the renderer starts.
    },
  };
  let api: StageApi | null = null;
  let starting: Promise<StageApi | null> | null = null;
  let page: AbortController | null = null;
  let status = "3D: loading…";
  let paused = false;
  let halted = false;
  const listeners = new Set<() => void>();

  reducedMotion.addEventListener(
    "change",
    () => {
      stage.frozen = reducedMotion.matches;
      for (const fn of listeners) {
        fn();
      }
      stage.wake();
    },
    { signal: lifetime.signal }
  );

  const setStatus = (text: string): void => {
    status = text;
    const label = queryEl("[data-backend]");
    if (label !== null) {
      label.textContent = text;
    }
  };

  const readPlugins = (): void => {
    for (const el of queryEls("[data-plugin][data-form]")) {
      const { plugin: id, form, href, hue, bpm, kind } = el.dataset;
      if (id !== undefined && form !== undefined) {
        const name = queryEl("h1, .card__name", el)?.textContent ?? id;
        plugins.set(id, {
          bpm: Number(bpm),
          form,
          href: href ?? `/plugins/${id}`,
          hue: Number(hue),
          id,
          kind: kind ?? "",
          name,
        });
      }
    }
  };

  // Writes the stage's plug-in into this page's markup: its colour, the active card, the hero
  // caption, the catalogue window's label and the console. A new page arrives with the server's
  // defaults, so bind() repaints even when the plug-in hasn't changed.
  const paint = (): void => {
    if (stage.pluginId === null) {
      return;
    }
    const p = plugins.get(stage.pluginId);
    if (p === undefined) {
      return;
    }
    root.style.setProperty("--stage-hue", String(p.hue));
    for (const card of queryEls(".card[data-plugin]")) {
      card.toggleAttribute("data-active", card.dataset.plugin === p.id);
    }
    const name = queryEl("[data-window-name]");
    if (name !== null) {
      name.textContent = p.name;
    }
    const kind = queryEl("[data-window-kind]");
    if (kind !== null) {
      kind.textContent = p.kind.toLowerCase();
    }
    for (const hint of queryEls("[data-grab-hint]")) {
      hint.textContent = gestureHint(p.form);
    }
    globalThis.dispatchEvent(
      new CustomEvent(HERO_PLUGIN_EVENT, {
        detail: { href: p.href, kind: p.kind, name: p.name },
      })
    );
    for (const fn of listeners) {
      fn();
    }
  };

  // Switches the stage to a plug-in. Returns whether it changed.
  const show = (id: string | undefined): boolean => {
    if (id === undefined) {
      return false;
    }
    const p = plugins.get(id);
    if (p === undefined || stage.pluginId === id) {
      return false;
    }
    Object.assign(stage, {
      bpm: p.bpm,
      form: p.form,
      hue: p.hue,
      pluginId: id,
      seed: seedOf(id),
    });
    paint();
    stage.wake();
    return true;
  };

  const initStage = async (force: boolean): Promise<StageApi | null> => {
    if (!force) {
      const skipReason = evaluateStagePolicy(readStagePolicyEnv());
      if (skipReason !== null) {
        paused = true;
        root.dataset.stage = "fallback";
        setStatus(skipReasonStatus(skipReason));
        queryEl("[data-enable-scene]")?.removeAttribute("hidden");
        return null;
      }
    }
    try {
      const { hasHardwareGraphics, startStage } = await loadStage3d();
      if (lifetime.signal.aborted) {
        return null;
      }
      const hardware =
        force || (await hasHardwareGraphics().catch(() => false));
      if (lifetime.signal.aborted) {
        return null;
      }
      if (!hardware) {
        paused = true;
        root.dataset.stage = "fallback";
        setStatus("3D paused · software graphics");
        queryEl("[data-enable-scene]")?.removeAttribute("hidden");
        return null;
      }
      paused = false;
      api = await startStage({
        reducedMotion,
        root,
        signal: lifetime.signal,
        stage,
      });
      if (api === null) {
        return null;
      }
      setStatus(`3D: ${api.backend}`);
      api.onLost = () => {
        // The renderer can't draw again: drop it, so a later page keeps the fallback instead of
        // handing its shots to a dead device.
        const lost = api;
        api = null;
        halted = true;
        setStatus("3D paused · context lost");
        queueMicrotask(() => {
          lost?.dispose();
        });
      };
      return api;
    } catch (error) {
      if (lifetime.signal.aborted) {
        return null;
      }
      halted = true;
      root.dataset.stage = "fallback";
      setStatus("3D unavailable");
      console.warn("[stage]", error);
      return null;
    }
  };

  // Start the renderer the first time a page has shots; it then stays for the visit. A start that
  // failed, or a renderer whose GPU was lost, isn't retried on the next page: the fallback stays.
  const ensureStage = async (force = false): Promise<StageApi | null> => {
    if (starting !== null) {
      return await starting;
    }
    if (api !== null || (halted && !force)) {
      return api;
    }
    const pending = initStage(force);
    starting = pending;
    try {
      return await pending;
    } finally {
      starting = null;
    }
  };

  const attachStage = async (
    force: boolean,
    shots: readonly HTMLElement[],
    signal: AbortSignal
  ): Promise<void> => {
    const stageApi = await ensureStage(force);
    attach(stageApi, shots, signal);
  };

  const bindCards = (signal: AbortSignal): void => {
    const cards = queryEls(".card[data-plugin]");
    const cardState: { centreId: string | null; hoverId: string | null } = {
      centreId: null,
      hoverId: null,
    };
    for (const card of cards) {
      const id = card.dataset.plugin;
      if (id !== undefined) {
        card.addEventListener(
          "pointerenter",
          () => {
            cardState.hoverId = id;
            show(id);
          },
          { signal }
        );
        card.addEventListener(
          "pointerleave",
          () => {
            cardState.hoverId = null;
            if (cardState.centreId !== null) {
              show(cardState.centreId);
            }
          },
          { signal }
        );
        card.addEventListener(
          "focusin",
          () => {
            show(id);
          },
          { signal }
        );
      }
    }
    if (cards.length === 0) {
      return;
    }
    const centre = new IntersectionObserver(
      (entries) => {
        for (const entry of entries) {
          if (entry.isIntersecting && entry.target instanceof HTMLElement) {
            const nextId = entry.target.dataset.plugin;
            if (nextId !== undefined) {
              cardState.centreId = nextId;
              if (cardState.hoverId === null) {
                show(cardState.centreId);
              }
            }
          }
        }
      },
      { rootMargin: "-48% 0px -48% 0px" }
    );
    for (const card of cards) {
      centre.observe(card);
    }
    signal.addEventListener("abort", () => {
      centre.disconnect();
    });
  };

  // Called once on load and again after every client-side navigation.
  const bind = (): void => {
    page?.abort();
    page = new AbortController();
    const { signal } = page;
    readPlugins();
    const hero = queryEl(".hero");
    const pinned = queryEl("[data-stage-plugin]")?.dataset.plugin;
    const cardIds = queryEls(".card[data-plugin]")
      .map((card) => card.dataset.plugin)
      .filter((id): id is string => id !== undefined && plugins.has(id));
    const current = stage.pluginId;
    const fallback =
      hero === null
        ? (cardIds[0] ?? buildReel(plugins)[0])
        : buildReel(plugins)[0];
    const keep =
      current !== null &&
      plugins.has(current) &&
      (cardIds.length === 0 || cardIds.includes(current))
        ? current
        : fallback;
    if (!show(pinned ?? keep)) {
      paint();
    }

    const shots = queryEls("[data-shot]");
    const dock = queryEl(".hero__dock");
    const shell = queryEl("[data-dock-shell]");
    const toggleEl = queryEl("[data-dock-toggle]");
    const toggle = toggleEl instanceof HTMLButtonElement ? toggleEl : null;

    stage.autoShowcase = false;
    const cycler =
      hero !== null && pinned === undefined
        ? createHeroCycler({
            formOf: (id) => plugins.get(id)?.form ?? null,
            grab: queryEl(".hero__grab", hero),
            hero,
            reducedMotion,
            reel: buildReel(plugins),
            show,
            signal,
            stage,
          })
        : null;

    if (cycler !== null) {
      const onStateChange = (): void => {
        cycler.sync();
      };
      listeners.add(onStateChange);
      signal.addEventListener("abort", () => {
        listeners.delete(onStateChange);
      });
    }

    if (dock !== null) {
      const unmount = mountDockControls({
        dock,
        listeners,
        onOpenChange: (open) => {
          cycler?.setDockOpen(open);
        },
        shell,
        show,
        signal,
        stage,
        toggle,
      });
      signal.addEventListener("abort", unmount);
    }
    bindCards(signal);
    setStatus(status);

    const enable = queryEl("[data-enable-scene]");
    if (enable !== null) {
      enable.hidden = !paused;
      enable.addEventListener(
        "click",
        () => {
          enable.hidden = true;
          attachStage(true, shots, signal).catch(logStageError);
        },
        { once: true, signal }
      );
    }

    if (shots.length === 0) {
      api?.setShots([]);
      return;
    }
    signal.addEventListener("abort", startHoberman(reducedMotion, signal));
    attachStage(false, shots, signal).catch(logStageError);
  };

  return {
    bind,
    dispose: () => {
      page?.abort();
      lifetime.abort();
      api?.dispose();
      api = null;
      root.style.removeProperty("--stage-hue");
    },
  };
};
