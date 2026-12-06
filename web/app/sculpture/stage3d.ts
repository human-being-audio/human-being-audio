// The site-wide Three.js stage: WebGPU (WebGL 2 with ?webgl or where WebGPU is missing), MRT
// emissive bloom, and a camera that stands the sculpture on whichever [data-shot] element of the
// page is in view, the way drei's <View> tracks DOM elements. One full-viewport canvas lives for
// the whole visit; pages only change the shots it follows.

import type { RoomEnvironment } from "three/addons/environments/RoomEnvironment.js";
import type { bloom as BloomFn } from "three/addons/tsl/display/BloomNode.js";
import type {
  Group,
  Node,
  Object3D,
  PerspectiveCamera,
  Scene,
  UniformNode,
  WebGPURenderer,
} from "three/webgpu";

import { oklchToLinearSrgb } from "../../lib/color.ts";
import { FORM_BUILDERS } from "./forms/index.ts";
import type {
  FormUpdate,
  MacroName,
  RoundedBoxGeometryCtor,
  SculptureStageState,
  StageHelpers,
  StageUniforms,
  ThreeTslModule,
  ThreeWebGpuModule,
} from "./forms/index.ts";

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
  readonly solid: UniformNode<"float">;
  readonly wire: UniformNode<"float">;
  readonly accent: UniformNode<"color">;
  readonly update: FormUpdate | undefined;
  s: number;
  w: number;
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
  twist: number;
  tv: number;
  squash: number;
  sv: number;
  tTarget: number;
  sTarget: number;
}

const SOFTWARE_GPU_RE = /swiftshader|llvmpipe|software/iu;
// Every form fits a sphere this wide (world units); the camera frames it to the shot's size.
const SCULPT = 3.1;
const MAX_PIXEL_RATIO = 2;
const MACRO_KEYS: readonly MacroName[] = ["slice", "formant", "open", "chaos"];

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

const logPrecompileError = (reason: unknown): void => {
  console.warn("[stage] precompile", reason);
};

const scheduleIdle = (task: () => void): void => {
  if ("requestIdleCallback" in globalThis) {
    globalThis.requestIdleCallback(task, { timeout: 600 });
  } else {
    globalThis.setTimeout(task, 0);
  }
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

const createStageHelpers = (
  THREE: ThreeWebGpuModule,
  TSL: ThreeTslModule,
  U: StageUniforms
): StageHelpers => {
  const {
    Fn,
    float,
    vec3,
    cos,
    abs,
    clamp,
    pow,
    dot,
    exp,
    smoothstep,
    step,
    floor,
    mx_noise_float,
    rotate,
    positionWorld,
    normalView,
    positionViewDirection,
    TWO_PI,
  } = TSL;

  const spectrum = Fn(([t]: [Node<"float">]) =>
    vec3(0.5).add(
      vec3(0.5).mul(cos(TWO_PI.mul(vec3(t).add(vec3(0, 0.33, 0.67)))))
    )
  );
  const fresnel = Fn(() =>
    pow(float(1).sub(abs(dot(normalView, positionViewDirection))), 3)
  );
  const seedInt = floor(U.seed.mul(4096));
  const deform = Fn(([p]: [Node<"vec3">]) => {
    const q = rotate(p, vec3(0, U.twist.mul(p.y), 0));
    return q.mul(
      vec3(
        float(1).sub(U.squash.mul(0.45)),
        float(1).add(U.squash),
        float(1).sub(U.squash.mul(0.45))
      )
    );
  });

  // A form prints in from the floor up as `presence` goes 0 → 1, and out from the top down, with a
  // thin bright seam where it is being made. Alpha to coverage turns the cut into MSAA-smoothed
  // coverage instead of a ragged alpha-test edge.
  const printIn: StageHelpers["printIn"] = (material, presence) => {
    const height = positionWorld.y.mul(0.31).add(0.5);
    const grain = mx_noise_float(positionWorld.mul(3.2)).mul(0.035);
    const front = presence.mul(1.32).sub(0.16);
    const d = height.add(grain).sub(front);
    material.opacityNode = float(1).sub(smoothstep(-0.006, 0.006, d));
    material.alphaTest = 0.5;
    material.alphaToCoverage = true;
    return exp(d.div(0.022).pow(2).negate()).mul(step(presence, 0.995));
  };

  const filmThickness: StageHelpers["filmThickness"] = (lo, hi) =>
    TSL.mix(
      float(lo),
      float(hi),
      clamp(
        U.formant
          .mul(0.65)
          .add(mx_noise_float(positionWorld.mul(1.4)).mul(0.35).add(0.2)),
        0,
        1
      )
    );

  const glassMaterial: StageHelpers["glassMaterial"] = (opts = {}) =>
    new THREE.MeshPhysicalNodeMaterial({
      clearcoat: 1,
      clearcoatRoughness: 0.06,
      color: 0xe8_e6_f4,
      iridescence: 0.85,
      iridescenceIOR: 1.6,
      metalness: 0.9,
      roughness: 0.14,
      ...opts,
    });

  const wireMaterial: StageHelpers["wireMaterial"] = (glowNode, opacity) => {
    const m = new THREE.MeshStandardNodeMaterial({
      depthWrite: false,
      metalness: 0,
      roughness: 1,
      transparent: true,
      wireframe: true,
    });
    m.colorNode = vec3(0);
    m.emissiveNode = glowNode.mul(opacity).mul(0.9);
    m.opacityNode = opacity;
    return m;
  };

  return {
    deform,
    filmThickness,
    fresnel,
    glassMaterial,
    printIn,
    seedInt,
    spectrum,
    wireMaterial,
  };
};

const createLightsAndEnv = (
  THREE: ThreeWebGpuModule,
  RoomEnvCtor: typeof RoomEnvironment,
  renderer: WebGPURenderer,
  scene: Scene
) => {
  const pmrem = new THREE.PMREMGenerator(renderer);
  const roomEnv = new RoomEnvCtor();
  const envTarget = pmrem.fromScene(roomEnv, 0.03);
  scene.environment = envTarget.texture;
  roomEnv.dispose();
  pmrem.dispose();
  const key = new THREE.DirectionalLight(0xff_ff_ff, 1.6);
  key.position.set(3.2, 4.2, 5);
  const rim = new THREE.DirectionalLight(0xff_ff_ff, 1.75);
  rim.position.set(-4, 1.6, -3);
  const crown = new THREE.DirectionalLight(0xe4_e8_ff, 0.75);
  crown.position.set(2.5, 4.5, -3.5);
  const fill = new THREE.DirectionalLight(0xff_ff_ff, 0.42);
  fill.position.set(-2.2, -3, 4);
  scene.add(key, rim, crown, fill);
  return { crown, envTarget, rim };
};

const buildForms = (
  THREE: ThreeWebGpuModule,
  TSL: ThreeTslModule,
  U: StageUniforms,
  stage: SculptureStageState,
  scene: Scene,
  RoundedBoxGeometry: RoundedBoxGeometryCtor,
  helpers: StageHelpers
): Record<string, FormEntry> => {
  const forms: Record<string, FormEntry> = {};
  for (const [name, build] of Object.entries(FORM_BUILDERS)) {
    const solid = TSL.uniform(0);
    const wire = TSL.uniform(0);
    const accent = TSL.uniform(new THREE.Color());
    const group = new THREE.Group();
    const wireOpacity = wire
      .mul(TSL.float(1).sub(solid.mul(0.9)))
      .add(U.swell.mul(0.05).mul(solid));
    const update = build({
      THREE,
      TSL,
      U,
      accent,
      addons: { RoundedBoxGeometry },
      group,
      helpers,
      solid,
      stage,
      wire,
      wireOpacity,
    });
    group.visible = false;
    scene.add(group);
    forms[name] = { accent, group, s: 0, solid, update, w: 0, wire };
  }
  return forms;
};

const createFloor = (
  THREE: ThreeWebGpuModule,
  TSL: ThreeTslModule,
  U: StageUniforms,
  gridColor: UniformNode<"color">,
  shadowStrength: UniformNode<"float">
): Group => {
  const { float, pow, smoothstep, positionGeometry } = TSL;
  const floorGroup = new THREE.Group();
  floorGroup.position.y = -1.6;
  const pts: number[] = [];
  for (let r = 1; r <= 5; r += 1) {
    for (let i = 0; i < 192; i += 1) {
      const a0 = (i / 192) * Math.PI * 2;
      const a1 = ((i + 1) / 192) * Math.PI * 2;
      const radius = r * 0.5;
      pts.push(
        Math.cos(a0) * radius,
        0,
        Math.sin(a0) * radius,
        Math.cos(a1) * radius,
        0,
        Math.sin(a1) * radius
      );
    }
  }
  for (let i = 0; i < 24; i += 1) {
    const a = (i / 24) * Math.PI * 2;
    pts.push(
      Math.cos(a) * 0.5,
      0,
      Math.sin(a) * 0.5,
      Math.cos(a) * 2.5,
      0,
      Math.sin(a) * 2.5
    );
  }
  const g = new THREE.BufferGeometry();
  g.setAttribute("position", new THREE.Float32BufferAttribute(pts, 3));
  const lm = new THREE.LineBasicNodeMaterial({
    depthWrite: false,
    transparent: true,
  });
  lm.colorNode = gridColor;
  lm.opacityNode = float(0.18)
    .add(U.swell.mul(0.06))
    .add(U.hit.mul(0.12))
    .mul(float(1).sub(smoothstep(0.4, 2.5, TSL.length(positionGeometry.xz))));
  const shadowMat = new THREE.MeshBasicNodeMaterial({
    color: 0x07_06_0d,
    depthWrite: false,
    transparent: true,
  });
  shadowMat.opacityNode = pow(
    float(1).sub(smoothstep(0, 2.2, TSL.length(positionGeometry.xz))),
    2.2
  ).mul(shadowStrength);
  const shadow = new THREE.Mesh(
    new THREE.CircleGeometry(2.4, 96).rotateX(-Math.PI / 2),
    shadowMat
  );
  shadow.position.y = -0.002;
  floorGroup.add(shadow, new THREE.LineSegments(g, lm));
  return floorGroup;
};

const createPostPipeline = (
  THREE: ThreeWebGpuModule,
  TSL: ThreeTslModule,
  bloom: typeof BloomFn,
  renderer: WebGPURenderer,
  scene: Scene,
  camera: PerspectiveCamera
) => {
  const { Fn, vec4, max, clamp, pass, mrt, output, emissive } = TSL;
  const scenePass = pass(scene, camera);
  const mrtNode = mrt({ emissive: vec4(emissive, output.a), output });
  mrtNode.setBlendMode("emissive", new THREE.BlendMode(THREE.NormalBlending));
  scenePass.setMRT(mrtNode);
  scenePass.getTexture("emissive").type = THREE.UnsignedByteType;
  const colorTex = scenePass.getTextureNode("output");
  const glow = bloom(scenePass.getTextureNode("emissive"), 0.8, 0.5, 0);
  const pipeline = new THREE.RenderPipeline(renderer);
  pipeline.outputNode = Fn(() => {
    const a = max(colorTex.a, clamp(max(glow.r, max(glow.g, glow.b)), 0, 1));
    return vec4(colorTex.rgb.add(glow.rgb), a);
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

const bindGrabZones = (
  zones: readonly HTMLElement[],
  zoneSignal: AbortSignal,
  spring: DragSpring,
  stage: SculptureStageState
): void => {
  for (const zone of zones) {
    let start: { x: number; y: number; t: number; id: number } | null = null;
    zone.addEventListener(
      "pointerdown",
      (e) => {
        if (isInteractiveTarget(e.target)) {
          return;
        }
        start = {
          id: e.pointerId,
          t: performance.now(),
          x: e.clientX,
          y: e.clientY,
        };
        stage.wake();
      },
      { signal: zoneSignal }
    );
    zone.addEventListener(
      "pointermove",
      (e) => {
        if (start === null || e.pointerId !== start.id) {
          return;
        }
        const dx = e.clientX - start.x;
        const dy = e.clientY - start.y;
        if (Math.abs(dx) > 6 && !zone.hasPointerCapture(e.pointerId)) {
          zone.setPointerCapture(e.pointerId);
        }
        spring.tTarget = Math.max(-2.6, Math.min(2.6, dx / 140));
        spring.sTarget =
          e.pointerType === "touch"
            ? 0
            : Math.max(-0.35, Math.min(0.35, -dy / 600));
        stage.wake();
      },
      { signal: zoneSignal }
    );
    const end = (e: PointerEvent): void => {
      if (start === null || e.pointerId !== start.id) {
        return;
      }
      if (
        Math.hypot(e.clientX - start.x, e.clientY - start.y) < 6 &&
        performance.now() - start.t < 400
      ) {
        stage.hit = 1;
      }
      start = null;
      spring.tTarget = 0;
      spring.sTarget = 0;
      stage.wake();
    };
    zone.addEventListener("pointerup", end, { signal: zoneSignal });
    zone.addEventListener("pointercancel", end, { signal: zoneSignal });
  }
};

const disposeMaterial = (material: unknown, THREE: ThreeWebGpuModule): void => {
  if (Array.isArray(material)) {
    for (const mat of material) {
      if (mat instanceof THREE.Material) {
        mat.dispose();
      }
    }
  } else if (material instanceof THREE.Material) {
    material.dispose();
  }
};

const disposeObject = (obj: Object3D, THREE: ThreeWebGpuModule): void => {
  if (
    obj instanceof THREE.Mesh ||
    obj instanceof THREE.LineSegments ||
    obj instanceof THREE.Line ||
    obj instanceof THREE.Points
  ) {
    const geometry: unknown = obj.geometry;
    if (geometry instanceof THREE.BufferGeometry) {
      geometry.dispose();
    }
    disposeMaterial(obj.material, THREE);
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
  forms: Record<string, FormEntry>,
  stageForm: string | null,
  still: boolean,
  firstFrame: boolean,
  moving: boolean,
  dt: number
): boolean => {
  let formsSettled = true;
  for (const [name, entry] of Object.entries(forms)) {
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
    entry.group.scale.setScalar(0.88 + 0.12 * entry.s);
    entry.group.position.y = (1 - entry.s) * -0.14;
    if (entry.group.visible) {
      entry.update?.(dt, moving);
    }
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
  const [THREE, TSL, { bloom }, { RoomEnvironment }, { RoundedBoxGeometry }] =
    await Promise.all([
      import("three/webgpu"),
      import("three/tsl"),
      import("three/addons/tsl/display/BloomNode.js"),
      import("three/addons/environments/RoomEnvironment.js"),
      import("three/addons/geometries/RoundedBoxGeometry.js"),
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

  const forceWebGL = new URLSearchParams(globalThis.location.search).has(
    "webgl"
  );
  const renderer = new THREE.WebGPURenderer({
    alpha: true,
    antialias: true,
    canvas,
    forceWebGL,
  });
  await renderer.init();
  if (signal.aborted) {
    await renderer.dispose();
    return null;
  }
  let pixelRatio = Math.min(globalThis.devicePixelRatio, MAX_PIXEL_RATIO);
  renderer.setPixelRatio(pixelRatio);
  renderer.setClearColor(0x00_00_00, 0);
  renderer.toneMapping = THREE.NeutralToneMapping;
  const isWebGPU =
    "isWebGPUBackend" in renderer.backend &&
    renderer.backend.isWebGPUBackend === true;

  const scene = new THREE.Scene();
  const camera = new THREE.PerspectiveCamera(30, 1, 0.1, 100);
  const { crown, envTarget, rim } = createLightsAndEnv(
    THREE,
    RoomEnvironment,
    renderer,
    scene
  );

  // ---- Shared uniforms: the console's macros, the bar clock, the drag springs, the hit.
  const U = createUniforms(TSL, stage);
  const helpers = createStageHelpers(THREE, TSL, U);
  const forms = buildForms(
    THREE,
    TSL,
    U,
    stage,
    scene,
    RoundedBoxGeometry,
    helpers
  );

  // ---- Floor: a polar grid and a soft contact shadow that ground the sculpture.
  const gridColor = TSL.uniform(new THREE.Color());
  const shadowStrength = TSL.uniform(0.3);
  scene.add(createFloor(THREE, TSL, U, gridColor, shadowStrength));

  // ---- Post: the scene into an MSAA MRT pass, bloom only what glows (the emissive target).
  const { glow, pipeline, scenePass } = createPostPipeline(
    THREE,
    TSL,
    bloom,
    renderer,
    scene,
    camera
  );

  let baseGlow = 0.85;
  const dark = globalThis.matchMedia("(prefers-color-scheme: dark)");
  const applyTheme = (): void => {
    baseGlow = dark.matches ? 0.92 : 0.45;
    glow.strength.value = baseGlow;
    gridColor.value.set(dark.matches ? 0xc9_c6_e0 : 0x2b_28_40);
    shadowStrength.value = dark.matches ? 0.55 : 0.22;
    scene.environmentIntensity = dark.matches ? 1.05 : 1.15;
    host.style.setProperty("--stage-light", dark.matches ? "25%" : "28%");
    stage.wake();
  };
  dark.addEventListener("change", applyTheme, { signal });

  // ---- Size: the canvas is the viewport.
  let width = 1;
  let height = 1;
  let glideUntil = 0;
  const resize = (): void => {
    width = Math.max(1, host.clientWidth);
    height = Math.max(1, host.clientHeight);
    renderer.setSize(width, height, false);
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

  // ---- Input: pointer parallax, and drag-to-twist springs on the page's grab zones.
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
    bindGrabZones(zones, zoneSignal, spring, stage);
  };

  // ---- The frame loop. It sleeps whenever nothing moves: frozen, settled and not scrolling.
  const accentColor = new THREE.Color();
  const crownColor = new THREE.Color();
  const cam = { az: 0, dist: 8, elv: 0.14, x: 0, y: 0 };
  let running = false;
  let last = performance.now();
  let simTime = 0;
  let idleAz = 0;
  let transitionPulse = 0;
  let lastForm: string | null = null;
  let awakeUntil = 0;
  let slowFrames = 0;
  let canvasHidden = false;
  const lightPos = { x: "", y: "" };

  const renderShot = (
    t: ShotTarget,
    moving: boolean,
    still: boolean,
    now: number,
    dt: number
  ): { camSettled: boolean; offscreen: boolean } => {
    const motionOk = moving && !still;
    pointer.sx = damp(pointer.sx, motionOk ? pointer.x : 0, 4, dt);
    pointer.sy = damp(pointer.sy, motionOk ? pointer.y : 0, 4, dt);
    if (motionOk) {
      idleAz += dt * (stage.autoShowcase ? 0.22 : 0.13);
    }
    // Between pages the camera glides to the new shot; while scrolling it tracks the page exactly.
    const k =
      still || firstFrame || now > glideUntil ? 1 : 1 - Math.exp(-4.5 * dt);
    cam.dist += (t.dist - cam.dist) * k;
    cam.az += (t.az - cam.az) * k;
    cam.elv += (t.elv - cam.elv) * k;
    cam.x += (t.x - cam.x) * k;
    cam.y += (t.y - cam.y) * k;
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
    camera.setViewOffset(
      width,
      height,
      width / 2 - cam.x,
      height / 2 - cam.y,
      width,
      height
    );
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
    const camSettled =
      Math.abs(t.x - cam.x) < 0.5 &&
      Math.abs(t.y - cam.y) < 0.5 &&
      Math.abs(t.dist - cam.dist) < 0.01;
    // Off screen: nothing to draw until the page scrolls it back.
    const offscreen = cam.y + t.size < 0 || cam.y - t.size > height;
    if (!offscreen) {
      // A background precompile (compileTheRest) holds the pass's target and MRT between its
      // awaits, because three builds each shader against them; the frame borrows the renderer
      // and hands them back.
      const heldTarget = renderer.getRenderTarget();
      const heldMrt = renderer.getMRT();
      renderer.setRenderTarget(null);
      renderer.setMRT(null);
      pipeline.render();
      renderer.setRenderTarget(heldTarget);
      renderer.setMRT(heldMrt);
    }
    if (firstFrame) {
      firstFrame = false;
      root.dataset.stage = "live";
    }
    return { camSettled, offscreen };
  };

  let stopLoop: (() => void) | null = null;

  const stepTransitionAndLights = (still: boolean, dt: number): void => {
    if (stage.form !== lastForm) {
      if (lastForm !== null && !firstFrame && !still) {
        transitionPulse = 1;
        spring.tv += 1.65;
        stage.hit = Math.max(stage.hit, 0.36);
      }
      lastForm = stage.form;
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
    for (const entry of Object.values(forms)) {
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

  const frame = (): void => {
    const now = performance.now();
    const rawDt = (now - last) / 1000;
    const dt = Math.min(0.05, rawDt);
    last = now;
    const moving = !stage.frozen;
    const still = reducedMotion.matches;
    if (moving) {
      simTime += dt;
    }

    stepTransitionAndLights(still, dt);

    const springSettled = stepUniformsAndSprings(
      U,
      stage,
      spring,
      moving,
      simTime,
      dt
    );
    const formsSettled = stepForms(
      forms,
      stage.form,
      still,
      firstFrame,
      moving,
      dt
    );
    const settled = springSettled && formsSettled && transitionPulse < 0.01;

    const t = computeShotTarget(THREE, shots, camera, height, target);
    const shotResult =
      t === null
        ? { camSettled: true, offscreen: true }
        : renderShot(t, moving, still, now, dt);

    // The canvas keeps the last frame it was given, so a shot that leaves the screen in one frame
    // (End, a hash link) would stand behind the page while the loop sleeps: hide the canvas instead.
    if (shotResult.offscreen !== canvasHidden) {
      canvasHidden = shotResult.offscreen;
      canvas.style.visibility = shotResult.offscreen ? "hidden" : "";
    }

    // Too slow at this resolution (sustained > 24 ms frames): step the pixel ratio down once.
    slowFrames =
      rawDt > 0.024 && rawDt < 0.2
        ? slowFrames + 1
        : Math.max(0, slowFrames - 1);
    if (slowFrames > 45 && pixelRatio > 1) {
      pixelRatio = Math.max(1, pixelRatio * 0.75);
      renderer.setPixelRatio(pixelRatio);
      renderer.setSize(width, height, false);
      slowFrames = 0;
    }

    // Sleep when there is nothing to show, or when it is frozen and settled; scroll, input and the
    // console wake it again.
    if (
      now > awakeUntil &&
      shotResult.camSettled &&
      (shotResult.offscreen || (!moving && settled))
    ) {
      stopLoop?.();
    }
  };

  const setRunning = (on: boolean): void => {
    const next = on && shots.length > 0 && !document.hidden;
    if (next === running) {
      return;
    }
    running = next;
    if (next) {
      last = performance.now();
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
    scene.traverse((obj) => {
      disposeObject(obj, THREE);
    });
    glow.dispose();
    scenePass.dispose();
    pipeline.dispose();
    envTarget.dispose();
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

  // The other forms compile in one pass precompile, through three's own scheduler, which yields
  // to the frame loop as it goes. The scene's render list is taken synchronously, so the forms
  // can hide again before the next frame draws.
  const compileTheRest = async (): Promise<void> => {
    if (signal.aborted) {
      return;
    }
    const shown = new Map(
      Object.values(forms).map((entry) => [entry, entry.group.visible])
    );
    for (const entry of shown.keys()) {
      entry.group.visible = true;
    }
    const done = scenePass.compileAsync(renderer);
    for (const [entry, visible] of shown) {
      entry.group.visible = visible;
    }
    await done;
  };

  // ---- Compile: the form on show first, so it appears without waiting for the other twelve, which
  // then compile in the background against the same MSAA MRT target the pass renders to.
  try {
    resize();
    for (const [name, entry] of Object.entries(forms)) {
      entry.group.visible = name === stage.form;
    }
    await scenePass.compileAsync(renderer);
    if (signal.aborted) {
      api.dispose();
      return null;
    }
    applyTheme();
    stage.wake();
    scheduleIdle(() => {
      compileTheRest().catch(logPrecompileError);
    });
    return api;
  } catch (error) {
    api.dispose();
    throw error;
  }
};
