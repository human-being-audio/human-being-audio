// Interactive Hero dock controls: vowel F1/F2 pad, macros, form picker, freeze/hit, and plugin card tracking.

import type { MacroName, SculptureStageState } from "./forms/index.ts";

export interface MountDockControlsOptions {
  dock: HTMLElement;
  shell: HTMLElement | null;
  toggle: HTMLButtonElement | null;
  stage: SculptureStageState;
  show: (id: string) => boolean;
  onOpenChange: (open: boolean) => void;
  listeners: Set<() => void>;
  signal: AbortSignal;
}

interface VowelSpec {
  readonly v: string;
  readonly f1: number;
  readonly f2: number;
}

interface VowelPoint extends VowelSpec {
  readonly x: number;
  readonly y: number;
  readonly el: HTMLSpanElement;
}

const VOWELS: readonly VowelSpec[] = [
  { f1: 280, f2: 2250, v: "i" },
  { f1: 450, f2: 1950, v: "e" },
  { f1: 750, f2: 1300, v: "a" },
  { f1: 450, f2: 900, v: "o" },
  { f1: 310, f2: 800, v: "u" },
];
const F2_FRONT = 2400;
const F2_BACK = 700;
const F1_CLOSE = 250;
const F1_OPEN = 800;
const LOG_LO = Math.log(80);
const LOG_HI = Math.log(5000);
const DIVS = [8, 16, 32, 64] as const;
const DIV_NAMES = ["8ths", "16ths", "32nds", "64ths"] as const;

const preventDefault = (e: Event): void => {
  e.preventDefault();
};

const padX = (x: number): number => 8 + x * 84;
const padY = (y: number): number => 9 + y * 58;
const fx = (f: number): number =>
  2 + (96 * (Math.log(f) - LOG_LO)) / (LOG_HI - LOG_LO);

const heightWord = (y: number): string => {
  if (y < 0.33) {
    return "close";
  }
  return y < 0.66 ? "mid" : "open";
};

const backWord = (x: number): string => {
  if (x < 0.33) {
    return "front";
  }
  return x < 0.66 ? "central" : "back";
};

const noiseRand = (i: number): number => {
  const v = Math.sin(i * 12.9898) * 43_758.5453;
  return v - Math.floor(v);
};

const isMacroName = (value: string | undefined): value is MacroName =>
  value === "slice" ||
  value === "formant" ||
  value === "open" ||
  value === "chaos";

const envelope = (
  f1: number,
  f2: number,
  f3: number
): { line: string; fill: string; comb: string } => {
  const peaks: readonly (readonly [number, number, number])[] = [
    [f1, 1, 0.12],
    [f2, 0.78, 0.1],
    [f3, 0.5, 0.08],
  ];
  const amp = (f: number): number =>
    Math.min(
      1,
      0.05 +
        peaks.reduce(
          (acc, [freq, gain, sigma]) =>
            acc +
            gain *
              Math.exp(
                -((Math.log(f) - Math.log(freq)) ** 2) / (2 * sigma * sigma)
              ),
          0
        )
    );
  const pts = Array.from({ length: 81 }, (_, i) => {
    const f = Math.exp(LOG_LO + ((LOG_HI - LOG_LO) * i) / 80);
    return `${fx(f).toFixed(2)} ${(99 - amp(f) * 25).toFixed(2)}`;
  });
  let comb = "";
  for (let h = 110; h < 5000; h += 110) {
    comb += `M${fx(h).toFixed(2)} 99V${(99 - amp(h) * 22).toFixed(2)}`;
  }
  return {
    comb,
    fill: `M2 99L${pts.join("L")}L98 99Z`,
    line: `M${pts.join("L")}`,
  };
};

const buildChaosPath = (v: number): string => {
  let d = "M0 8";
  for (let i = 1; i <= 60; i += 1) {
    const y =
      8 + Math.sin(i * 0.55) * 3.2 * (1 - v) + (noiseRand(i) - 0.5) * 14 * v;
    d += `L${i * 2} ${y.toFixed(2)}`;
  }
  return d;
};

const setupVowelPoints = (
  pad: HTMLElement,
  dock: HTMLElement
): VowelPoint[] => {
  for (const existing of pad.querySelectorAll(".vowel__v")) {
    existing.remove();
  }
  const puck = pad.querySelector(".vowel__puck");
  const vowels: VowelPoint[] = VOWELS.map((spec) => {
    const x = (F2_FRONT - spec.f2) / (F2_FRONT - F2_BACK);
    const y = (spec.f1 - F1_CLOSE) / (F1_OPEN - F1_CLOSE);
    const el = document.createElement("span");
    el.className = "vowel__v";
    el.textContent = spec.v;
    el.style.cssText = `--vx:${x.toFixed(3)};--vy:${y.toFixed(3)}`;
    puck?.before(el);
    return { ...spec, el, x, y };
  });
  dock
    .querySelector("[data-arc]")
    ?.setAttribute(
      "points",
      vowels
        .map((v) => `${padX(v.x).toFixed(1)},${padY(v.y).toFixed(1)}`)
        .join(" ")
    );
  return vowels;
};

const setOutputValue = (
  dock: HTMLElement,
  selector: string,
  value: string
): void => {
  const el = dock.querySelector(selector);
  if (el instanceof HTMLOutputElement) {
    el.value = value;
  }
};

const paintVowelState = (
  dock: HTMLElement,
  pad: HTMLElement,
  vowels: readonly VowelPoint[],
  x: number,
  y: number
): void => {
  pad.style.setProperty("--x", String(x));
  pad.style.setProperty("--y", String(y));
  let [best] = vowels;
  let bestW = 0;
  for (const vowel of vowels) {
    const dx = (x - vowel.x) * 1.6;
    const dy = y - vowel.y;
    const w = Math.exp(-(dx * dx + dy * dy) / 0.07);
    vowel.el.style.setProperty("--w", w.toFixed(3));
    if (w > bestW) {
      bestW = w;
      best = vowel;
    }
  }
  const f2 = F2_FRONT - x * (F2_FRONT - F2_BACK);
  const f1 = F1_CLOSE + y * (F1_OPEN - F1_CLOSE);
  const f3 = 2500 + (f2 - 1500) * 0.3;
  const env = envelope(f1, f2, f3);
  dock.querySelector("[data-env-line]")?.setAttribute("d", env.line);
  dock.querySelector("[data-env-fill]")?.setAttribute("d", env.fill);
  dock.querySelector("[data-comb]")?.setAttribute("d", env.comb);
  setOutputValue(
    dock,
    '[data-readout="vowel"]',
    `${bestW > 0.55 ? "" : "≈ "}/${best.v}/`
  );
  const hzEl = dock.querySelector('[data-readout="hz"]');
  if (hzEl !== null) {
    hzEl.textContent = `F1 ${Math.round(f1)} · F2 ${Math.round(f2)} Hz`;
  }
  dock
    .querySelector("#m-formant")
    ?.setAttribute(
      "aria-valuetext",
      `${backWord(x)}, F2 ${Math.round(f2)} hertz, nearest vowel ${best.v}`
    );
  dock
    .querySelector("#m-open")
    ?.setAttribute(
      "aria-valuetext",
      `${heightWord(y)}, F1 ${Math.round(f1)} hertz, nearest vowel ${best.v}`
    );
};

const revealExpandedDock = (
  shell: HTMLElement,
  isStillOpen: () => boolean,
  signal: AbortSignal
): void => {
  const reduced = globalThis.matchMedia(
    "(prefers-reduced-motion: reduce)"
  ).matches;
  const scrollIfNeeded = (): void => {
    if (!isStillOpen()) {
      return;
    }
    const rect = shell.getBoundingClientRect();
    const noteHeight =
      document.querySelector(".ai-note")?.getBoundingClientRect().height ?? 0;
    const available = globalThis.innerHeight - noteHeight;
    // Only auto-scroll when the console sits near/below the fold AND fits alongside the sculpture;
    // on phones the console already opens directly under the sculpture.
    if (
      rect.bottom > available &&
      rect.height < available * 0.65 &&
      rect.top > available * 0.55
    ) {
      shell.scrollIntoView({
        behavior: reduced ? "instant" : "smooth",
        block: "nearest",
      });
    }
  };
  if (reduced) {
    scrollIfNeeded();
    return;
  }
  const onEnd = (e: TransitionEvent): void => {
    if (e.target === shell && e.propertyName === "grid-template-rows") {
      shell.removeEventListener("transitionend", onEnd);
      scrollIfNeeded();
    }
  };
  shell.addEventListener("transitionend", onEnd, { signal });
};

// The hero's console. `show(id)` switches the stage to a plug-in; `listeners` are told whenever the
// stage changes underneath the console (a catalogue card, reduced motion), so it stays in sync.
export const mountDockControls = ({
  dock,
  shell,
  toggle,
  stage,
  show,
  onOpenChange,
  listeners,
  signal,
}: MountDockControlsOptions): (() => void) => {
  const padEl = dock.querySelector("[data-vowel-pad]");
  const formPicker = dock.querySelector("#form-picker");
  const cleanups: (() => void)[] = [];

  let isOpen = false;
  const setOpen = (next: boolean): void => {
    isOpen = next;
    if (shell !== null) {
      shell.dataset.open = String(next);
      shell.inert = !next;
    }
    if (toggle !== null) {
      toggle.setAttribute("aria-expanded", String(next));
      const label = toggle.querySelector("[data-dock-toggle-label]");
      if (label !== null) {
        label.textContent = next ? "Hide controls" : "Play with sculpture";
      }
    }
    onOpenChange(next);
  };
  setOpen(false);

  if (toggle !== null) {
    toggle.addEventListener(
      "click",
      () => {
        const opening = !isOpen;
        setOpen(opening);
        if (opening && shell !== null) {
          revealExpandedDock(shell, () => isOpen, signal);
        }
      },
      { signal }
    );
  }
  const closeBtn = dock.querySelector("[data-dock-close]");
  if (closeBtn instanceof HTMLButtonElement) {
    closeBtn.addEventListener(
      "click",
      () => {
        setOpen(false);
        toggle?.focus();
      },
      { signal }
    );
  }
  dock.addEventListener(
    "keydown",
    (e) => {
      if (e.key === "Escape" && isOpen) {
        setOpen(false);
        toggle?.focus();
      }
    },
    { signal }
  );

  if (formPicker !== null) {
    formPicker.addEventListener(
      "change",
      (e) => {
        if (e.target instanceof HTMLInputElement) {
          show(e.target.value);
        }
      },
      { signal }
    );
  }

  const vowels =
    padEl instanceof HTMLElement ? setupVowelPoints(padEl, dock) : [];
  cleanups.push(() => {
    for (const vowel of vowels) {
      vowel.el.remove();
    }
  });

  const updateVowel = (): void => {
    if (!(padEl instanceof HTMLElement) || vowels.length === 0) {
      return;
    }
    paintVowelState(
      dock,
      padEl,
      vowels,
      stage.macros.formant,
      stage.macros.open
    );
  };

  const setMacro = (name: MacroName, v: number): void => {
    stage.macros[name] = v;
    const input = dock.querySelector(`[data-macro="${name}"]`);
    if (name === "formant" || name === "open") {
      updateVowel();
    }
    if (name === "slice") {
      const i = Math.min(3, Math.floor(v * 4));
      dock.style.setProperty("--div", String(DIVS[i]));
      setOutputValue(dock, '[data-readout="slice"]', DIV_NAMES[i]);
      input?.setAttribute("aria-valuetext", DIV_NAMES[i]);
    }
    if (name === "chaos") {
      dock.style.setProperty("--chaos", v.toFixed(3));
      dock.querySelector("[data-noise]")?.setAttribute("d", buildChaosPath(v));
      setOutputValue(dock, '[data-readout="chaos"]', `${Math.round(v * 100)}%`);
      input?.setAttribute("aria-valuetext", `${Math.round(v * 100)} percent`);
    }
    stage.wake();
  };

  for (const el of dock.querySelectorAll("[data-macro]")) {
    if (el instanceof HTMLInputElement && isMacroName(el.dataset.macro)) {
      const macroName = el.dataset.macro;
      el.addEventListener(
        "input",
        () => {
          setMacro(macroName, el.valueAsNumber / 100);
        },
        { signal }
      );
      setMacro(macroName, el.valueAsNumber / 100);
    }
  }

  if (padEl instanceof HTMLElement) {
    const formantInput = dock.querySelector("#m-formant");
    const openInput = dock.querySelector("#m-open");
    padEl.addEventListener("mousedown", preventDefault, { signal });
    padEl.addEventListener("dragstart", preventDefault, { signal });
    padEl.addEventListener("selectstart", preventDefault, { signal });
    padEl.addEventListener(
      "pointerdown",
      (e) => {
        e.preventDefault();
        globalThis.getSelection()?.removeAllRanges();
        padEl.setPointerCapture(e.pointerId);
        const move = (ev: PointerEvent): void => {
          const r = padEl.getBoundingClientRect();
          const x = Math.min(
            1,
            Math.max(0, (((ev.clientX - r.left) / r.width) * 100 - 8) / 84)
          );
          const y = Math.min(
            1,
            Math.max(0, (((ev.clientY - r.top) / r.height) * 100 - 9) / 58)
          );
          if (formantInput instanceof HTMLInputElement) {
            formantInput.value = String(Math.round(x * 100));
          }
          if (openInput instanceof HTMLInputElement) {
            openInput.value = String(Math.round(y * 100));
          }
          stage.macros.formant = x;
          setMacro("open", y);
        };
        move(e);
        const stop = (): void => {
          padEl.removeEventListener("pointermove", move);
          padEl.removeEventListener("pointerup", stop);
          padEl.removeEventListener("pointercancel", stop);
          document.removeEventListener("selectstart", preventDefault);
        };
        document.addEventListener("selectstart", preventDefault, { signal });
        padEl.addEventListener("pointermove", move, { signal });
        padEl.addEventListener("pointerup", stop, { signal });
        padEl.addEventListener("pointercancel", stop, { signal });
      },
      { signal }
    );
  }

  const freezeBtn = dock.querySelector("[data-freeze]");
  const syncFreeze = (): void => {
    freezeBtn?.setAttribute("aria-pressed", String(stage.frozen));
  };

  const sync = (): void => {
    dock.style.setProperty("--hue", String(stage.hue));
    if (stage.pluginId !== null) {
      const radio = dock.querySelector(
        `input[name="sculpture"][value="${stage.pluginId}"]`
      );
      if (radio instanceof HTMLInputElement) {
        radio.checked = true;
      }
    }
    syncFreeze();
  };
  listeners.add(sync);
  cleanups.push(() => {
    listeners.delete(sync);
  });

  dock.querySelector("[data-hit]")?.addEventListener(
    "click",
    () => {
      stage.hit = 1;
      stage.wake();
    },
    { signal }
  );
  freezeBtn?.addEventListener(
    "click",
    () => {
      stage.frozen = !stage.frozen;
      syncFreeze();
      stage.wake();
    },
    { signal }
  );
  syncFreeze();
  sync();

  return () => {
    for (const fn of cleanups) {
      fn();
    }
  };
};
