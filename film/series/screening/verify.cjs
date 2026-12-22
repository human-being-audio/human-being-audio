// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Run once at least two drafts are available. A new browser context keeps review notes private.
const { strict: assert } = require("node:assert");
const { readFile } = require("node:fs/promises");
const { resolve } = require("node:path");
const { pathToFileURL } = require("node:url");
const { chromium } = require(
  require.resolve("playwright", {
    paths: [resolve(__dirname, "../../../web")],
  }),
);

async function verify(browser, folder) {
  const page = await browser.newPage({
    viewport: { width: 1440, height: 900 },
  });
  const errors = [];
  page.on("pageerror", (error) => errors.push(error.message));
  page.on("request", (req) => {
    if (/^https?:/.test(req.url())) errors.push(req.url());
  });
  await page.goto(pathToFileURL(resolve(folder, "index.html")).href);
  await page.evaluate(() => document.fonts.ready);
  const movie = page.locator("video");
  const chapter = page.locator("#chapters button");
  const ready = () =>
    page.waitForFunction(() => document.querySelector("video").readyState >= 2);
  const loaded = async (suffix) => {
    await ready();
    assert((await movie.getAttribute("src")).endsWith(suffix), suffix);
    assert(await page.locator("#error").isHidden());
  };
  await loaded("Sessions/kick-stencil.mp4");
  const entries = JSON.parse(await page.locator("#films").textContent());
  const source = (f) => (f.ready ? "Sessions/" : "Current/") + f.slug + ".mp4";
  const drafts = entries.filter((f) => f.ready);
  assert(
    drafts.length >= 2,
    "Run after rendering at least two drafts including Kick Stencil.",
  );
  assert.equal(await page.locator(".entry").count(), 23);
  assert.equal(await chapter.count(), 6);
  assert.equal(await page.locator("#detail").textContent(), drafts[0].prompt);
  assert(
    await page.evaluate(() =>
      [...document.images].every((img) => img.complete && img.naturalWidth > 0),
    ),
  );
  await movie.evaluate((video) => {
    video.textTracks[0].mode = "showing";
  });
  await page.waitForFunction(
    () => document.querySelector("track").readyState === 2,
  );
  assert.equal(await movie.evaluate((v) => v.textTracks[0].cues.length), 2);
  for (const [i, t] of [0, 5.6, 16.8, 28, 39.2, 50.4].entries()) {
    await chapter.nth(i).click();
    assert.equal(await movie.evaluate((v) => v.currentTime), t);
    assert.equal(await chapter.nth(i).getAttribute("aria-current"), "true");
  }
  await page.keyboard.press("2");
  await page.keyboard.press("b");
  await loaded("Current/kick-stencil.mp4");
  assert.equal(await chapter.count(), 0);
  await page.keyboard.press("a");
  await loaded("Sessions/kick-stencil.mp4");
  assert.equal(await movie.evaluate((v) => v.currentTime), 5.6);
  await page.keyboard.press("n");
  await page.keyboard.type("Keep the kick.");
  await page.keyboard.press("Escape");
  await page.keyboard.press("ArrowRight");
  await loaded(source(entries[1]));
  await page.fill("#note", "Keep the snare.");
  await page.reload();
  await loaded(source(entries[1]));
  assert.equal(await page.inputValue("#note"), "Keep the snare.");
  await page.selectOption("#filter", "notes");
  assert.equal(await page.locator(".entry").count(), 2);
  await page.selectOption("#filter", "effects");
  assert.equal(await page.locator(".entry").count(), 11);
  await page.locator(".entry").first().click();
  await loaded(source(entries.find((f) => f.kind === "effects")));
  const download = page.waitForEvent("download");
  await page.click("#export");
  const markdown = await readFile(await (await download).path(), "utf8");
  const cut = await page.locator("#draft").textContent();
  assert(markdown.includes(`[${cut} 0:05.6] Keep the kick.`));
  assert.match(markdown, /Keep the snare\./);
  await page.click("#all");
  await loaded("Sessions/kick-stencil.mp4");
  await page.waitForFunction(
    () => document.querySelector("video").currentTime > 0,
  );
  await movie.evaluate((v) => {
    v.currentTime = v.duration - 0.12;
  });
  await page.waitForFunction(
    (s) => document.querySelector("video").src.endsWith(s),
    source(drafts[1]),
  );
  await loaded(source(drafts[1]));
  await page.click("#all");
  assert(await movie.evaluate((v) => v.paused));
  for (const film of entries) {
    await page.locator(`.entry[data-slug="${film.slug}"]`).click();
    await loaded(source(film));
    assert.equal(await page.locator("h1").textContent(), film.name);
    if (film.ready) {
      await page.click("#current");
      await loaded("Current/" + film.slug + ".mp4");
    }
  }
  for (const [width, height] of [
    [1280, 720],
    [1440, 900],
    [390, 844],
  ]) {
    await page.setViewportSize({ width, height });
    assert(
      await page.evaluate(
        () => document.documentElement.scrollWidth <= window.innerWidth,
      ),
    );
  }
  assert.deepEqual(errors, []);
  console.log(
    "Offline playback, captions, chapter jumps, switching, notes, export, filters, play-all and layout passed.",
  );
}

(async () => {
  const browser = await chromium.launch({ channel: "chrome", headless: true });
  try {
    await verify(browser, process.argv[2]);
  } finally {
    await browser.close();
  }
})();
