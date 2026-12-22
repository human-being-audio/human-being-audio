// The site-wide Three.js stage: WebGPU (WebGL 2 with ?webgl or where WebGPU is missing), MRT
// emissive bloom, and a camera that stands the sculpture on whichever [data-shot] element of the
// page is in view, the way drei's <View> tracks DOM elements. One full-viewport canvas lives for
// the whole visit; pages only change the shots it follows.

import type { bloom as BloomFn } from "three/addons/tsl/display/BloomNode.js";
import type {
  GPUTimer,
  Group,
  Node,
  PerspectiveCamera,
  Scene,
  UniformNode,
  WebGPURenderer,
} from "three/webgpu";

import { oklchToLinearSrgb } from "../../lib/color.ts";
import { FORM_BUILDERS } from "./forms/index.ts";
import type {
  FormBuilder,
  FormUpdate,
  MacroName,
  SculptureStageState,
  StageHand,
  StageHelpers,
  StageUniforms,
  ThreeTslModule,
  ThreeWebGpuModule,
} from "./forms/index.ts";
import { playsOwnGesture } from "./gestures.ts";
import { createSkins, createStageHelpers } from "./materials.ts";
import type { SkinName, Skins } from "./materials.ts";
import { createSolids } from "./solids.ts";
import type { Solids } from "./solids.ts";
import { createStudio, FLOOR_REACH, FLOOR_Y } from "./studio.ts";

export interface StageApi {
  readonly backend: "WebGL 2" | "WebGPU";
  setShots: (elements: readonly HTMLElement[]) => void;
  bindGrab: (zones: readonly HTMLElement[], zoneSignal: AbortSignal) => void;
  dispose: () => void;
  onLost: (() => void) | null;
}

export interface StartStageOptions {
  root: HTMLElement;
  stage: SculptureStageState;
  reducedMotion: MediaQueryList;
  signal: AbortSignal;
}

interface FormEntry {
  readonly group: Group;
  readonly skins: Skins;
  readonly solid: UniformNode<"float">;
  readonly wire: UniformNode<"float">;
  readonly accent: UniformNode<"color">;
  readonly update: FormUpdate | undefined;
  readonly busy: (() => boolean) | undefined;
  readonly size: FormSize;
  s: number;
  w: number;
}

// How much a form is scaled up (fit) and how far it then reaches from the stage's centre, with
// room for what its shaders add (world units): the canvas is fitted to the reach.
interface FormSize {
  readonly fit: number;
  readonly reach: number;
}

// The canvas's size and where it sits relative to the sculpture's centre on screen (CSS px), and
// whether it fills the viewport on an axis, where it then stays put.
interface CanvasBox {
  left: number;
  top: number;
  width: number;
  height: number;
  pinX: boolean;
  pinY: boolean;
}

interface ShotRecord {
  readonly el: HTMLElement;
  readonly trigger: Element;
  readonly zoom: number;
  readonly az: number;
  readonly elv: number;
}

interface ShotTarget {
  dist: number;
  az: number;
  elv: number;
  x: number;
  y: number;
  size: number;
}

interface DragSpring {
  // A pointer is holding the sculpture: it draws every display frame, under the hand.
  held: boolean;
  twist: number;
  tv: number;
  squash: number;
  sv: number;
  tTarget: number;
  sTarget: number;
}

// The hand as the stage keeps it: what the forms read, and the pointer on screen it comes from.
type HandState = { -readonly [K in keyof StageHand]: StageHand[K] } & {
  clientX: number;
  clientY: number;
  startX: number;
  startY: number;
  downAt: number;
  // A new press: the point jumps to it instead of moving there.
  fresh: boolean;
};

const SOFTWARE_GPU_RE = /swiftshader|llvmpipe|software/iu;
// The camera frames a sphere this wide (world units) to the shot's size, and every form is scaled
// up to fill it (FIT_RADIUS) by at most MAX_GROW, so a small form stands as tall as a large one.
const SCULPT = 2.95;
const FIT_RADIUS = 1.55;
const MAX_GROW = 1.3;
const MAX_PIXEL_RATIO = 2;
const MACRO_KEYS: readonly MacroName[] = ["slice", "formant", "open", "chaos"];
// A form's vertices miss what its shaders and macros add (ripples, Open spreading it).
const REACH_MARGIN = 1.15;
// Vertices sampled per geometry when measuring a form.
const MEASURE_SAMPLES = 2048;
// A form printed in this far stands: it wears its own material again.
const SOLID = 0.995;
// A press let go within this far (CSS px) and this soon (ms) is a tap.
const TAP_SLOP = 6;
const TAP_MS = 400;
// How fast the hand's velocity follows the pointer (1/s): smooth enough to read a flick, quick
// enough that a hand that stops before letting go flicks nothing.
const HAND_VELOCITY_RATE = 14;
// The canvas covers only what shows of the sculpture, with room for its bloom to fade, and its size
// moves in steps of CANVAS_STEP CSS pixels: the render targets are rebuilt when a shot changes
// size, never while the page scrolls, which only moves the canvas.
const GLOW_ROOM = 0.2;
const GLOW_FEATHER = 24;
const CANVAS_STEP = 64;
// Ambient motion draws at most every AMBIENT_FRAME_MS: every frame at 60 Hz, every other frame on
// a 120 Hz or faster display. A held sculpture draws every display frame.
const AMBIENT_FRAME_MS = 10;
// The most frames ?bench keeps the times of.
const BENCH_FRAMES = 8192;

export const hasHardwareGraphics = async (): Promise<boolean> => {
  try {
    const adapter =
      "gpu" in navigator ? await navigator.gpu.requestAdapter() : null;
    if (adapter !== null) {
      const { info } = adapter;
      return !SOFTWARE_GPU_RE.test(
        [info.architecture, info.description, info.device].join(" ")
      );
    }
  } catch {
    // Fall through to the WebGL 2 probe
  }
  const probe = document
    .createElement("canvas")
    .getContext("webgl2", { failIfMajorPerformanceCaveat: true });
  if (probe === null) {
    return false;
  }
  const debug = probe.getExtension("WEBGL_debug_renderer_info");
  const rawName: unknown =
    debug === null ? "" : probe.getParameter(debug.UNMASKED_RENDERER_WEBGL);
  const name = typeof rawName === "string" ? rawName : "";
  probe.getExtension("WEBGL_lose_context")?.loseContext();
  return !SOFTWARE_GPU_RE.test(name);
};

// A canvas side for a needed size: whole steps with this much room to spare, at most the viewport.
const stepTo = (need: number, viewport: number, headroom: number): number =>
  Math.min(viewport, Math.ceil((need + headroom) / CANVAS_STEP) * CANVAS_STEP);

const damp = (cur: number, to: number, rate: number, dt: number): number =>
  cur + (to - cur) * (1 - Math.exp(-rate * dt));

const parseNonZero = (raw: string | undefined, fallback: number): number => {
  const parsed = Number(raw);
  return Number.isFinite(parsed) && parsed !== 0 ? parsed : fallback;
};

const parseElv = (raw: string | undefined): number =>
  raw === undefined ? 0.14 : Number(raw);

const logStageError = (reason: unknown): void => {
  console.warn("[stage]", reason);
};

const createUniforms = (
  TSL: ThreeTslModule,
  stage: SculptureStageState
): StageUniforms => ({
  bars: TSL.uniform(0),
  chaos: TSL.uniform(stage.macros.chaos),
  formant: TSL.uniform(stage.macros.formant),
  hit: TSL.uniform(0),
  open: TSL.uniform(stage.macros.open),
  seed: TSL.uniform(stage.seed),
  slice: TSL.uniform(stage.macros.slice),
  squash: TSL.uniform(0),
  swell: TSL.uniform(0),
  time: TSL.uniform(0),
  twist: TSL.uniform(0),
});

// A form's size from its vertices at full scale: how far its solid meshes reach from the stage's
// centre decides how much it is scaled up; how far everything reaches (rays too)
// decides the canvas.
const measureForm = (THREE: ThreeWebGpuModule, group: Group): FormSize => {
  const scale = group.scale.x;
  const { y } = group.position;
  group.scale.setScalar(1);
  group.position.y = 0;
  group.updateMatrixWorld(true);
  const point = new THREE.Vector3();
  const matrix = new THREE.Matrix4();
  let body = 0;
  let all = 0;
  group.traverse((obj) => {
    if (!(obj instanceof THREE.Mesh || obj instanceof THREE.Line)) {
      return;
    }
    const geometry: unknown = obj.geometry;
    if (!(geometry instanceof THREE.BufferGeometry)) {
      return;
    }
    const material: unknown = obj.material;
    const solid = !(material instanceof THREE.Material && material.transparent);
    // A geometry its shader shapes says how far it gets (solids.strand).
    if (geometry.boundingSphere !== null) {
      const { center, radius } = geometry.boundingSphere;
      const reach = center.length() + radius;
      all = Math.max(all, reach);
      body = solid ? Math.max(body, reach) : body;
      return;
    }
    const position: unknown = geometry.getAttribute("position");
    if (!(position instanceof THREE.BufferAttribute)) {
      return;
    }
    const stride = Math.max(1, Math.floor(position.count / MEASURE_SAMPLES));
    const count = obj instanceof THREE.InstancedMesh ? obj.count : 1;
    let reach = 0;
    for (let i = 0; i < count; i += 1) {
      if (obj instanceof THREE.InstancedMesh) {
        obj.getMatrixAt(i, matrix);
        matrix.premultiply(obj.matrixWorld);
      } else {
        matrix.copy(obj.matrixWorld);
      }
      for (let k = 0; k < position.count; k += stride) {
        point.fromBufferAttribute(position, k).applyMatrix4(matrix);
        reach = Math.max(reach, point.length());
      }
    }
    all = Math.max(all, reach);
    if (solid) {
      body = Math.max(body, reach);
    }
  });
  group.scale.setScalar(scale);
  group.position.y = y;
  group.updateMatrixWorld(true);
  const fit = THREE.MathUtils.clamp(
    FIT_RADIUS / (body || FIT_RADIUS),
    1,
    MAX_GROW
  );
  return { fit, reach: all * fit * REACH_MARGIN };
};

interface FormWorkshop {
  readonly THREE: ThreeWebGpuModule;
  readonly TSL: ThreeTslModule;
  readonly U: StageUniforms;
  readonly stage: SculptureStageState;
  readonly hand: StageHand;
  readonly helpers: StageHelpers;
  readonly solids: Solids;
  readonly openness: Node<"float">;
}

const buildForm = (
  { THREE, TSL, U, stage, hand, helpers, solids, openness }: FormWorkshop,
  id: string,
  build: FormBuilder
): FormEntry => {
  const solid = TSL.uniform(0);
  const wire = TSL.uniform(0);
  const accent = TSL.uniform(new THREE.Color());
  const group = new THREE.Group();
  const built = build({
    THREE,
    TSL,
    U,
    accent,
    group,
    hand,
    helpers,
    id,
    solids,
    stage,
  });
  const size = measureForm(THREE, group);
  group.visible = false;
  return {
    accent,
    busy: typeof built === "object" ? built.busy : undefined,
    group,
    s: 0,
    size,
    skins: createSkins(THREE, TSL, group, { accent, openness, solid, wire }),
    solid,
    update: typeof built === "function" ? built : built?.update,
    w: 0,
    wire,
  };
};

const createPostPipeline = (
  THREE: ThreeWebGpuModule,
  TSL: ThreeTslModule,
  bloom: typeof BloomFn,
  renderer: WebGPURenderer,
  scene: Scene,
  camera: PerspectiveCamera
) => {
  const {
    Fn,
    vec4,
    max,
    min,
    clamp,
    smoothstep,
    pass,
    mrt,
    output,
    emissive,
    screenCoordinate,
    screenSize,
    screenDPR,
  } = TSL;
  const scenePass = pass(scene, camera);
  const mrtNode = mrt({ emissive: vec4(emissive, output.a), output });
  mrtNode.setBlendMode("emissive", new THREE.BlendMode(THREE.NormalBlending));
  scenePass.setMRT(mrtNode);
  scenePass.getTexture("emissive").type = THREE.UnsignedByteType;
  // Only the resolved colours are read after the pass, and nothing in the scene copies the
  // framebuffer mid-pass, so the 4x samples and depth never leave the GPU's tile memory
  // (transient attachments): most of a full-resolution frame's memory traffic.
  scenePass.renderTarget.storeMultisampledColorBuffer = false;
  scenePass.renderTarget.storeMultisampledDepthBuffer = false;
  scenePass.renderTarget.resolveDepthBuffer = false;
  const colorTex = scenePass.getTextureNode("output");
  const glow = bloom(scenePass.getTextureNode("emissive"), 0.8, 0.5, 0);
  const pipeline = new THREE.RenderPipeline(renderer);
  pipeline.outputNode = Fn(() => {
    // The canvas ends a little past the sculpture (fitCanvas): the glow fades out before its edge.
    const edge = min(screenCoordinate.xy, screenSize.sub(screenCoordinate.xy));
    const fade = smoothstep(
      0,
      screenDPR.mul(GLOW_FEATHER),
      min(edge.x, edge.y)
    );
    const light = glow.rgb.mul(fade);
    const a = max(colorTex.a, clamp(max(light.r, max(light.g, light.b)), 0, 1));
    return vec4(colorTex.rgb.add(light), a);
  })();
  return { glow, pipeline, scenePass };
};

const shotOf = (el: HTMLElement): ShotRecord => ({
  az: parseNonZero(el.dataset.az, 0),
  el,
  elv: parseElv(el.dataset.elv),
  trigger: el.closest("section, header, article") ?? el,
  zoom: parseNonZero(el.dataset.zoom, 1),
});

const placeShot = (shot: ShotRecord) => {
  const r = shot.el.getBoundingClientRect();
  return {
    size: Math.max(120, Math.min(r.width, r.height)),
    x: r.left + r.width / 2,
    y: r.top + r.height / 2,
  };
};

const computeShotTarget = (
  THREE: ThreeWebGpuModule,
  shots: readonly ShotRecord[],
  camera: PerspectiveCamera,
  viewportHeight: number,
  target: ShotTarget
): ShotTarget | null => {
  // A shot the layout hides at this width (display: none) has no box to stand on.
  const live = shots.filter((s) => s.el.checkVisibility());
  if (live.length === 0) {
    return null;
  }
  const mid = globalThis.innerHeight * 0.5;
  const tops = live.map((s) => s.trigger.getBoundingClientRect().top);
  let i = 0;
  for (let k = 0; k < live.length; k += 1) {
    if (tops[k] <= mid) {
      i = k;
    }
  }
  const j = Math.min(i + 1, live.length - 1);
  // Hold on shot i; hand over to the next as its section rises from the bottom of the viewport
  // to the middle.
  const t =
    i === j
      ? 0
      : THREE.MathUtils.smootherstep(
          globalThis.innerHeight - tops[j],
          0,
          globalThis.innerHeight - mid
        );
  const a = placeShot(live[i]);
  const b = t > 0 ? placeShot(live[j]) : a;
  const { lerp } = THREE.MathUtils;
  target.size = lerp(a.size, b.size, t);
  target.x = lerp(a.x, b.x, t);
  target.y = lerp(a.y, b.y, t);
  target.az = lerp(live[i].az, live[j].az, t);
  target.elv = lerp(live[i].elv, live[j].elv, t);
  const zoom = lerp(live[i].zoom, live[j].zoom, t);
  target.dist =
    ((SCULPT * viewportHeight) /
      (target.size * 2 * Math.tan(THREE.MathUtils.degToRad(camera.fov / 2)))) *
    zoom;
  return target;
};

const isInteractiveTarget = (target: EventTarget | null): boolean =>
  target instanceof Element &&
  target.closest("button, a, input, label, select, textarea") !== null;

// A grab zone moves the hand for every form. A form that plays its own gesture reads the hand
// alone; every other form is twisted and squashed by the springs and hit by a tap.
const bindGrabZones = (
  zones: readonly HTMLElement[],
  zoneSignal: AbortSignal,
  spring: DragSpring,
  hand: HandState,
  stage: SculptureStageState
): void => {
  for (const zone of zones) {
    let pressId: number | null = null;
    zone.addEventListener(
      "pointerdown",
      (e) => {
        if (isInteractiveTarget(e.target)) {
          return;
        }
        pressId = e.pointerId;
        Object.assign(hand, {
          clientX: e.clientX,
          clientY: e.clientY,
          down: true,
          downAt: performance.now(),
          form: stage.form,
          fresh: true,
          presses: hand.presses + 1,
          startX: e.clientX,
          startY: e.clientY,
          touch: e.pointerType === "touch",
        });
        spring.held = true;
        stage.wake();
      },
      { signal: zoneSignal }
    );
    zone.addEventListener(
      "pointermove",
      (e) => {
        if (pressId !== e.pointerId) {
          return;
        }
        hand.clientX = e.clientX;
        hand.clientY = e.clientY;
        const own = playsOwnGesture(stage.form);
        const dx = e.clientX - hand.startX;
        const dy = e.clientY - hand.startY;
        // A finger's vertical drag is the page's scroll (.grab's touch-action: pan-y).
        const reach = own && !hand.touch ? Math.hypot(dx, dy) : Math.abs(dx);
        if (reach > TAP_SLOP && !zone.hasPointerCapture(e.pointerId)) {
          zone.setPointerCapture(e.pointerId);
        }
        if (!own) {
          spring.tTarget = Math.max(-2.6, Math.min(2.6, dx / 140));
          spring.sTarget = hand.touch
            ? 0
            : Math.max(-0.35, Math.min(0.35, -dy / 600));
        }
        stage.wake();
      },
      { signal: zoneSignal }
    );
    const end = (e: PointerEvent): void => {
      if (pressId !== e.pointerId) {
        return;
      }
      const tap =
        Math.hypot(e.clientX - hand.startX, e.clientY - hand.startY) <
          TAP_SLOP && performance.now() - hand.downAt < TAP_MS;
      if (e.type === "pointerup") {
        hand.clientX = e.clientX;
        hand.clientY = e.clientY;
        hand.releases += 1;
        if (tap) {
          hand.taps += 1;
        }
      }
      if (tap && !playsOwnGesture(stage.form)) {
        stage.hit = 1;
      }
      pressId = null;
      hand.down = false;
      spring.held = false;
      spring.tTarget = 0;
      spring.sTarget = 0;
      stage.wake();
    };
    zone.addEventListener("pointerup", end, { signal: zoneSignal });
    zone.addEventListener("pointercancel", end, { signal: zoneSignal });
  }
};

const clamp01 = (v: number): number => Math.min(1, Math.max(0, v));

const showcaseMacroTarget = (
  key: MacroName,
  base: number,
  simTime: number
): number => {
  if (key === "open") {
    return clamp01(base + Math.sin(simTime * 0.58) * 0.15);
  }
  if (key === "formant") {
    return clamp01(base + Math.sin(simTime * 0.39 + 1.1) * 0.18);
  }
  if (key === "slice") {
    return clamp01(base + Math.sin(simTime * 0.31 + 2.3) * 0.12);
  }
  return clamp01(base + (0.5 + 0.5 * Math.sin(simTime * 0.44 + 0.6)) * 0.08);
};

const stepUniformsAndSprings = (
  U: StageUniforms,
  stage: SculptureStageState,
  spring: DragSpring,
  moving: boolean,
  simTime: number,
  dt: number
): boolean => {
  const breathe = stage.autoShowcase && moving;
  for (const k of MACRO_KEYS) {
    const goal = breathe
      ? showcaseMacroTarget(k, stage.macros[k], simTime)
      : stage.macros[k];
    U[k].value = damp(U[k].value, goal, breathe ? 4.5 : 10, dt);
  }
  U.seed.value = stage.seed;
  U.time.value = simTime;
  if (moving) {
    const bpm = stage.bpm > 0 ? stage.bpm : 120;
    U.bars.value += (dt * bpm) / 240;
  }
  U.swell.value = moving ? 0.5 - 0.5 * Math.cos(Math.PI * U.bars.value) : 0;
  stage.hit = Math.max(0, stage.hit - dt * 3.2);
  U.hit.value = stage.hit ** 2;

  spring.tv += ((spring.tTarget - spring.twist) * 38 - spring.tv * 8.5) * dt;
  spring.twist += spring.tv * dt;
  spring.sv += ((spring.sTarget - spring.squash) * 46 - spring.sv * 9) * dt;
  spring.squash += spring.sv * dt;
  U.twist.value = spring.twist;
  U.squash.value = spring.squash;

  return (
    Math.abs(spring.tv) < 1e-3 &&
    Math.abs(spring.twist - spring.tTarget) < 1e-3 &&
    stage.hit === 0
  );
};

const stepForms = (
  forms: ReadonlyMap<string, FormEntry>,
  stageForm: string | null,
  still: boolean,
  firstFrame: boolean,
  moving: boolean,
  dt: number
): boolean => {
  let formsSettled = true;
  for (const [name, entry] of forms) {
    const on = name === stageForm;
    const goal = on ? 1 : 0;
    if (still || firstFrame) {
      entry.w = goal;
      entry.s = goal;
    } else {
      entry.w = damp(entry.w, goal, on ? 8.5 : 5.5, dt);
      entry.s = damp(entry.s, on && entry.w > 0.52 ? 1 : 0, on ? 2.7 : 5.2, dt);
    }
    entry.wire.value = entry.w;
    entry.solid.value = entry.s;
    entry.group.visible = entry.w > 0.003 || entry.s > 0.003;
    if (entry.group.visible) {
      const skin = entry.s < SOLID ? "printing" : "settled";
      if (entry.skins.ready.has(skin)) {
        entry.skins.wear(skin);
      }
      entry.update?.(dt, moving);
      formsSettled &&= entry.busy?.() !== true;
      entry.group.scale.setScalar((0.88 + 0.12 * entry.s) * entry.size.fit);
    }
    entry.group.position.y = (1 - entry.s) * -0.14;
    formsSettled &&=
      Math.abs(entry.w - goal) < 0.002 && Math.abs(entry.s - goal) < 0.002;
  }
  return formsSettled;
};

export const startStage = async ({
  root,
  stage,
  reducedMotion,
  signal,
}: StartStageOptions): Promise<StageApi | null> => {
  const [THREE, TSL, { bloom }, { mergeGeometries }] = await Promise.all([
    import("three/webgpu"),
    import("three/tsl"),
    import("three/addons/tsl/display/BloomNode.js"),
    import("three/addons/utils/BufferGeometryUtils.js"),
  ]);

  const canvas = document.querySelector("#stage-canvas");
  const host = document.querySelector("#stage");
  if (
    signal.aborted ||
    !(canvas instanceof HTMLCanvasElement) ||
    !(host instanceof HTMLElement)
  ) {
    return null;
  }

  // ?webgl forces the WebGL 2 backend, ?inspector opens three's Inspector, and ?bench times every
  // frame on the GPU and hands the stage to scripts/bench-sculpture.ts.
  const params = new URLSearchParams(globalThis.location.search);
  const bench = params.has("bench");
  const renderer = new THREE.WebGPURenderer({
    alpha: true,
    antialias: true,
    canvas,
    forceWebGL: params.has("webgl"),
  });
  await renderer.init();
  if (signal.aborted) {
    await renderer.dispose();
    return null;
  }
  if (params.has("inspector")) {
    const { Inspector } = await import("three/addons/inspector/Inspector.js");
    renderer.inspector = new Inspector();
  }
  let pixelRatio = Math.min(globalThis.devicePixelRatio, MAX_PIXEL_RATIO);
  renderer.setPixelRatio(pixelRatio);
  renderer.setClearColor(0x00_00_00, 0);
  renderer.toneMapping = THREE.NeutralToneMapping;
  // The glow falls to nothing over hundreds of pixels, which 8 bits a channel show as bands.
  renderer.dithering = true;
  const isWebGPU =
    "isWebGPUBackend" in renderer.backend &&
    renderer.backend.isWebGPUBackend === true;

  const scene = new THREE.Scene();
  const camera = new THREE.PerspectiveCamera(30, 1, 0.1, 100);

  // ---- Shared uniforms: the console's macros, the bar clock, the drag springs, the hit.
  const U = createUniforms(TSL, stage);
  const studio = createStudio(THREE, TSL, U, renderer, scene);
  const { crown, gridColor, rim, shadowStrength } = studio;
  const hand: HandState = {
    clientX: 0,
    clientY: 0,
    down: false,
    downAt: 0,
    dragX: 0,
    dragY: 0,
    eye: new THREE.Vector3(0, 0, 1),
    form: null,
    fresh: false,
    held: 0,
    point: new THREE.Vector3(),
    presses: 0,
    releases: 0,
    startX: 0,
    startY: 0,
    taps: 0,
    touch: false,
    velocity: new THREE.Vector3(),
  };
  const workshop: FormWorkshop = {
    THREE,
    TSL,
    U,
    hand,
    helpers: createStageHelpers(THREE, TSL, U),
    openness: studio.openness,
    solids: createSolids(THREE, mergeGeometries),
    stage,
  };

  // ---- Post: the scene into an MSAA MRT pass, bloom only what glows (the emissive target).
  const { glow, pipeline, scenePass } = createPostPipeline(
    THREE,
    TSL,
    bloom,
    renderer,
    scene,
    camera
  );

  // Bloom blurs over a set number of texels: a texel two CSS pixels wide spreads the glow as far on
  // every display, and a denser one pays for no more detail in it.
  const fitGlow = (): void => {
    glow.setResolutionScale(0.5 / pixelRatio);
  };
  fitGlow();

  let baseGlow = 0.85;
  const dark = globalThis.matchMedia("(prefers-color-scheme: dark)");
  const applyTheme = (): void => {
    baseGlow = dark.matches ? 0.72 : 0.38;
    glow.strength.value = baseGlow;
    gridColor.value.set(dark.matches ? 0xc9_c6_e0 : 0x2b_28_40);
    shadowStrength.value = dark.matches ? 0.55 : 0.22;
    scene.environmentIntensity = dark.matches ? 1.05 : 1.15;
    host.style.setProperty("--stage-light", dark.matches ? "25%" : "28%");
    stage.wake();
  };
  dark.addEventListener("change", applyTheme, { signal });

  // ---- Size: the viewport is the frame the camera composes; the canvas is only the part of it
  // the sculpture covers (fitCanvas), carried with the page by a CSS translate (placeCanvas).
  let width = 1;
  let height = 1;
  let glideUntil = 0;
  // A new viewport refits the canvas even when the camera has not moved.
  let refit = true;
  const resize = (): void => {
    width = Math.max(1, host.clientWidth);
    height = Math.max(1, host.clientHeight);
    refit = true;
    camera.aspect = width / height;
    camera.updateProjectionMatrix();
    glideUntil = performance.now() + 300;
    stage.wake();
  };
  const stageRO = new ResizeObserver(resize);
  stageRO.observe(host);

  // ---- Shots: read live from the DOM each frame the stage runs (it only runs while something moves).
  let shots: ShotRecord[] = [];
  let firstFrame = true;
  const setShots = (elements: readonly HTMLElement[]): void => {
    shots = elements.map(shotOf);
    glideUntil = performance.now() + 1400;
    if (shots.length === 0) {
      root.dataset.stage = "idle";
    } else if (!firstFrame) {
      root.dataset.stage = "live";
    }
    stage.wake();
  };
  const target: ShotTarget = {
    az: 0,
    dist: 8,
    elv: 0.14,
    size: 300,
    x: 0,
    y: 0,
  };
  globalThis.addEventListener(
    "scroll",
    () => {
      stage.wake();
    },
    { passive: true, signal }
  );

  // ---- Input: pointer parallax, and the hand on the page's grab zones (drag-to-twist springs for
  // the forms that don't play their own gesture).
  const pointer = { sx: 0, sy: 0, x: 0, y: 0 };
  globalThis.addEventListener(
    "pointermove",
    (e) => {
      pointer.x = (e.clientX / globalThis.innerWidth) * 2 - 1;
      pointer.y = (e.clientY / globalThis.innerHeight) * 2 - 1;
      if (!stage.frozen && shots.length > 0) {
        stage.wake();
      }
    },
    { passive: true, signal }
  );
  const spring: DragSpring = {
    held: false,
    sTarget: 0,
    squash: 0,
    sv: 0,
    tTarget: 0,
    tv: 0,
    twist: 0,
  };
  const bindGrab = (
    zones: readonly HTMLElement[],
    zoneSignal: AbortSignal
  ): void => {
    bindGrabZones(zones, zoneSignal, spring, hand, stage);
  };

  // ---- The frame loop. Every display frame follows the shot; a frame draws only when the picture
  // changes, at most every AMBIENT_FRAME_MS unless a drag is on. It sleeps whenever nothing moves:
  // frozen, settled and not scrolling.
  const accentColor = new THREE.Color();
  const crownColor = new THREE.Color();
  const cam = { az: 0, dist: 8, elv: 0.14, x: 0, y: 0 };
  const drawn = {
    az: Number.NaN,
    dist: Number.NaN,
    elv: Number.NaN,
    x: 0,
    y: 0,
  };
  const box: CanvasBox = {
    height: 0,
    left: 0,
    pinX: false,
    pinY: false,
    top: 0,
    width: 0,
  };
  const placed = { x: Number.NaN, y: Number.NaN };
  const floorRim = Array.from({ length: 24 }, (_, i) => {
    const a = (i / 24) * Math.PI * 2;
    return new THREE.Vector3(
      Math.cos(a) * FLOOR_REACH,
      FLOOR_Y,
      Math.sin(a) * FLOOR_REACH
    );
  });
  const rimPoint = new THREE.Vector3();
  // The bench measures how fast frames can draw, so it turns the pacing off unless asked (?pace).
  const pace = !bench || params.has("pace");
  let running = false;
  let lastFrame = performance.now();
  let lastDraw = lastFrame;
  let simTime = 0;
  let idleAz = 0;
  let transitionPulse = 0;
  let awakeUntil = 0;
  let slowFrames = 0;
  let shrinkHeld = 0;
  let canvasHidden = false;
  let settled = false;
  const lightPos = { x: "", y: "" };
  const cpuMs: number[] = [];
  const gpuMs: number[] = [];
  const timer = bench ? new THREE.GPUTimer(renderer) : null;
  const noteTiming = async (
    timing: ReturnType<GPUTimer["end"]>
  ): Promise<void> => {
    const span = await timing;
    if (span !== null && gpuMs.length < BENCH_FRAMES) {
      gpuMs.push(span.delta);
    }
  };

  // ---- Forms: each loads, builds and compiles the first time the page asks for it.
  const forms = new Map<string, FormEntry>();
  const asked = new Map<string, Promise<void>>();
  // The form that stands on the stage: the one the page asks for, once it has loaded. Until then
  // the one before it stays.
  let shown: string | null = null;
  const hasArrived = (): boolean =>
    stage.form !== shown && (stage.form === null || forms.has(stage.form));

  // Three takes the render list before it first yields, so the form is only made visible for the
  // call and no frame draws it early.
  const compileShown = async (
    { group }: FormEntry,
    compile: () => Promise<void>
  ): Promise<void> => {
    const { visible } = group;
    group.visible = true;
    const compiled = compile();
    group.visible = visible;
    await compiled;
  };

  const compileSkin = async (
    entry: FormEntry,
    skin: SkinName
  ): Promise<void> => {
    const { skins } = entry;
    await compileShown(entry, async () => {
      const worn = skins.wear(skin);
      const compiled = scenePass.compileAsync(renderer);
      skins.wear(worn);
      await compiled;
    });
    skins.ready.add(skin);
  };

  // Three makes the shadow map as it builds the first surface that reads it: the studio's floor.
  const studioCompiled = scenePass.compileAsync(renderer);
  const compileCasters = async (entry: FormEntry): Promise<void> => {
    await studioCompiled;
    await compileShown(entry, async () => {
      const before = renderer.getRenderTarget();
      renderer.setRenderTarget(crown.shadow.map);
      const compiled = renderer.compileAsync(scene, crown.shadow.camera);
      renderer.setRenderTarget(before);
      await compiled;
    });
  };

  const loadForm = async (name: string): Promise<void> => {
    const { default: build } = await FORM_BUILDERS[name]();
    if (signal.aborted) {
      return;
    }
    const entry = buildForm(workshop, name, build);
    scene.add(entry.group);
    // The form the visit opens on stands there finished; every later one prints in.
    const opening = firstFrame;
    const first = opening ? "settled" : "printing";
    await Promise.all([compileSkin(entry, first), compileCasters(entry)]);
    entry.skins.wear(first);
    forms.set(name, entry);
    stage.wake();
    compileSkin(entry, opening ? "printing" : "settled").catch(logStageError);
  };

  const askFor = async (name: string | null): Promise<void> => {
    if (name === null || !Object.hasOwn(FORM_BUILDERS, name)) {
      return;
    }
    let loaded = asked.get(name);
    if (loaded === undefined) {
      loaded = loadForm(name);
      asked.set(name, loaded);
    }
    await loaded;
  };

  // The form on show first, then, once it stands, the one the page will show next.
  const askForShown = (): void => {
    const { form, next } = stage;
    if (form !== null && !asked.has(form)) {
      askFor(form).catch(logStageError);
    } else if (next !== null && !asked.has(next) && settled) {
      askFor(next).catch(logStageError);
    }
  };

  // Every display frame: follow the shot, exactly while scrolling and gliding between pages.
  const trackShot = (
    t: ShotTarget,
    still: boolean,
    now: number,
    dt: number
  ): boolean => {
    const k =
      still || firstFrame || now > glideUntil ? 1 : 1 - Math.exp(-4.5 * dt);
    cam.dist += (t.dist - cam.dist) * k;
    cam.az += (t.az - cam.az) * k;
    cam.elv += (t.elv - cam.elv) * k;
    cam.x += (t.x - cam.x) * k;
    cam.y += (t.y - cam.y) * k;
    const lx = `${((cam.x / width) * 100).toFixed(1)}%`;
    const ly = `${((cam.y / height) * 100).toFixed(1)}%`;
    if (lx !== lightPos.x) {
      lightPos.x = lx;
      host.style.setProperty("--stage-x", lx);
    }
    if (ly !== lightPos.y) {
      lightPos.y = ly;
      host.style.setProperty("--stage-y", ly);
    }
    return (
      Math.abs(t.x - cam.x) < 0.5 &&
      Math.abs(t.y - cam.y) < 0.5 &&
      Math.abs(t.dist - cam.dist) < 0.01
    );
  };

  const poseCamera = (motionOk: boolean, dt: number): void => {
    pointer.sx = damp(pointer.sx, motionOk ? pointer.x : 0, 4, dt);
    pointer.sy = damp(pointer.sy, motionOk ? pointer.y : 0, 4, dt);
    if (motionOk) {
      idleAz += dt * (stage.autoShowcase ? 0.22 : 0.13);
    }
    const swayAz = motionOk ? Math.sin(simTime * 0.24) * 0.08 : 0;
    const swayElv = motionOk ? Math.sin(simTime * 0.42) * 0.055 : 0;
    const az = cam.az + idleAz + swayAz + pointer.sx * 0.22;
    const elv = cam.elv + swayElv + pointer.sy * 0.09;
    camera.position.set(
      Math.sin(az) * Math.cos(elv) * cam.dist,
      Math.sin(elv) * cam.dist,
      Math.cos(az) * Math.cos(elv) * cam.dist
    );
    camera.lookAt(0, 0, 0);
    camera.updateMatrixWorld();
  };

  // While pressed, the hand's pointer as a ray from the camera through the viewport-sized frame,
  // which is centred on the sculpture (see draw), met with the plane through the stage's centre
  // that faces the camera. A tap pressed and let go between two frames is read once, where it
  // let go.
  const handRay = new THREE.Vector3();
  const handForward = new THREE.Vector3();
  const handNext = new THREE.Vector3();
  const handStep = new THREE.Vector3();
  const readHand = (dt: number): void => {
    if (!hand.down && !hand.fresh) {
      return;
    }
    const radius = Math.max(60, target.size / 2);
    hand.dragX = (hand.clientX - hand.startX) / radius;
    hand.dragY = (hand.startY - hand.clientY) / radius;
    hand.held = hand.down ? (performance.now() - hand.downAt) / 1000 : 0;
    const tan = Math.tan(THREE.MathUtils.degToRad(camera.fov / 2));
    handRay
      .set(
        ((hand.clientX - cam.x) / (width / 2)) * tan * camera.aspect,
        (-(hand.clientY - cam.y) / (height / 2)) * tan,
        -1
      )
      .transformDirection(camera.matrixWorld);
    handForward.set(0, 0, -1).transformDirection(camera.matrixWorld);
    hand.eye.copy(handForward).negate();
    const facing = handRay.dot(handForward);
    if (facing < 1e-3) {
      return;
    }
    handNext
      .copy(camera.position)
      .addScaledVector(handRay, -camera.position.dot(handForward) / facing);
    if (hand.fresh || dt <= 0) {
      hand.fresh = false;
      hand.point.copy(handNext);
      hand.velocity.set(0, 0, 0);
      return;
    }
    handStep.subVectors(handNext, hand.point).divideScalar(dt);
    hand.velocity.lerp(handStep, 1 - Math.exp(-HAND_VELOCITY_RATE * dt));
    hand.point.copy(handNext);
  };

  // The sculpture's rectangle on screen around its centre: the floor's rim, and a sphere of the
  // shown forms' reach with room for its glow to fade, as the camera projects them. The canvas
  // grows at once and shrinks only after a smaller size has held for half a second, so sway,
  // parallax and the drag's squash never rebuild the render targets frame after frame.
  const fitCanvas = (reach: number): void => {
    const focal =
      height / 2 / Math.tan(THREE.MathUtils.degToRad(camera.fov / 2));
    const d = camera.position.length();
    // A sphere centred on the view axis projects to a circle.
    const r =
      (focal * reach) / Math.sqrt(Math.max(1e-3, d * d - reach * reach));
    const room = r * GLOW_ROOM + GLOW_FEATHER;
    let x0 = -r * (1 + 0.45 * Math.max(0, -spring.squash)) - room;
    let x1 = -x0;
    let y0 = -r * (1 + Math.max(0, spring.squash)) - room;
    let y1 = -y0;
    for (const p of floorRim) {
      rimPoint.copy(p).applyMatrix4(camera.matrixWorldInverse);
      const depth = Math.max(1e-3, -rimPoint.z);
      const px = (focal * rimPoint.x) / depth;
      const py = (-focal * rimPoint.y) / depth;
      x0 = Math.min(x0, px);
      x1 = Math.max(x1, px);
      y0 = Math.min(y0, py);
      y1 = Math.max(y1, py);
    }
    // Past the window's sides only the glow's fade is drawn. A page only scrolls down, so while the
    // shot stands still across no more of it can come into view; while it glides the canvas is
    // whole.
    const resting = firstFrame || Math.abs(cam.x - drawn.x) < 0.5;
    const left = -cam.x - GLOW_FEATHER;
    const right = width - cam.x + GLOW_FEATHER;
    const cropLeft = resting && x0 < left;
    const cropRight = resting && x1 > right;
    x0 = cropLeft ? left : x0;
    x1 = cropRight ? right : x1;
    const needW = x1 - x0;
    const needH = y1 - y0;
    const w = stepTo(needW, width, CANVAS_STEP / 2);
    const h = stepTo(needH, height, CANVAS_STEP / 2);
    const grow = w > box.width || h > box.height;
    const slack =
      stepTo(needW, width, CANVAS_STEP * 1.5) < box.width ||
      stepTo(needH, height, CANVAS_STEP * 1.5) < box.height;
    shrinkHeld = slack ? shrinkHeld + 1 : 0;
    if (grow || shrinkHeld > 30) {
      box.width = grow ? Math.max(w, box.width) : w;
      box.height = grow ? Math.max(h, box.height) : h;
      box.pinX = box.width >= width;
      box.pinY = box.height >= height;
      box.width = Math.min(box.width, width);
      box.height = Math.min(box.height, height);
      shrinkHeld = 0;
      renderer.setSize(box.width, box.height, true);
    }
    if (cropRight) {
      box.left = x1 - box.width;
    } else {
      box.left = cropLeft ? x0 : (x0 + x1 - box.width) / 2;
    }
    box.top = (y0 + y1 - box.height) / 2;
  };

  // Every display frame: carry the canvas with the sculpture's centre, snapped to device pixels so
  // it is never resampled. An axis on which the canvas fills the viewport stays put, and the
  // picture moves inside it instead (see draw).
  const placeCanvas = (): void => {
    const dpr = globalThis.devicePixelRatio;
    const x = box.pinX ? 0 : Math.round((cam.x + box.left) * dpr) / dpr;
    const y = box.pinY ? 0 : Math.round((cam.y + box.top) * dpr) / dpr;
    if (x !== placed.x || y !== placed.y) {
      placed.x = x;
      placed.y = y;
      canvas.style.translate = `${x}px ${y}px`;
    }
  };

  const draw = (): void => {
    // The canvas is the window (placed, box) onto the viewport-sized frame the camera composes
    // with the sculpture's centre at (cam.x, cam.y), so the picture is the same as a
    // full-viewport render, cropped.
    camera.setViewOffset(
      width,
      height,
      width / 2 + placed.x - cam.x,
      height / 2 + placed.y - cam.y,
      box.width,
      box.height
    );
    drawn.az = cam.az;
    drawn.dist = cam.dist;
    drawn.elv = cam.elv;
    drawn.x = cam.x;
    drawn.y = cam.y;
    if (timer === null) {
      pipeline.render();
    } else {
      timer.begin();
      pipeline.render();
      noteTiming(timer.end()).catch(logStageError);
    }
    if (firstFrame) {
      firstFrame = false;
      root.dataset.stage = "live";
    }
  };

  let stopLoop: (() => void) | null = null;

  const stepTransitionAndLights = (still: boolean, dt: number): void => {
    if (hasArrived()) {
      if (shown !== null && !firstFrame && !still) {
        transitionPulse = 1;
        spring.tv += 1.65;
        stage.hit = Math.max(stage.hit, 0.36);
      }
      shown = stage.form;
    }
    transitionPulse = damp(transitionPulse, 0, 2.8, dt);
    glow.strength.value = baseGlow + transitionPulse * 0.35;

    accentColor.setRGB(
      ...oklchToLinearSrgb(0.78, 0.16, stage.hue),
      THREE.LinearSRGBColorSpace
    );
    crownColor.setRGB(
      ...oklchToLinearSrgb(0.84, 0.12, (stage.hue + 48) % 360),
      THREE.LinearSRGBColorSpace
    );
    for (const entry of forms.values()) {
      entry.accent.value.lerp(accentColor, 1 - Math.exp(-6 * dt));
    }
    rim.color.lerp(accentColor, 1 - Math.exp(-4.5 * dt));
    crown.color.lerp(crownColor, 1 - Math.exp(-4 * dt));
    const rimAngle = simTime * 0.32 + 2.4;
    rim.position.set(
      Math.cos(rimAngle) * 4.8,
      1.6 + Math.sin(simTime * 0.48) * 0.7,
      Math.sin(rimAngle) * 4.8
    );
  };

  // The picture changes when another form takes the stage, while the form moves or settles, while
  // the camera glides or its pointer parallax eases, when the viewport changes, when the shot moves
  // across, and when the page moves a canvas that is pinned to the viewport.
  const needsDraw = (moving: boolean): boolean =>
    firstFrame ||
    refit ||
    moving ||
    hasArrived() ||
    !settled ||
    Math.abs(pointer.sx) + Math.abs(pointer.sy) > 1e-3 ||
    cam.dist !== drawn.dist ||
    cam.az !== drawn.az ||
    cam.elv !== drawn.elv ||
    cam.x !== drawn.x ||
    (box.pinY && cam.y !== drawn.y);

  const shownReach = (): number => {
    let reach = 0;
    for (const { group, size } of forms.values()) {
      if (group.visible) {
        reach = Math.max(reach, size.reach);
      }
    }
    return reach;
  };

  // Too slow at this resolution (sustained > 24 ms frames): step the pixel ratio down once.
  const adaptPixelRatio = (rawDt: number): void => {
    slowFrames =
      rawDt > 0.024 && rawDt < 0.2
        ? slowFrames + 1
        : Math.max(0, slowFrames - 1);
    if (slowFrames > 45 && pixelRatio > 1) {
      pixelRatio = Math.max(1, pixelRatio * 0.75);
      renderer.setPixelRatio(pixelRatio);
      fitGlow();
      slowFrames = 0;
    }
  };

  // A drawing frame: step the simulation by the time since the last one, then pose the camera and
  // fit the canvas to what it will draw.
  const advance = (
    now: number,
    moving: boolean,
    still: boolean,
    tracking: boolean
  ): void => {
    const rawDt = (now - lastDraw) / 1000;
    const dt = Math.min(0.05, rawDt);
    lastDraw = now;
    if (moving) {
      simTime += dt;
    }
    stepTransitionAndLights(still, dt);
    readHand(dt);
    const springSettled = stepUniformsAndSprings(
      U,
      stage,
      spring,
      moving,
      simTime,
      dt
    );
    const formsSettled = stepForms(forms, shown, still, firstFrame, moving, dt);
    settled = springSettled && formsSettled && transitionPulse < 0.01;
    // The shadow comes and goes with the solid that throws it: the one that stands furthest in.
    let standing = 0;
    for (const { s } of forms.values()) {
      standing = Math.max(standing, s);
    }
    for (const { s, skins } of forms.values()) {
      skins.cast(s === standing);
    }
    crown.shadow.intensity = standing;
    if (tracking) {
      poseCamera(moving && !still, dt);
      fitCanvas(shownReach());
      refit = false;
    }
    adaptPixelRatio(rawDt);
  };

  const isOffscreen = (tracking: boolean): boolean =>
    !tracking ||
    placed.x + box.width < 0 ||
    placed.x > width ||
    placed.y + box.height < 0 ||
    placed.y > height;

  const frame = (): void => {
    const now = performance.now();
    const frameDt = Math.min(0.05, (now - lastFrame) / 1000);
    lastFrame = now;
    const moving = !stage.frozen;
    const still = reducedMotion.matches;

    askForShown();
    const t = computeShotTarget(THREE, shots, camera, height, target);
    const camSettled = t === null || trackShot(t, still, now, frameDt);
    const due =
      needsDraw(moving) &&
      (!pace || spring.held || now - lastDraw >= AMBIENT_FRAME_MS);
    if (due) {
      advance(now, moving, still, t !== null);
    }
    placeCanvas();
    // Off screen: nothing to draw until the page scrolls it back.
    const offscreen = isOffscreen(t !== null);
    if (due && !offscreen) {
      draw();
    }

    // The canvas keeps the last frame it was given, so a shot that leaves the screen in one frame
    // (End, a hash link) would stand behind the page while the loop sleeps: hide the canvas instead.
    if (offscreen !== canvasHidden) {
      canvasHidden = offscreen;
      canvas.style.visibility = offscreen ? "hidden" : "";
    }

    // Sleep when there is nothing to show, or when it is frozen and settled and drawn; scroll,
    // input and the console wake it again.
    if (
      now > awakeUntil &&
      camSettled &&
      (offscreen || (!moving && settled && !needsDraw(moving)))
    ) {
      stopLoop?.();
    }
    if (bench && due && cpuMs.length < BENCH_FRAMES) {
      cpuMs.push(performance.now() - now);
    }
  };

  const setRunning = (on: boolean): void => {
    const next = on && shots.length > 0 && !document.hidden;
    if (next === running) {
      return;
    }
    running = next;
    if (next) {
      lastFrame = performance.now();
      lastDraw = lastFrame - AMBIENT_FRAME_MS;
    }
    renderer.setAnimationLoop(next ? frame : null).catch(logStageError);
  };
  stopLoop = () => {
    setRunning(false);
  };

  stage.wake = () => {
    awakeUntil = performance.now() + 400;
    setRunning(true);
  };
  document.addEventListener(
    "visibilitychange",
    () => {
      if (document.hidden) {
        setRunning(false);
      } else {
        stage.wake();
      }
    },
    { signal }
  );

  const dispose = (): void => {
    setRunning(false);
    stageRO.disconnect();
    for (const { skins } of forms.values()) {
      skins.dispose();
    }
    glow.dispose();
    scenePass.dispose();
    pipeline.dispose();
    studio.dispose();
    renderer.dispose().catch(logStageError);
  };

  const api: StageApi = {
    backend: isWebGPU ? "WebGPU" : "WebGL 2",
    bindGrab,
    dispose,
    onLost: null,
    setShots,
  };

  const lose = (): void => {
    setRunning(false);
    shots = [];
    root.dataset.stage = "fallback";
    api.onLost?.();
  };
  canvas.addEventListener(
    "webglcontextlost",
    (e) => {
      e.preventDefault();
      lose();
    },
    { signal }
  );
  renderer.onDeviceLost = () => {
    lose();
  };

  try {
    resize();
    await askFor(stage.form);
    if (signal.aborted) {
      api.dispose();
      return null;
    }
    applyTheme();
    stage.wake();
    if (bench) {
      Reflect.set(globalThis, "stageBench", {
        box,
        cpuMs,
        // By name; setting an entry's w and s settles it without playing its print-in.
        entries: forms,
        forms: Object.keys(FORM_BUILDERS),
        gpuMs,
        load: askFor,
        renderer,
        scene,
        stage,
      });
    }
    return api;
  } catch (error) {
    api.dispose();
    throw error;
  }
};
