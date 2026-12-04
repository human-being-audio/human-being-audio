// The site-wide sculpture. One 3D stage lives in the root layout for the whole visit; each page
// binds to it by markup alone:
//   [data-shot]           where the sculpture stands while that part of the page is in view
//                         (data-zoom, data-az, data-elv tune the camera), in document order
//   [data-grab]           a surface that twists the sculpture when dragged and hits it when tapped
//   [data-plugin]         a plug-in (data-form, data-hue, data-bpm, data-kind); cards in the
//                         catalogue show theirs when hovered, focused or scrolled to the centre
//   [data-stage-plugin]   the plug-in a page pins (its product page)
//   .hero__dock           the hero's console: picker, vowel pad, macros, Hit and Freeze
// The catalogue and every download stay server-rendered; none of this is needed to use the site.
import { mountDockControls } from "./sculpture/dockControls";
import { startHoberman } from "./sculpture/hoberman";
import { hasHardwareGraphics, startStage } from "./sculpture/stage3d";

const $ = (selector, root = document) => root.querySelector(selector);
const $$ = (selector, root = document) => [...root.querySelectorAll(selector)];
const seedOf = (id) =>
  [...id].reduce((h, c) => Math.imul(h ^ c.charCodeAt(0), 16777619) >>> 0, 2166136261) / 2 ** 32;

export function createSculpture() {
  const root = document.documentElement;
  const reducedMotion = matchMedia("(prefers-reduced-motion: reduce)");
  const lifetime = new AbortController();
  const plugins = new Map();
  const stage = {
    form: null,
    pluginId: null,
    hue: 43,
    bpm: 120,
    seed: 0,
    macros: { slice: 0.5, formant: 0.6, open: 0.8, chaos: 0.15 },
    frozen: reducedMotion.matches,
    hit: 0,
    wake: () => {},
  };
  let api = null;
  let starting = null;
  let page = null;
  let status = "3D: loading…";
  let paused = false;
  let halted = false;
  const listeners = new Set();

  reducedMotion.addEventListener(
    "change",
    () => {
      stage.frozen = reducedMotion.matches;
      for (const fn of listeners) fn();
      stage.wake();
    },
    { signal: lifetime.signal },
  );

  function setStatus(text) {
    status = text;
    const label = $("[data-backend]");
    if (label) label.textContent = text;
  }

  function readPlugins() {
    for (const el of $$("[data-plugin][data-form]")) {
      const { plugin: id, form, hue, bpm, kind } = el.dataset;
      const name = $("h1, h3", el)?.textContent ?? id;
      plugins.set(id, { id, name, form, hue: Number(hue), bpm: Number(bpm), kind });
    }
  }

  // Switches the stage to a plug-in. Returns whether it changed.
  function show(id) {
    const p = plugins.get(id);
    if (!p || stage.pluginId === id) return false;
    Object.assign(stage, { form: p.form, pluginId: id, hue: p.hue, bpm: p.bpm, seed: seedOf(id) });
    paint();
    stage.wake();
    return true;
  }

  // Writes the stage's plug-in into this page's markup: its colour, the active card, the catalogue
  // window's label and the console. A new page arrives with the server's defaults, so bind() repaints
  // even when the plug-in hasn't changed.
  function paint() {
    const p = plugins.get(stage.pluginId);
    if (!p) return;
    root.style.setProperty("--stage-hue", p.hue);
    for (const card of $$(".card[data-plugin]")) card.toggleAttribute("data-active", card.dataset.plugin === p.id);
    const name = $("[data-window-name]");
    if (name) name.textContent = p.name;
    const kind = $("[data-window-kind]");
    if (kind) kind.textContent = p.kind.toLowerCase();
    for (const fn of listeners) fn();
  }

  // Start the renderer the first time a page has shots; it then stays for the visit. A start that
  // failed, or a renderer whose GPU was lost, isn't retried on the next page: the fallback stays.
  function ensureStage({ force = false } = {}) {
    if (api || starting || (halted && !force)) return starting ?? Promise.resolve(api);
    starting = (async () => {
      const hardware = force || (await hasHardwareGraphics().catch(() => false));
      if (lifetime.signal.aborted) return null;
      if (!hardware) {
        paused = true;
        root.dataset.stage = "fallback";
        setStatus("3D paused · software graphics");
        $("[data-enable-scene]")?.removeAttribute("hidden");
        return null;
      }
      paused = false;
      try {
        api = await startStage({ root, stage, reducedMotion, signal: lifetime.signal });
        if (!api) return null;
        setStatus(`3D: ${api.backend}`);
        api.onLost = () => {
          // The renderer can't draw again: drop it, so a later page keeps the fallback instead of
          // handing its shots to a dead device.
          const lost = api;
          api = null;
          halted = true;
          setStatus("3D paused · context lost");
          queueMicrotask(() => lost?.dispose());
        };
        return api;
      } catch (err) {
        if (lifetime.signal.aborted) return null;
        halted = true;
        root.dataset.stage = "fallback";
        setStatus("3D unavailable");
        console.warn("[stage]", err);
        return null;
      }
    })();
    starting.finally(() => {
      starting = null;
    });
    return starting;
  }

  function bindCards(signal) {
    const cards = $$(".card[data-plugin]");
    let centreId = null;
    let hoverId = null;
    for (const card of cards) {
      const id = card.dataset.plugin;
      card.addEventListener("pointerenter", () => show((hoverId = id)), { signal });
      card.addEventListener(
        "pointerleave",
        () => {
          hoverId = null;
          if (centreId) show(centreId);
        },
        { signal },
      );
      card.addEventListener("focusin", () => show(id), { signal });
    }
    if (!cards.length) return;
    const centre = new IntersectionObserver(
      (entries) => {
        for (const e of entries) {
          if (!e.isIntersecting) continue;
          centreId = e.target.dataset.plugin;
          if (!hoverId) show(centreId);
        }
      },
      { rootMargin: "-48% 0px -48% 0px" },
    );
    cards.forEach((c) => centre.observe(c));
    signal.addEventListener("abort", () => centre.disconnect());
  }

  // Called once on load and again after every client-side navigation.
  function bind() {
    page?.abort();
    page = new AbortController();
    const { signal } = page;
    readPlugins();
    const pinned = $("[data-stage-plugin]")?.dataset.plugin;
    const keep = plugins.has(stage.pluginId) ? stage.pluginId : $("[data-plugin][data-form]")?.dataset.plugin;
    if (!show(pinned ?? keep)) paint();

    const shots = $$("[data-shot]");
    const dock = $(".hero__dock");
    if (dock) {
      const unmount = mountDockControls({ dock, stage, show, listeners, signal });
      signal.addEventListener("abort", unmount);
    }
    bindCards(signal);
    setStatus(status);

    const enable = $("[data-enable-scene]");
    if (enable) {
      enable.hidden = !paused;
      enable.addEventListener(
        "click",
        () => {
          enable.hidden = true;
          ensureStage({ force: true }).then((stageApi) => attach(stageApi, shots, signal));
        },
        { once: true, signal },
      );
    }

    if (!shots.length) {
      api?.setShots([]);
      return;
    }
    signal.addEventListener("abort", startHoberman(reducedMotion, signal));
    ensureStage().then((stageApi) => attach(stageApi, shots, signal));
  }

  // Hands this page's shots and grab zones to a running stage.
  function attach(stageApi, shots, signal) {
    if (!stageApi || signal.aborted || !shots.length) return;
    stageApi.setShots(shots);
    stageApi.bindGrab($$("[data-grab]"), signal);
  }

  return {
    bind,
    dispose() {
      page?.abort();
      lifetime.abort();
      api?.dispose();
      api = null;
      root.style.removeProperty("--stage-hue");
    },
  };
}
