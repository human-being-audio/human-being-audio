// Hoberman linkage sphere cursor — decorative canvas trailing mouse/pen pointers, sleeping when idle.

type Vec3 = readonly [number, number, number];
type HobermanMode = "free" | "grab" | "hidden" | "over";

interface HobermanHandle {
  destroy: () => void;
}

interface HobermanState {
  x: number;
  y: number;
  vx: number;
  vy: number;
  px: number;
  py: number;
  R: number;
  rv: number;
  open: number;
  ov: number;
  ax: number;
  ay: number;
  az: number;
  hue: number;
  hueTarget: number;
  alpha: number;
  squeeze: number;
  target: Element | null;
  mode: HobermanMode;
  seen: boolean;
  lastMove: number;
}

const SIZE = 180;
const HALF = SIZE / 2;
const RING_SEGMENTS = 10;
const PHI = (1 + Math.sqrt(5)) / 2;
const CLICKABLE =
  'a[href], button:not(:disabled), summary, label, [role="button"], input[type="range"], select';
const HIDE_OVER =
  'input[type="search"], input[type="text"], textarea, [data-vowel-pad], dialog';

const norm = (v: Vec3): Vec3 => {
  const len = Math.hypot(v[0], v[1], v[2]);
  return [v[0] / len, v[1] / len, v[2] / len];
};

const cross = (a: Vec3, b: Vec3): Vec3 => [
  a[1] * b[2] - a[2] * b[1],
  a[2] * b[0] - a[0] * b[2],
  a[0] * b[1] - a[1] * b[0],
];

const buildRings = (): readonly (readonly Vec3[])[] => {
  const axes: readonly Vec3[] = [
    [0, 1, PHI],
    [0, 1, -PHI],
    [1, PHI, 0],
    [1, -PHI, 0],
    [PHI, 0, 1],
    [-PHI, 0, 1],
  ];
  return axes.map((axis) => {
    const n = norm(axis);
    const ref: Vec3 = Math.abs(n[0]) < 0.9 ? [1, 0, 0] : [0, 1, 0];
    const u = norm(cross(n, ref));
    const v = cross(n, u);
    return Array.from({ length: RING_SEGMENTS }, (_, i): Vec3 => {
      const t = (i / RING_SEGMENTS) * Math.PI * 2;
      const ct = Math.cos(t);
      const st = Math.sin(t);
      return [
        u[0] * ct + v[0] * st,
        u[1] * ct + v[1] * st,
        u[2] * ct + v[2] * st,
      ];
    });
  });
};

const hueOf = (el: Element | null): number => {
  const scope = el?.closest('[style*="--hue"]') ?? null;
  if (scope === null) {
    return 285;
  }
  const raw = getComputedStyle(scope).getPropertyValue("--hue").trim();
  if (raw.length === 0) {
    return 285;
  }
  const parsed = Number(raw);
  return Number.isFinite(parsed) ? parsed : 285;
};

const createHoberman = (): HobermanHandle | null => {
  const canvas = document.createElement("canvas");
  canvas.className = "hoberman";
  canvas.setAttribute("aria-hidden", "true");
  const rawDpr = globalThis.devicePixelRatio;
  const dpr = Math.min(2, rawDpr > 0 ? rawDpr : 1);
  const pixelSize = Math.round(SIZE * dpr);
  canvas.width = pixelSize;
  canvas.height = pixelSize;
  document.body.append(canvas);
  const ctx = canvas.getContext("2d");
  if (ctx === null) {
    canvas.remove();
    return null;
  }
  ctx.scale(dpr, dpr);
  ctx.lineCap = "round";

  const rings = buildRings();
  const dark = globalThis.matchMedia("(prefers-color-scheme: dark)");
  const s: HobermanState = {
    R: 10,
    alpha: 0,
    ax: 0.5,
    ay: 0,
    az: 0,
    hue: 285,
    hueTarget: 285,
    lastMove: 0,
    mode: "free",
    open: 0.1,
    ov: 0,
    px: globalThis.innerWidth / 2,
    py: globalThis.innerHeight / 2,
    rv: 0,
    seen: false,
    squeeze: 1,
    target: null,
    vx: 0,
    vy: 0,
    x: globalThis.innerWidth / 2,
    y: globalThis.innerHeight / 2,
  };
  let raf = 0;
  let last = performance.now();

  const draw = (): void => {
    ctx.clearRect(0, 0, SIZE, SIZE);
    if (s.alpha < 0.01) {
      return;
    }
    const open = Math.min(1.2, Math.max(0, s.open));
    const radius = Math.max(4, s.R);
    const d = radius * (0.5 - 0.42 * Math.min(1, open));
    const cx = Math.cos(s.ax);
    const sx = Math.sin(s.ax);
    const cy = Math.cos(s.ay);
    const sy = Math.sin(s.ay);
    const cz = Math.cos(s.az);
    const sz = Math.sin(s.az);
    const rot = ([x, y, z]: Vec3): Vec3 => {
      const rx = x * cy + z * sy;
      let rz = -x * sy + z * cy;
      const ry = y * cx - rz * sx;
      rz = y * sx + rz * cx;
      return [rx * cz - ry * sz, rx * sz + ry * cz, rz];
    };
    const focal = 260;
    const proj = (v: Vec3, r: number): Vec3 => {
      const [x, y, z] = rot(v);
      const k = focal / (focal - z * r);
      return [HALF + x * r * k, HALF + y * r * k, z];
    };
    const lightness = dark.matches ? 0.82 : 0.55;
    ctx.lineWidth = 1.15;
    for (const [k, ring] of rings.entries()) {
      const hue = (s.hue + k * 24) % 360;
      for (let i = 0; i < RING_SEGMENTS; i += 1) {
        const a = ring[i];
        const b = ring[(i + 1) % RING_SEGMENTS];
        const p1 = proj(a, radius + d);
        const p2 = proj(b, radius - d);
        const p3 = proj(a, radius - d);
        const p4 = proj(b, radius + d);
        const depth = (p1[2] + p2[2] + 1) / 2;
        ctx.strokeStyle = `oklch(${lightness} 0.15 ${hue.toFixed(0)} / ${(s.alpha * (0.18 + 0.82 * depth)).toFixed(3)})`;
        ctx.beginPath();
        ctx.moveTo(p1[0], p1[1]);
        ctx.lineTo(p2[0], p2[1]);
        ctx.moveTo(p3[0], p3[1]);
        ctx.lineTo(p4[0], p4[1]);
        ctx.stroke();
        if (depth > 0.55) {
          ctx.fillStyle = ctx.strokeStyle;
          ctx.fillRect(p1[0] - 1, p1[1] - 1, 2, 2);
        }
      }
    }
  };

  const tick = (now: number): void => {
    raf = 0;
    const dt = Math.min(0.04, (now - last) / 1000);
    last = now;

    let tx = s.px;
    let ty = s.py;
    let targetR = 10;
    let openT = 0.12;
    if (s.mode === "over" && s.target !== null && s.target.isConnected) {
      const r = s.target.getBoundingClientRect();
      if (r.width < 340 && r.height < 140) {
        tx += (r.left + r.width / 2 - tx) * 0.28;
        ty += (r.top + r.height / 2 - ty) * 0.28;
      }
      targetR = Math.min(
        48,
        Math.max(22, Math.min(r.width, r.height) * 0.62 + 6)
      );
      openT = 1;
    } else if (s.mode === "grab") {
      targetR = 56;
      openT = 0.85;
    }
    let alphaT = 0;
    if (s.seen && s.mode !== "hidden") {
      alphaT = s.mode === "over" ? 0.7 : 1;
    }

    s.vx += ((tx - s.x) * 210 - s.vx * 24) * dt;
    s.x += s.vx * dt;
    s.vy += ((ty - s.y) * 210 - s.vy * 24) * dt;
    s.y += s.vy * dt;
    s.rv += ((targetR * s.squeeze - s.R) * 170 - s.rv * 15) * dt;
    s.R += s.rv * dt;
    s.ov += ((openT * s.squeeze - s.open) * 120 - s.ov * 13) * dt;
    s.open += s.ov * dt;
    s.alpha += (alphaT - s.alpha) * (1 - Math.exp(-10 * dt));
    s.hue +=
      (((s.hueTarget - s.hue + 540) % 360) - 180) * (1 - Math.exp(-6 * dt));
    const speed = Math.hypot(s.vx, s.vy);
    s.ay +=
      dt *
      (0.35 + Math.min(speed, 2500) * 0.0012 + (s.mode === "grab" ? 0.8 : 0));
    s.ax += (0.45 + s.vy * 0.0008 - s.ax) * (1 - Math.exp(-4 * dt));
    s.az += (-s.vx * 0.0006 - s.az) * (1 - Math.exp(-4 * dt));

    draw();
    canvas.style.transform = `translate3d(${(s.x - HALF).toFixed(1)}px, ${(s.y - HALF).toFixed(1)}px, 0)`;

    const settled =
      speed < 2 &&
      Math.abs(s.rv) < 0.05 &&
      Math.abs(s.ov) < 0.01 &&
      Math.abs(s.alpha - alphaT) < 0.01;
    if (!(settled && now - s.lastMove > 1400)) {
      raf = globalThis.requestAnimationFrame(tick);
    }
  };

  const wake = (): void => {
    if (raf === 0 && !document.hidden) {
      last = performance.now();
      raf = globalThis.requestAnimationFrame(tick);
    }
  };

  const onMove = (e: PointerEvent): void => {
    if (e.pointerType === "touch") {
      return;
    }
    if (s.seen && e.clientX === s.px && e.clientY === s.py) {
      return;
    }
    s.px = e.clientX;
    s.py = e.clientY;
    s.lastMove = performance.now();
    if (!s.seen) {
      s.x = s.px;
      s.y = s.py;
      s.seen = true;
    }
    wake();
  };

  const onOver = (e: PointerEvent): void => {
    if (!(e.target instanceof Element)) {
      return;
    }
    const el = e.target;
    if (el.closest(HIDE_OVER) !== null) {
      s.mode = "hidden";
      s.target = null;
    } else if (el.closest("[data-grab]") === null) {
      const hit = el.closest(CLICKABLE);
      s.mode = hit === null ? "free" : "over";
      s.target = hit;
    } else {
      s.mode = "grab";
      s.target = null;
    }
    s.hueTarget = hueOf(s.target ?? el);
    wake();
  };

  const onDown = (): void => {
    s.squeeze = 0.55;
    wake();
  };

  const onUp = (): void => {
    s.squeeze = 1;
    wake();
  };

  const onLeave = (): void => {
    s.mode = "hidden";
    wake();
  };

  globalThis.addEventListener("pointermove", onMove, { passive: true });
  globalThis.addEventListener("pointerover", onOver, { passive: true });
  globalThis.addEventListener("pointerdown", onDown, { passive: true });
  globalThis.addEventListener("pointerup", onUp, { passive: true });
  document.documentElement.addEventListener("pointerleave", onLeave);
  globalThis.addEventListener("blur", onLeave);

  return {
    destroy: () => {
      globalThis.cancelAnimationFrame(raf);
      globalThis.removeEventListener("pointermove", onMove);
      globalThis.removeEventListener("pointerover", onOver);
      globalThis.removeEventListener("pointerdown", onDown);
      globalThis.removeEventListener("pointerup", onUp);
      document.documentElement.removeEventListener("pointerleave", onLeave);
      globalThis.removeEventListener("blur", onLeave);
      canvas.remove();
    },
  };
};

export const startHoberman = (
  reducedMotion: MediaQueryList,
  signal: AbortSignal
): (() => void) => {
  const fine = globalThis.matchMedia("(hover: hover) and (pointer: fine)");
  const forced = globalThis.matchMedia("(forced-colors: active)");
  let toy: HobermanHandle | null = null;
  const sync = (): void => {
    const want = fine.matches && !reducedMotion.matches && !forced.matches;
    if (want && toy === null) {
      toy = createHoberman();
    } else if (!want && toy !== null) {
      toy.destroy();
      toy = null;
    }
  };
  for (const mq of [fine, forced, reducedMotion]) {
    mq.addEventListener("change", sync, { signal });
  }
  sync();
  return () => {
    toy?.destroy();
    toy = null;
  };
};
