import { expect, test } from "@playwright/test";
import type { Page } from "@playwright/test";

import { relatedProducts } from "../../lib/collections.ts";

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === "object" && value !== null;

// The form the page asks for, and those that stand on the stage (?bench hands the stage over).
const readStage = async (
  page: Page
): Promise<{ asked: string; standing: string[] } | null> => {
  const read: unknown = await page.evaluate(() => {
    const bench: unknown = Reflect.get(globalThis, "stageBench");
    if (typeof bench !== "object" || bench === null) {
      return null;
    }
    const stage: unknown = Reflect.get(bench, "stage");
    const entries: unknown = Reflect.get(bench, "entries");
    if (
      typeof stage !== "object" ||
      stage === null ||
      !(entries instanceof Map)
    ) {
      return null;
    }
    const standing = [...entries]
      .filter(([, entry]) => Reflect.get(entry, "s") === 1)
      .map(([name]) => String(name));
    return { asked: String(Reflect.get(stage, "form")), standing };
  });
  return isRecord(read) &&
    typeof read.asked === "string" &&
    Array.isArray(read.standing)
    ? { asked: read.asked, standing: read.standing.map(String) }
    : null;
};

test("with reduced motion, every page's own sculpture stands on its stage", async ({
  page,
}) => {
  test.skip(
    (page.viewportSize()?.width ?? 0) < 768,
    "A compact screen loads no 3D."
  );
  // A software renderer takes ten seconds over each form on a laptop.
  test.setTimeout(180_000);
  await page.emulateMedia({ reducedMotion: "reduce" });
  // CI draws in software, which the site turns down; a stage at rest draws few enough frames for it.
  await page.addInitScript(() => {
    const gl = WebGL2RenderingContext.prototype;
    Reflect.set(
      gl,
      "getExtension",
      new Proxy(Reflect.get(gl, "getExtension"), {
        apply: (get, context, [name]): unknown =>
          name === "WEBGL_debug_renderer_info"
            ? null
            : Reflect.apply(get, context, [name]),
      })
    );
    const canvas = HTMLCanvasElement.prototype;
    Reflect.set(
      canvas,
      "getContext",
      new Proxy(Reflect.get(canvas, "getContext"), {
        apply: (get, element, [kind, options]): unknown =>
          Reflect.apply(get, element, [
            kind,
            { ...options, failIfMajorPerformanceCaveat: false },
          ]),
      })
    );
  });

  await page.goto("/plugins/livecut-redux?bench&webgl");
  await expect(page.locator("html")).toHaveAttribute("data-stage", "live", {
    timeout: 90_000,
  });
  await expect
    .poll(async () => await readStage(page), { timeout: 60_000 })
    .toEqual({ asked: "monoliths", standing: ["monoliths"] });

  // The next page's form loads after the camera has come to rest.
  const [next] = relatedProducts("livecut-redux");
  if (next === undefined) {
    throw new Error("Livecut Redux's page has no related plug-in to go to");
  }
  const { form, slug } = next.product;
  await page.locator(`.related a[href="/plugins/${slug}"]`).first().click();
  await expect(page).toHaveURL(new RegExp(`/plugins/${slug}$`, "u"));
  await expect
    .poll(async () => await readStage(page), { timeout: 60_000 })
    .toEqual({ asked: form, standing: [form] });
});
