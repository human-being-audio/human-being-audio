// The site-wide Three.js stage: WebGPU (WebGL 2 with ?webgl or where WebGPU is missing), MRT
// emissive bloom, and a camera that stands the sculpture on whichever [data-shot] element of the
// page is in view, the way drei's <View> tracks DOM elements. One full-viewport canvas lives for
// the whole visit; pages only change the shots it follows.
import { oklchToLinearSrgb } from "../../lib/color.mjs";
import { FORM_BUILDERS } from "./forms/index.js";

export async function hasHardwareGraphics() {
  try {
    const adapter = await navigator.gpu?.requestAdapter();
    if (adapter) {
      const info = adapter.info;
      return !/swiftshader|llvmpipe|software/i.test([info?.architecture, info?.description, info?.device].join(" "));
    }
  } catch {
    // Fall through to the WebGL 2 probe
  }
  const probe = document.createElement("canvas").getContext("webgl2", { failIfMajorPerformanceCaveat: true });
  if (!probe) return false;
  const debug = probe.getExtension("WEBGL_debug_renderer_info");
  const name = debug ? probe.getParameter(debug.UNMASKED_RENDERER_WEBGL) : "";
  probe.getExtension("WEBGL_lose_context")?.loseContext();
  return !/swiftshader|llvmpipe|software/i.test(name);
}

// Every form fits a sphere this wide (world units); the camera frames it to the shot's size.
const SCULPT = 3.1;
const MAX_PIXEL_RATIO = 2;

export async function startStage({ root, stage, reducedMotion, signal }) {
  const [THREE, TSL, { bloom }, { RoomEnvironment }, { RoundedBoxGeometry }] = await Promise.all([
    import("three/webgpu"),
    import("three/tsl"),
    import("three/addons/tsl/display/BloomNode.js"),
    import("three/addons/environments/RoomEnvironment.js"),
    import("three/addons/geometries/RoundedBoxGeometry.js"),
  ]);
  const { Fn, uniform, float, vec3, vec4, cos, abs, max, clamp, pow, dot, exp, smoothstep, step, floor, mx_noise_float } = TSL;
  const { rotate, positionGeometry, positionWorld, normalView, positionViewDirection, pass, mrt, output, emissive, TWO_PI } = TSL;

  const canvas = document.getElementById("stage-canvas");
  const host = document.getElementById("stage");
  if (signal.aborted || !canvas || !host) return null;

  const forceWebGL = new URLSearchParams(location.search).has("webgl");
  const renderer = new THREE.WebGPURenderer({ canvas, antialias: true, alpha: true, forceWebGL });
  await renderer.init();
  if (signal.aborted) {
    renderer.dispose();
    return null;
  }
  let pixelRatio = Math.min(devicePixelRatio, MAX_PIXEL_RATIO);
  renderer.setPixelRatio(pixelRatio);
  renderer.setClearColor(0x000000, 0);
  renderer.toneMapping = THREE.NeutralToneMapping;
  const isWebGPU = Boolean(renderer.backend?.isWebGPUBackend);

  const scene = new THREE.Scene();
  const camera = new THREE.PerspectiveCamera(30, 1, 0.1, 100);
  const pmrem = new THREE.PMREMGenerator(renderer);
  const roomEnv = new RoomEnvironment();
  const envTarget = pmrem.fromScene(roomEnv, 0.035);
  scene.environment = envTarget.texture;
  roomEnv.dispose();
  pmrem.dispose();
  const key = new THREE.DirectionalLight(0xffffff, 1.5);
  key.position.set(3, 4, 5);
  const rim = new THREE.DirectionalLight(0xffffff, 1.4);
  rim.position.set(-4, 1.5, -3);
  const fill = new THREE.DirectionalLight(0xffffff, 0.35);
  fill.position.set(-2, -3, 4);
  scene.add(key, rim, fill);

  // ---- Shared uniforms: the console's macros, the bar clock, the drag springs, the hit.
  const U = {
    time: uniform(0),
    bars: uniform(0),
    slice: uniform(stage.macros.slice),
    formant: uniform(stage.macros.formant),
    open: uniform(stage.macros.open),
    chaos: uniform(stage.macros.chaos),
    twist: uniform(0),
    squash: uniform(0),
    hit: uniform(0),
    swell: uniform(0),
    seed: uniform(stage.seed),
  };

  // ---- Helpers every form shares (see forms/index.js for the contract).
  const spectrum = Fn(([t]) => vec3(0.5).add(vec3(0.5).mul(cos(TWO_PI.mul(vec3(t).add(vec3(0.0, 0.33, 0.67)))))));
  const fresnel = Fn(() => pow(float(1).sub(abs(dot(normalView, positionViewDirection))), 3));
  const seedInt = floor(U.seed.mul(4096));
  const deform = Fn(([p]) => {
    const q = rotate(p, vec3(0, U.twist.mul(p.y), 0));
    return q.mul(vec3(float(1).sub(U.squash.mul(0.45)), float(1).add(U.squash), float(1).sub(U.squash.mul(0.45))));
  });

  // A form prints in from the floor up as `presence` goes 0 → 1, and out from the top down, with a
  // thin bright seam where it is being made. Alpha to coverage turns the cut into MSAA-smoothed
  // coverage instead of a ragged alpha-test edge.
  const printIn = (material, presence) => {
    const height = positionWorld.y.mul(0.31).add(0.5);
    const grain = mx_noise_float(positionWorld.mul(3.2)).mul(0.035);
    const front = presence.mul(1.32).sub(0.16);
    const d = height.add(grain).sub(front);
    material.opacityNode = float(1).sub(smoothstep(-0.006, 0.006, d));
    material.alphaTest = 0.5;
    material.alphaToCoverage = true;
    return exp(d.div(0.022).pow(2).negate()).mul(step(presence, 0.995));
  };

  const filmThickness = (lo, hi) =>
    TSL.mix(float(lo), float(hi), clamp(U.formant.mul(0.65).add(mx_noise_float(positionWorld.mul(1.4)).mul(0.35).add(0.2)), 0, 1));

  const glassMaterial = (opts = {}) =>
    new THREE.MeshPhysicalNodeMaterial({
      color: 0xe8e6f4,
      metalness: 0.9,
      roughness: 0.14,
      clearcoat: 1,
      clearcoatRoughness: 0.06,
      iridescence: 0.85,
      iridescenceIOR: 1.6,
      ...opts,
    });
  const wireMaterial = (glow, opacity) => {
    const m = new THREE.MeshStandardNodeMaterial({ wireframe: true, transparent: true, depthWrite: false, roughness: 1, metalness: 0 });
    m.colorNode = vec3(0);
    m.emissiveNode = glow.mul(opacity).mul(0.9);
    m.opacityNode = opacity;
    return m;
  };

  const forms = {};
  for (const [name, build] of Object.entries(FORM_BUILDERS)) {
    const solid = uniform(0);
    const wire = uniform(0);
    const accent = uniform(new THREE.Color());
    const group = new THREE.Group();
    const wireOpacity = wire.mul(float(1).sub(solid.mul(0.9))).add(U.swell.mul(0.05).mul(solid));
    const kit = {
      THREE,
      TSL,
      U,
      stage,
      group,
      solid,
      wire,
      wireOpacity,
      accent,
      addons: { RoundedBoxGeometry },
      helpers: { spectrum, fresnel, seedInt, deform, printIn, filmThickness, glassMaterial, wireMaterial },
    };
    const update = build(kit) ?? (() => {});
    group.visible = false;
    scene.add(group);
    forms[name] = { group, solid, wire, accent, update, s: 0, w: 0 };
  }

  // ---- Floor: a polar grid and a soft contact shadow that ground the sculpture.
  const gridColor = uniform(new THREE.Color());
  const shadowStrength = uniform(0.3);
  const floor_ = new THREE.Group();
  floor_.position.y = -1.6;
  {
    const pts = [];
    for (let r = 1; r <= 5; r++) {
      for (let i = 0; i < 192; i++) {
        const a0 = (i / 192) * Math.PI * 2;
        const a1 = ((i + 1) / 192) * Math.PI * 2;
        const R = r * 0.5;
        pts.push(Math.cos(a0) * R, 0, Math.sin(a0) * R, Math.cos(a1) * R, 0, Math.sin(a1) * R);
      }
    }
    for (let i = 0; i < 24; i++) {
      const a = (i / 24) * Math.PI * 2;
      pts.push(Math.cos(a) * 0.5, 0, Math.sin(a) * 0.5, Math.cos(a) * 2.5, 0, Math.sin(a) * 2.5);
    }
    const g = new THREE.BufferGeometry();
    g.setAttribute("position", new THREE.Float32BufferAttribute(pts, 3));
    const lm = new THREE.LineBasicNodeMaterial({ transparent: true, depthWrite: false });
    lm.colorNode = gridColor;
    lm.opacityNode = float(0.2).mul(float(1).sub(smoothstep(0.4, 2.5, TSL.length(positionGeometry.xz))));
    const shadow = new THREE.Mesh(
      new THREE.CircleGeometry(2.4, 96).rotateX(-Math.PI / 2),
      new THREE.MeshBasicNodeMaterial({ transparent: true, depthWrite: false, color: 0x07060d }),
    );
    shadow.material.opacityNode = pow(float(1).sub(smoothstep(0, 2.2, TSL.length(positionGeometry.xz))), 2.2).mul(shadowStrength);
    shadow.position.y = -0.002;
    floor_.add(shadow, new THREE.LineSegments(g, lm));
  }
  scene.add(floor_);

  // ---- Post: the scene into an MSAA MRT pass, bloom only what glows (the emissive target).
  const scenePass = pass(scene, camera);
  const mrtNode = mrt({ output, emissive: vec4(emissive, output.a) });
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

  const dark = matchMedia("(prefers-color-scheme: dark)");
  const applyTheme = () => {
    glow.strength.value = dark.matches ? 0.85 : 0.42;
    gridColor.value.set(dark.matches ? 0xc9c6e0 : 0x2b2840);
    shadowStrength.value = dark.matches ? 0.55 : 0.22;
    scene.environmentIntensity = dark.matches ? 0.9 : 1.05;
    host.style.setProperty("--stage-light", dark.matches ? "22%" : "26%");
    stage.wake();
  };
  dark.addEventListener("change", applyTheme, { signal });

  // ---- Size: the canvas is the viewport.
  let W = 1;
  let H = 1;
  const resize = () => {
    W = Math.max(1, host.clientWidth);
    H = Math.max(1, host.clientHeight);
    renderer.setSize(W, H, false);
    camera.aspect = W / H;
    camera.updateProjectionMatrix();
    glideUntil = performance.now() + 300;
    stage.wake();
  };
  const stageRO = new ResizeObserver(resize);
  stageRO.observe(host);

  // ---- Shots: read live from the DOM each frame the stage runs (it only runs while something moves).
  let shots = [];
  let glideUntil = 0;
  const shotOf = (el) => ({
    el,
    trigger: el.closest("section, header, article") ?? el,
    zoom: Number(el.dataset.zoom) || 1,
    az: Number(el.dataset.az) || 0,
    elv: Number(el.dataset.elv ?? 0.14),
  });
  function setShots(elements) {
    shots = elements.map(shotOf);
    glideUntil = performance.now() + 1400;
    if (!shots.length) root.dataset.stage = "idle";
    else if (!firstFrame) root.dataset.stage = "live";
    stage.wake();
  }
  const place = (shot) => {
    const r = shot.el.getBoundingClientRect();
    return { x: r.left + r.width / 2, y: r.top + r.height / 2, size: Math.max(120, Math.min(r.width, r.height)) };
  };
  const target = { dist: 8, az: 0, elv: 0.14, x: 0, y: 0, size: 300 };
  const shotTarget = () => {
    // A shot the layout hides at this width (display: none) has no box to stand on.
    const live = shots.filter((s) => s.el.checkVisibility());
    if (!live.length) return null;
    const mid = innerHeight * 0.5;
    const tops = live.map((s) => s.trigger.getBoundingClientRect().top);
    let i = 0;
    for (let k = 0; k < live.length; k++) if (tops[k] <= mid) i = k;
    const j = Math.min(i + 1, live.length - 1);
    // Hold on shot i; hand over to the next as its section rises from the bottom of the viewport
    // to the middle.
    const t = i === j ? 0 : THREE.MathUtils.smootherstep(innerHeight - tops[j], 0, innerHeight - mid);
    const a = place(live[i]);
    const b = t > 0 ? place(live[j]) : a;
    const lerp = THREE.MathUtils.lerp;
    target.size = lerp(a.size, b.size, t);
    target.x = lerp(a.x, b.x, t);
    target.y = lerp(a.y, b.y, t);
    target.az = lerp(live[i].az, live[j].az, t);
    target.elv = lerp(live[i].elv, live[j].elv, t);
    const zoom = lerp(live[i].zoom, live[j].zoom, t);
    target.dist = ((SCULPT * H) / (target.size * 2 * Math.tan(THREE.MathUtils.degToRad(camera.fov / 2)))) * zoom;
    return target;
  };
  addEventListener("scroll", () => stage.wake(), { passive: true, signal });

  // ---- Input: pointer parallax, and drag-to-twist springs on the page's grab zones.
  const pointer = { x: 0, y: 0, sx: 0, sy: 0 };
  addEventListener(
    "pointermove",
    (e) => {
      pointer.x = (e.clientX / innerWidth) * 2 - 1;
      pointer.y = (e.clientY / innerHeight) * 2 - 1;
      if (!stage.frozen && shots.length) stage.wake();
    },
    { passive: true, signal },
  );
  const spring = { twist: 0, tv: 0, squash: 0, sv: 0, tTarget: 0, sTarget: 0 };
  function bindGrab(zones, zoneSignal) {
    for (const zone of zones) {
      let start = null;
      zone.addEventListener(
        "pointerdown",
        (e) => {
          start = { x: e.clientX, y: e.clientY, t: performance.now(), id: e.pointerId };
          stage.wake();
        },
        { signal: zoneSignal },
      );
      zone.addEventListener(
        "pointermove",
        (e) => {
          if (!start || e.pointerId !== start.id) return;
          const dx = e.clientX - start.x;
          const dy = e.clientY - start.y;
          if (Math.abs(dx) > 6 && !zone.hasPointerCapture(e.pointerId)) zone.setPointerCapture(e.pointerId);
          spring.tTarget = Math.max(-2.6, Math.min(2.6, dx / 140));
          spring.sTarget = e.pointerType === "touch" ? 0 : Math.max(-0.35, Math.min(0.35, -dy / 600));
          stage.wake();
        },
        { signal: zoneSignal },
      );
      const end = (e) => {
        if (!start || e.pointerId !== start.id) return;
        if (Math.hypot(e.clientX - start.x, e.clientY - start.y) < 6 && performance.now() - start.t < 400) stage.hit = 1;
        start = null;
        spring.tTarget = 0;
        spring.sTarget = 0;
        stage.wake();
      };
      zone.addEventListener("pointerup", end, { signal: zoneSignal });
      zone.addEventListener("pointercancel", end, { signal: zoneSignal });
    }
  }

  // ---- The frame loop. It sleeps whenever nothing moves: frozen, settled and not scrolling.
  const accentColor = new THREE.Color();
  const cam = { dist: 8, az: 0, elv: 0.14, x: 0, y: 0 };
  let running = false;
  let last = performance.now();
  let simTime = 0;
  let idleAz = 0;
  let awakeUntil = 0;
  let firstFrame = true;
  let slowFrames = 0;
  let canvasHidden = false;
  const lightPos = { x: "", y: "" };
  const damp = (cur, to, rate, dt) => cur + (to - cur) * (1 - Math.exp(-rate * dt));

  function frame() {
    const now = performance.now();
    const rawDt = (now - last) / 1000;
    const dt = Math.min(0.05, rawDt);
    last = now;
    const moving = !stage.frozen;
    const still = reducedMotion.matches;
    if (moving) simTime += dt;

    for (const k of ["slice", "formant", "open", "chaos"]) U[k].value = damp(U[k].value, stage.macros[k], 10, dt);
    U.seed.value = stage.seed;
    U.time.value = simTime;
    if (moving) U.bars.value += (dt * (stage.bpm || 120)) / 240;
    U.swell.value = moving ? 0.5 - 0.5 * Math.cos(Math.PI * U.bars.value) : 0;
    stage.hit = Math.max(0, stage.hit - dt * 3.2);
    U.hit.value = stage.hit ** 2;

    spring.tv += ((spring.tTarget - spring.twist) * 38 - spring.tv * 8.5) * dt;
    spring.twist += spring.tv * dt;
    spring.sv += ((spring.sTarget - spring.squash) * 46 - spring.sv * 9) * dt;
    spring.squash += spring.sv * dt;
    U.twist.value = spring.twist;
    U.squash.value = spring.squash;

    let settled = Math.abs(spring.tv) < 1e-3 && Math.abs(spring.twist - spring.tTarget) < 1e-3 && stage.hit === 0;
    for (const [name, P] of Object.entries(forms)) {
      const on = name === stage.form;
      if (still || firstFrame) {
        P.w = on ? 1 : 0;
        P.s = on ? 1 : 0;
      } else {
        P.w = damp(P.w, on ? 1 : 0, on ? 7 : 5, dt);
        P.s = damp(P.s, on && P.w > 0.55 ? 1 : 0, on ? 2.2 : 4.5, dt);
      }
      P.wire.value = P.w;
      P.solid.value = P.s;
      P.group.visible = P.w > 0.003 || P.s > 0.003;
      P.group.scale.setScalar(0.92 + 0.08 * P.s);
      if (P.group.visible) P.update(dt, moving);
      settled &&= Math.abs(P.w - (on ? 1 : 0)) < 0.002 && Math.abs(P.s - (on ? 1 : 0)) < 0.002;
    }
    accentColor.setRGB(...oklchToLinearSrgb(0.78, 0.16, stage.hue), THREE.LinearSRGBColorSpace);
    for (const P of Object.values(forms)) P.accent.value.lerp(accentColor, 1 - Math.exp(-6 * dt));
    rim.color.lerp(accentColor, 1 - Math.exp(-4 * dt));

    const t = shotTarget();
    let offscreen = true;
    let camSettled = true;
    if (t) {
      const motionOK = moving && !still;
      pointer.sx = damp(pointer.sx, motionOK ? pointer.x : 0, 4, dt);
      pointer.sy = damp(pointer.sy, motionOK ? pointer.y : 0, 4, dt);
      if (motionOK) idleAz += dt * 0.05;
      // Between pages the camera glides to the new shot; while scrolling it tracks the page exactly.
      const k = still || firstFrame || now > glideUntil ? 1 : 1 - Math.exp(-4.5 * dt);
      cam.dist += (t.dist - cam.dist) * k;
      cam.az += (t.az - cam.az) * k;
      cam.elv += (t.elv - cam.elv) * k;
      cam.x += (t.x - cam.x) * k;
      cam.y += (t.y - cam.y) * k;
      const az = cam.az + idleAz + pointer.sx * 0.18;
      const elv = cam.elv + pointer.sy * 0.08;
      camera.position.set(Math.sin(az) * Math.cos(elv) * cam.dist, Math.sin(elv) * cam.dist, Math.cos(az) * Math.cos(elv) * cam.dist);
      camera.lookAt(0, 0, 0);
      camera.setViewOffset(W, H, W / 2 - cam.x, H / 2 - cam.y, W, H);
      const lx = `${((cam.x / W) * 100).toFixed(1)}%`;
      const ly = `${((cam.y / H) * 100).toFixed(1)}%`;
      if (lx !== lightPos.x) host.style.setProperty("--stage-x", (lightPos.x = lx));
      if (ly !== lightPos.y) host.style.setProperty("--stage-y", (lightPos.y = ly));
      camSettled = Math.abs(t.x - cam.x) < 0.5 && Math.abs(t.y - cam.y) < 0.5 && Math.abs(t.dist - cam.dist) < 0.01;
      // Off screen: nothing to draw until the page scrolls it back.
      offscreen = cam.y + t.size < 0 || cam.y - t.size > H;
      if (!offscreen) {
        // A background precompile (compileTheRest) holds the pass's target and MRT between its
        // awaits, because three builds each shader against them; the frame borrows the renderer
        // and hands them back.
        const heldTarget = renderer.getRenderTarget();
        const heldMRT = renderer.getMRT();
        renderer.setRenderTarget(null);
        renderer.setMRT(null);
        pipeline.render();
        renderer.setRenderTarget(heldTarget);
        renderer.setMRT(heldMRT);
      }
      if (firstFrame) {
        firstFrame = false;
        root.dataset.stage = "live";
      }
    }
    // The canvas keeps the last frame it was given, so a shot that leaves the screen in one frame
    // (End, a hash link) would stand behind the page while the loop sleeps: hide the canvas instead.
    if (offscreen !== canvasHidden) {
      canvasHidden = offscreen;
      canvas.style.visibility = offscreen ? "hidden" : "";
    }

    // Too slow at this resolution (sustained > 24 ms frames): step the pixel ratio down once.
    slowFrames = rawDt > 0.024 && rawDt < 0.2 ? slowFrames + 1 : Math.max(0, slowFrames - 1);
    if (slowFrames > 45 && pixelRatio > 1) {
      pixelRatio = Math.max(1, pixelRatio * 0.75);
      renderer.setPixelRatio(pixelRatio);
      renderer.setSize(W, H, false);
      slowFrames = 0;
    }

    // Sleep when there is nothing to show, or when it is frozen and settled; scroll, input and the
    // console wake it again.
    if (now > awakeUntil && camSettled && (offscreen || (!moving && settled))) setRunning(false);
  }

  function setRunning(on) {
    on = on && shots.length > 0 && !document.hidden;
    if (on === running) return;
    running = on;
    if (on) last = performance.now();
    renderer.setAnimationLoop(on ? frame : null);
  }
  stage.wake = () => {
    awakeUntil = performance.now() + 400;
    setRunning(true);
  };
  document.addEventListener("visibilitychange", () => (document.hidden ? setRunning(false) : stage.wake()), { signal });

  const api = { backend: isWebGPU ? "WebGPU" : "WebGL 2", setShots, bindGrab, dispose: null, onLost: null };
  const lose = () => {
    setRunning(false);
    shots = [];
    root.dataset.stage = "fallback";
    api.onLost?.();
  };
  canvas.addEventListener("webglcontextlost", (e) => (e.preventDefault(), lose()), { signal });
  renderer.onDeviceLost = lose;

  api.dispose = () => {
    setRunning(false);
    stageRO.disconnect();
    scene.traverse((obj) => {
      obj.geometry?.dispose?.();
      if (Array.isArray(obj.material)) obj.material.forEach((m) => m?.dispose?.());
      else obj.material?.dispose?.();
    });
    glow.dispose?.();
    scenePass.dispose?.();
    pipeline.dispose?.();
    envTarget.dispose();
    renderer.dispose();
  };

  // ---- Compile: the form on show first, so it appears without waiting for the other twelve, which
  // then compile in the background against the same MSAA MRT target the pass renders to.
  try {
    resize();
    for (const [name, P] of Object.entries(forms)) P.group.visible = name === stage.form;
    await scenePass.compileAsync(renderer);
    if (signal.aborted) {
      api.dispose();
      return null;
    }
    applyTheme();
    stage.wake();
    compileTheRest();
    return api;
  } catch (err) {
    api.dispose();
    throw err;
  }

  // The other forms compile in one pass precompile, through three's own scheduler, which yields
  // to the frame loop as it goes. The scene's render list is taken synchronously, so the forms
  // can hide again before the next frame draws.
  async function compileTheRest() {
    await new Promise((resolve) => (window.requestIdleCallback ?? setTimeout)(resolve, { timeout: 600 }));
    if (signal.aborted) return;
    const shown = new Map(Object.values(forms).map((P) => [P, P.group.visible]));
    for (const P of shown.keys()) P.group.visible = true;
    const done = scenePass.compileAsync(renderer);
    for (const [P, visible] of shown) P.group.visible = visible;
    try {
      await done;
    } catch (err) {
      console.warn("[stage] precompile", err);
    }
  }
}
