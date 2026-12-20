import { spawn } from "node:child_process";
import { once } from "node:events";
import { mkdirSync, writeFileSync } from "node:fs";
import path from "node:path";
import { setTimeout as sleep } from "node:timers/promises";
import { parseArgs } from "node:util";

import { chromium } from "@playwright/test";
import type { Browser, Page } from "@playwright/test";

// Measures what each sculpture costs to draw, in Chrome on this machine's GPU. Every running site
// given with --url (label=http://host:port) is loaded with ?bench, which turns on three's GPU
// timestamp queries (app/sculpture/stage3d.ts). Form by form, one site draws while the others
// sleep, in alternating order, so clock and thermal drift fall on both alike. By default Chrome
// draws as fast as it can (no vsync), which holds the GPU at full clock: GPU ms per frame are then
// comparable between builds, and frames per second show the whole frame, compositing included.
// --vsync draws at the display rate instead, where GPU ms per second and macOS's own GPU
// utilisation read as the power a visitor pays.
//
//   npm run build && npm run start -- --port 4371
//   npm run bench:sculpture -- --url new=http://127.0.0.1:4371 [--url old=http://127.0.0.1:4372]
//     [--path /plugins/kick-stencil] [--viewport 1512x982@2] [--frames 240] [--rounds 2]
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
  frames: number;
  seconds: number;
  drawCalls: number;
  triangles: number;
  utilisation: number[];
}

const { values } = parseArgs({
  options: {
    forms: { type: "string" },
    frames: { default: "240", type: "string" },
    out: { type: "string" },
    path: { default: "/plugins/kick-stencil", type: "string" },
    rounds: { default: "2", type: "string" },
    settle: { default: "2600", type: "string" },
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

// Each page's stage: pause draws its settled frame and lets the loop sleep.
const setStage = async (
  page: Page,
  form: string | null,
  frozen: boolean
): Promise<void> => {
  await page.evaluate(
    ([nextForm, nextFrozen]) => {
      const bench: unknown = Reflect.get(globalThis, "stageBench");
      const stage: unknown =
        typeof bench === "object" && bench !== null
          ? Reflect.get(bench, "stage")
          : null;
      if (typeof stage !== "object" || stage === null) {
        throw new Error("No stage on this page: is it a build with ?bench?");
      }
      if (nextForm !== null) {
        Reflect.set(stage, "form", nextForm);
      }
      Reflect.set(stage, "frozen", nextFrozen);
      const wake: unknown = Reflect.get(stage, "wake");
      if (typeof wake === "function") {
        Reflect.apply(wake, stage, []);
      }
    },
    [form, frozen] as const
  );
};

// Runs in the page: counts `count` frames of the stage's own loop, resolving three's timestamp
// queries every few frames. A frame's GPU time is its longest pass: on Apple GPUs (Dawn on Metal)
// every pass's timestamps open when the frame's work starts, so a pass reads as the span from
// there to its own end, and summing them would count the frame over and over.
const sampleFrames = async (page: Page, count: number): Promise<Sample> =>
  await page.evaluate(async (target) => {
    const bench: unknown = Reflect.get(globalThis, "stageBench");
    if (typeof bench !== "object" || bench === null) {
      throw new Error("No stageBench");
    }
    const renderer: unknown = Reflect.get(bench, "renderer");
    const cpuMs: unknown = Reflect.get(bench, "cpuMs");
    if (
      typeof renderer !== "object" ||
      renderer === null ||
      !Array.isArray(cpuMs)
    ) {
      throw new Error("stageBench is missing its renderer");
    }
    const readTimestamps = async (): Promise<Map<string, number>> => {
      const fn: unknown = Reflect.get(renderer, "resolveTimestampsAsync");
      if (typeof fn === "function") {
        await Reflect.apply(fn, renderer, ["render"]);
      }
      const backend: unknown = Reflect.get(renderer, "backend");
      const pools: unknown =
        typeof backend === "object" && backend !== null
          ? Reflect.get(backend, "timestampQueryPool")
          : null;
      const pool: unknown =
        typeof pools === "object" && pools !== null
          ? Reflect.get(pools, "render")
          : null;
      const stamps: unknown =
        typeof pool === "object" && pool !== null
          ? Reflect.get(pool, "timestamps")
          : null;
      const byFrame = new Map<string, number>();
      if (stamps instanceof Map) {
        for (const [uid, ms] of stamps) {
          if (typeof uid === "string" && typeof ms === "number") {
            const frame = uid.slice(uid.lastIndexOf(":f") + 2);
            byFrame.set(frame, Math.max(byFrame.get(frame) ?? 0, ms));
          }
        }
      }
      return byFrame;
    };
    // This body runs in the page, where module scope and its helpers are out of reach.
    // oxlint-disable-next-line consistent-function-scoping -- see above
    const nextFrame = async (): Promise<void> => {
      // oxlint-disable-next-line promise/avoid-new -- requestAnimationFrame has no promise form
      await new Promise((resolve) => {
        requestAnimationFrame(resolve);
      });
    };
    await readTimestamps();
    cpuMs.length = 0;
    const gpu: number[] = [];
    const seen = new Set<string>();
    const t0 = performance.now();
    while (cpuMs.length < target) {
      for (let k = 0; k < 6; k += 1) {
        // oxlint-disable-next-line no-await-in-loop -- frames are sequential by nature
        await nextFrame();
      }
      // oxlint-disable-next-line no-await-in-loop -- one resolve at a time, as three requires
      const byFrame = await readTimestamps();
      for (const [frame, ms] of byFrame) {
        if (!seen.has(frame)) {
          seen.add(frame);
          gpu.push(ms);
        }
      }
    }
    const seconds = (performance.now() - t0) / 1000;
    const info: unknown = Reflect.get(renderer, "info");
    const render: unknown =
      typeof info === "object" && info !== null
        ? Reflect.get(info, "render")
        : null;
    const field = (key: string): number => {
      const v: unknown =
        typeof render === "object" && render !== null
          ? Reflect.get(render, key)
          : 0;
      return typeof v === "number" ? v : 0;
    };
    return {
      cpu: cpuMs.filter((v): v is number => typeof v === "number"),
      drawCalls: field("drawCalls"),
      gpu,
      seconds,
      triangles: field("triangles"),
    };
  }, count);

const openSite = async (
  browser: Browser,
  url: string
): Promise<{ page: Page; forms: string[] }> => {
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
  const forms = await page.evaluate(() => {
    const bench: unknown = Reflect.get(globalThis, "stageBench");
    const list: unknown =
      typeof bench === "object" && bench !== null
        ? Reflect.get(bench, "forms")
        : [];
    return Array.isArray(list)
      ? list.filter((f): f is string => typeof f === "string")
      : [];
  });
  return { forms, page };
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
const opened: { label: string; url: string; forms: string[]; page: Page }[] =
  [];
for (const site of sites) {
  // oxlint-disable-next-line no-await-in-loop -- sites load one at a time so their compiles don't overlap
  const { page, forms } = await openSite(browser, site.url);
  // oxlint-disable-next-line no-await-in-loop -- see above
  await setStage(page, null, true);
  opened.push({ ...site, forms, page });
}
// Let every page finish compiling the forms it isn't showing before anything is timed.
await sleep(6000);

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
      await setStage(site.page, form, false);
      // oxlint-disable-next-line no-await-in-loop -- let the form print in and settle
      await sleep(settleMs);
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
      await setStage(site.page, null, true);
      const perSite = results.get(form) ?? new Map<string, FormResult>();
      const prior = perSite.get(site.label);
      perSite.set(site.label, {
        cpu: [...(prior?.cpu ?? []), ...sample.cpu],
        drawCalls: sample.drawCalls,
        frames: (prior?.frames ?? 0) + sample.cpu.length,
        gpu: [...(prior?.gpu ?? []), ...sample.gpu],
        seconds: (prior?.seconds ?? 0) + sample.seconds,
        triangles: sample.triangles,
        utilisation: [...(prior?.utilisation ?? []), ...util],
      });
      results.set(form, perSite);
      console.log(
        `${form.padEnd(11)} ${site.label.padEnd(8)} gpu ${quantile(sample.gpu, 0.5).toFixed(2)} ms  cpu ${quantile(sample.cpu, 0.5).toFixed(2)} ms  ${(sample.cpu.length / sample.seconds).toFixed(0)} fps`
      );
    }
  }
}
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
          fps: r.frames / r.seconds,
          gpuMedianMs: quantile(r.gpu, 0.5),
          gpuMsPerSecond:
            (r.gpu.reduce((a, b) => a + b, 0) / Math.max(1, r.gpu.length)) *
            (r.frames / r.seconds),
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
    ? ` ${((v[0] / (v.at(-1) ?? Number.NaN) - 1) * 100).toFixed(0)}% |`
    : "";
const metric = (
  key: "cpuMedianMs" | "fps" | "gpuMedianMs" | "triangles"
): string => {
  const cell = (x: number): string =>
    key === "triangles" ? x.toFixed(0) : x.toFixed(2);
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
  metric("gpuMedianMs"),
  metric("cpuMedianMs"),
  metric("fps"),
  metric("triangles"),
].join("\n\n");
console.log(`\n${report}`);
if (values.out !== undefined) {
  writeFileSync(
    values.out,
    `${JSON.stringify({ report, summary, viewport: values.viewport, vsync: values.vsync }, null, 2)}\n`
  );
}
