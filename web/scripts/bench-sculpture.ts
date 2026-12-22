import { spawn } from "node:child_process";
import { once } from "node:events";
import { mkdirSync, writeFileSync } from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";
import { parseArgs } from "node:util";

import { chromium } from "@playwright/test";
import type { Browser, Page } from "@playwright/test";

// Measures what each sculpture costs to draw, in Chrome on this machine's GPU. Every running site
// given with --url (label=http://host:port) is loaded with ?bench, which has the stage time its
// frames with three's GPUTimer (app/sculpture/stage3d.ts). Form by form, one site draws while the
// others sleep, in alternating order, so clock and thermal drift fall on both alike. By default
// Chrome draws as fast as it can (no vsync), which holds the GPU at full clock: ms per frame is then
// what a frame costs, CPU, GPU and compositing together, and compares between builds. GPU ms is the
// timer's span, which holds the frames queued ahead of it too, so read it with --vsync, where
// macOS's own GPU utilisation reads as the power a visitor pays.
//
// It also names every pipeline built while a frame waited for it once the stage was live. Shaders a
// visitor's GPU has never seen take it half a second there, so a form should have none: the stage
// compiles them ahead (compileSkin and compileCasters in stage3d.ts).
//
//   npm run build && npm run start -- --port 4371
//   npm run bench:sculpture -- --url new=http://127.0.0.1:4371 [--url old=http://127.0.0.1:4372]
//     [--path /plugins/kick-stencil] [--viewport 1512x982@2] [--frames 200] [--rounds 3]
//     [--forms helix,tube] [--vsync] [--out bench.json] [--shots dir]

interface Sample {
  readonly cpu: number[];
  readonly gpu: number[];
  readonly seconds: number;
  readonly drawCalls: number;
  readonly triangles: number;
}

interface FormResult {
  gpu: number[];
  cpu: number[];
  // Each round's mean, whose median is the form's.
  frameMs: number[];
  drawCalls: number;
  triangles: number;
  utilisation: number[];
}

const { values } = parseArgs({
  options: {
    forms: { type: "string" },
    frames: { default: "200", type: "string" },
    out: { type: "string" },
    path: { default: "/plugins/kick-stencil", type: "string" },
    rounds: { default: "3", type: "string" },
    settle: { default: "250", type: "string" },
    shots: { type: "string" },
    url: { multiple: true, type: "string" },
    viewport: { default: "1512x982@2", type: "string" },
    vsync: { default: false, type: "boolean" },
  },
});

const sites = (values.url ?? []).map((entry, i) => {
  const eq = entry.indexOf("=");
  return eq > 0
    ? { label: entry.slice(0, eq), url: entry.slice(eq + 1) }
    : { label: `site${i + 1}`, url: entry };
});
if (sites.length === 0) {
  throw new Error("Give at least one --url label=http://host:port");
}
const viewportMatch = /^(?<vw>\d+)x(?<vh>\d+)@(?<dpr>[\d.]+)$/u.exec(
  values.viewport
)?.groups;
if (viewportMatch === undefined) {
  throw new Error("--viewport is WIDTHxHEIGHT@DPR, e.g. 1512x982@2");
}
const { vw, vh, dpr } = viewportMatch;
const frames = Number(values.frames);
const rounds = Number(values.rounds);
const settleMs = Number(values.settle);

const quantile = (xs: readonly number[], q: number): number => {
  if (xs.length === 0) {
    return Number.NaN;
  }
  const sorted = xs.toSorted((a, b) => a - b);
  return sorted[Math.min(sorted.length - 1, Math.floor(q * sorted.length))];
};

const figure = (x: number, digits = 2): string =>
  Number.isNaN(x) ? "–" : x.toFixed(digits);

// macOS keeps the GPU's own busy figure in the IOAccelerator registry; readable without sudo.
const gpuUtilisation = async (): Promise<number | null> => {
  if (process.platform !== "darwin") {
    return null;
  }
  const ioreg = spawn("ioreg", [
    "-r",
    "-d",
    "1",
    "-w",
    "0",
    "-c",
    "IOAccelerator",
  ]);
  let stdout = "";
  ioreg.stdout.setEncoding("utf-8");
  ioreg.stdout.on("data", (chunk: string) => {
    stdout += chunk;
  });
  await once(ioreg, "close");
  const util = /"Device Utilization %"=(?<util>\d+)/u.exec(stdout)?.groups
    ?.util;
  return util === undefined ? null : Number(util);
};

// The stage as ?bench hands it over (stage3d.ts). What is optional is missing from builds up to
// three r187, which hold every form from the start: they are timed too, as the old side of a
// comparison, once a form has printed in, and leave their GPU column empty.
interface StageBench {
  readonly cpuMs: number[];
  readonly entries?: ReadonlyMap<string, { s: number; w: number }>;
  readonly forms: readonly string[];
  readonly gpuMs?: number[];
  readonly load?: (form: string) => Promise<void>;
  readonly renderer: {
    readonly info: {
      readonly render: {
        readonly drawCalls: number;
        readonly triangles: number;
      };
    };
  };
  readonly stage: { form: string | null; frozen: boolean; wake: () => void };
}
declare global {
  var stageBench: StageBench;
  // The labels of the pipelines built as a frame waited.
  var stalls: string[];
}

// What a build that holds every form needs: a form's print-in, and all their shaders compiled.
const PRINT_IN_MS = 2600;
const COMPILE_ALL_MS = 6000;

// Stands a form on the page's stage, finished rather than printing in where the build can.
const showForm = async (page: Page, form: string): Promise<void> => {
  await page.evaluate(async (name) => {
    const { entries, load, stage } = globalThis.stageBench;
    stage.form = name;
    stage.frozen = false;
    await load?.(name);
    for (const [each, entry] of entries ?? []) {
      entry.w = each === name ? 1 : 0;
      entry.s = entry.w;
    }
    stage.wake();
  }, form);
};

// Its settled frame drawn, a page's loop sleeps.
const pause = async (page: Page): Promise<void> => {
  await page.evaluate(() => {
    const { stage } = globalThis.stageBench;
    stage.frozen = true;
    stage.wake();
  });
};

// Counts `count` frames of the stage's own loop.
const sampleFrames = async (page: Page, count: number): Promise<Sample> =>
  await page.evaluate(async (target) => {
    const { cpuMs, gpuMs, renderer } = globalThis.stageBench;
    cpuMs.length = 0;
    if (gpuMs !== undefined) {
      gpuMs.length = 0;
    }
    const t0 = performance.now();
    while (cpuMs.length < target) {
      // oxlint-disable-next-line no-await-in-loop, promise/avoid-new -- frames come one at a time, and requestAnimationFrame has no promise form
      await new Promise((resolve) => {
        requestAnimationFrame(resolve);
      });
    }
    const { drawCalls, triangles } = renderer.info.render;
    return {
      cpu: [...cpuMs],
      drawCalls,
      gpu: [...(gpuMs ?? [])],
      seconds: (performance.now() - t0) / 1000,
      triangles,
    };
  }, count);

const openSite = async (
  browser: Browser,
  url: string
): Promise<{ page: Page; forms: string[]; loads: boolean }> => {
  const context = await browser.newContext({
    deviceScaleFactor: Number(dpr),
    viewport: { height: Number(vh), width: Number(vw) },
  });
  const page = await context.newPage();
  page.on("console", (msg) => {
    if (
      (msg.type() === "error" || msg.type() === "warning") &&
      !msg.text().includes("/_next/hmr")
    ) {
      console.warn(`[${url}] ${msg.text()}`);
    }
  });
  await page.addInitScript(() => {
    globalThis.stalls = [];
    if (Reflect.has(globalThis, "GPUDevice")) {
      GPUDevice.prototype.createRenderPipeline = new Proxy(
        // oxlint-disable-next-line typescript/unbound-method -- the proxy calls it on the device it was called on
        GPUDevice.prototype.createRenderPipeline,
        {
          apply: (build, device, args: [GPURenderPipelineDescriptor]) => {
            globalThis.stalls.push(args[0].label ?? "unnamed");
            return Reflect.apply(build, device, args);
          },
        }
      );
    }
  });
  const target = new URL(values.path, url);
  target.searchParams.set("bench", "");
  await page.goto(target.href);
  try {
    await page.waitForFunction(
      () => Reflect.has(globalThis, "stageBench"),
      undefined,
      { timeout: 90_000 }
    );
  } catch (error) {
    // The page says which backend it got, or why it fell back.
    const status = await page
      .locator("[data-backend]")
      .first()
      .textContent({ timeout: 1000 })
      .catch(() => null);
    throw new Error(
      `${target.href}: stage did not start (${status ?? "no status"})`,
      { cause: error }
    );
  }
  const { forms, loads } = await page.evaluate(() => ({
    forms: [...globalThis.stageBench.forms],
    loads: globalThis.stageBench.load !== undefined,
  }));
  return { forms, loads, page };
};

const browser = await chromium.launch({
  args: [
    "--enable-webgpu-developer-features",
    ...(values.vsync
      ? []
      : ["--disable-gpu-vsync", "--disable-frame-rate-limit"]),
  ],
  channel: "chrome",
  headless: true,
});
const opened: {
  label: string;
  url: string;
  forms: string[];
  loads: boolean;
  page: Page;
}[] = [];
for (const site of sites) {
  // oxlint-disable-next-line no-await-in-loop -- sites load one at a time so their compiles don't overlap
  const { page, forms, loads } = await openSite(browser, site.url);
  // oxlint-disable-next-line no-await-in-loop -- see above
  await pause(page);
  opened.push({ ...site, forms, loads, page });
}
// Let every page finish what it loads after its first frame before anything is timed.
await sleep(opened.every((site) => site.loads) ? 2000 : COMPILE_ALL_MS);
await Promise.all(
  opened.map(async ({ page }) => {
    await page.evaluate(() => {
      globalThis.stalls.length = 0;
    });
  })
);

const wanted = values.forms?.split(",").map((f) => f.trim());
const forms = (opened[0]?.forms ?? []).filter(
  (f) =>
    (wanted === undefined || wanted.includes(f)) &&
    opened.every((site) => site.forms.includes(f))
);
const results = new Map<string, Map<string, FormResult>>();
if (values.shots !== undefined) {
  mkdirSync(values.shots, { recursive: true });
}

for (let round = 0; round < rounds; round += 1) {
  for (const [fi, form] of forms.entries()) {
    const order = (round + fi) % 2 === 0 ? opened : opened.toReversed();
    for (const site of order) {
      // oxlint-disable-next-line no-await-in-loop -- one site draws at a time, by design
      await showForm(site.page, form);
      // oxlint-disable-next-line no-await-in-loop -- let the settled frame's pipelines land
      await sleep(site.loads ? settleMs : Math.max(settleMs, PRINT_IN_MS));
      const util: number[] = [];
      const sampling = new AbortController();
      const poll = (async () => {
        while (!sampling.signal.aborted) {
          // oxlint-disable-next-line no-await-in-loop -- a poll, one reading at a time
          const u = await gpuUtilisation();
          if (u !== null) {
            util.push(u);
          }
          // oxlint-disable-next-line no-await-in-loop -- see above
          await sleep(250);
        }
      })();
      // oxlint-disable-next-line no-await-in-loop -- see above
      const sample = await sampleFrames(site.page, frames);
      sampling.abort();
      // oxlint-disable-next-line no-await-in-loop -- see above
      await poll;
      if (values.shots !== undefined && round === 0) {
        // oxlint-disable-next-line no-await-in-loop -- see above
        const box = await site.page
          .locator("[data-shot]")
          .first()
          .boundingBox();
        if (box !== null) {
          const pad = box.width * 0.2;
          // oxlint-disable-next-line no-await-in-loop -- see above
          await site.page.screenshot({
            clip: {
              height: box.height + pad * 2,
              width: box.width + pad * 2,
              x: Math.max(0, box.x - pad),
              y: Math.max(0, box.y - pad),
            },
            path: path.join(values.shots, `${form}-${site.label}.png`),
          });
        }
      }
      // oxlint-disable-next-line no-await-in-loop -- see above
      await pause(site.page);
      const perSite = results.get(form) ?? new Map<string, FormResult>();
      const prior = perSite.get(site.label);
      perSite.set(site.label, {
        cpu: [...(prior?.cpu ?? []), ...sample.cpu],
        drawCalls: sample.drawCalls,
        frameMs: [
          ...(prior?.frameMs ?? []),
          (sample.seconds * 1000) / sample.cpu.length,
        ],
        gpu: [...(prior?.gpu ?? []), ...sample.gpu],
        triangles: sample.triangles,
        utilisation: [...(prior?.utilisation ?? []), ...util],
      });
      results.set(form, perSite);
      console.log(
        `${form.padEnd(11)} ${site.label.padEnd(8)} ${figure((sample.seconds * 1000) / sample.cpu.length)} ms a frame  gpu ${figure(quantile(sample.gpu, 0.5))} ms  cpu ${figure(quantile(sample.cpu, 0.5))} ms`
      );
    }
  }
}
const stalls = await Promise.all(
  opened.map(async ({ label, page }) => ({
    label,
    pipelines: await page.evaluate(() => globalThis.stalls),
  }))
);
await browser.close();

const summary = forms.map((form) => {
  const perSite = results.get(form) ?? new Map<string, FormResult>();
  return {
    form,
    sites: Object.fromEntries(
      [...perSite].map(([label, r]) => [
        label,
        {
          cpuMedianMs: quantile(r.cpu, 0.5),
          drawCalls: r.drawCalls,
          frameMs: quantile(r.frameMs, 0.5),
          gpuMedianMs: quantile(r.gpu, 0.5),
          gpuP90Ms: quantile(r.gpu, 0.9),
          triangles: r.triangles,
          utilisationPct: quantile(r.utilisation, 0.5),
        },
      ])
    ),
  };
});

const labels = opened.map((s) => s.label);
// Δ: the first site against the last (--url new=… --url old=… reads as new against old).
const change = (v: readonly number[]): string =>
  labels.length > 1
    ? ` ${figure((v[0] / (v.at(-1) ?? Number.NaN) - 1) * 100, 0)}% |`
    : "";
const metric = (
  key: "cpuMedianMs" | "frameMs" | "gpuMedianMs" | "triangles"
): string => {
  const cell = (x: number): string => figure(x, key === "triangles" ? 0 : 2);
  const head = `| form | ${labels.join(" | ")} |${labels.length > 1 ? ` Δ ${labels[0]} vs ${labels.at(-1) ?? ""} |` : ""}`;
  const rule = `|---|${labels.map(() => "---:").join("|")}|${labels.length > 1 ? "---:|" : ""}`;
  const rows = summary.map(({ form, sites: s }) => {
    const v = labels.map((l) => s[l]?.[key] ?? Number.NaN);
    return `| ${form} | ${v.map(cell).join(" | ")} |${change(v)}`;
  });
  const means = labels.map(
    (l) =>
      summary.reduce((a, { sites: s }) => a + (s[l]?.[key] ?? 0), 0) /
      Math.max(1, summary.length)
  );
  return [
    `### ${key}`,
    head,
    rule,
    ...rows,
    `| **mean** | ${means.map(cell).join(" | ")} |${change(means)}`,
  ].join("\n");
};
const report = [
  `Viewport ${values.viewport}, ${values.vsync ? "vsync" : "unthrottled"}, ${String(rounds)} rounds × ${String(frames)} frames, page ${values.path}`,
  metric("frameMs"),
  metric("gpuMedianMs"),
  metric("cpuMedianMs"),
  metric("triangles"),
  ...stalls.map(
    ({ label, pipelines }) =>
      `${label}: ${String(pipelines.length)} pipelines built as a frame waited${pipelines.length > 0 ? ` (${[...new Set(pipelines)].join(", ")})` : ""}`
  ),
].join("\n\n");
console.log(`\n${report}`);
if (values.out !== undefined) {
  writeFileSync(
    values.out,
    `${JSON.stringify({ report, stalls, summary, viewport: values.viewport, vsync: values.vsync }, null, 2)}\n`
  );
}
