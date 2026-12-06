import assert from "node:assert/strict";
import { existsSync, openSync, readSync, closeSync, readFileSync, statSync } from "node:fs";
import { registerHooks } from "node:module";
import path from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import { PRODUCT_SLUGS } from "../lib/catalog.mjs";
import { PRODUCT_MEDIA } from "../lib/media.mjs";

// lib/productImages.mjs statically imports PNGs for next/image; outside the bundler each one
// loads as { src: <its file URL> }, so the test can still check the file exists.
registerHooks({
  load: (url, context, nextLoad) =>
    url.endsWith(".png")
      ? { format: "module", source: `export default ${JSON.stringify({ src: url })};`, shortCircuit: true }
      : nextLoad(url, context),
});
const { PRODUCT_IMAGES } = await import("../lib/productImages.mjs");

const PUBLIC = path.resolve(import.meta.dirname, "../public");
const VIDEO_BUDGET = 12 * 1024 * 1024; // per encode; the page only fetches one, and only on play
const IMAGE_BUDGET = 400 * 1024;
const SCREENSHOT_BUDGET = 2 * 1024 * 1024; // lib/productImages.mjs originals

const file = (src) => path.join(PUBLIC, src);

function head(src, bytes = 32) {
  const fd = openSync(file(src), "r");
  const buf = Buffer.alloc(bytes);
  readSync(fd, buf, 0, bytes, 0);
  closeSync(fd);
  return buf;
}

// Width and height from a WebP's VP8, VP8L or VP8X header.
function webpSize(src) {
  const b = head(src);
  assert.equal(b.toString("ascii", 0, 4), "RIFF", src);
  assert.equal(b.toString("ascii", 8, 12), "WEBP", src);
  const chunk = b.toString("ascii", 12, 16);
  if (chunk === "VP8X") return [1 + b.readUIntLE(24, 3), 1 + b.readUIntLE(27, 3)];
  if (chunk === "VP8L") {
    const bits = b.readUInt32LE(21);
    return [(bits & 0x3fff) + 1, ((bits >> 14) & 0x3fff) + 1];
  }
  assert.equal(chunk, "VP8 ", src);
  return [b.readUInt16LE(26) & 0x3fff, b.readUInt16LE(28) & 0x3fff];
}

// Duration in seconds from an MP4's movie header (mvhd), version 0 or 1.
function mp4Seconds(src) {
  const buf = readFileSync(file(src));
  const i = buf.indexOf("mvhd");
  assert.ok(i > 0, `${src} has no mvhd box`);
  return buf[i + 4] === 1
    ? Number(buf.readBigUInt64BE(i + 28)) / buf.readUInt32BE(i + 24)
    : buf.readUInt32BE(i + 20) / buf.readUInt32BE(i + 16);
}

function* mp4Boxes(buf, start, end) {
  let pos = start;
  while (pos + 8 <= end) {
    let size = buf.readUInt32BE(pos);
    const type = buf.toString("ascii", pos + 4, pos + 8);
    let header = 8;
    if (size === 1) {
      size = Number(buf.readBigUInt64BE(pos + 8));
      header = 16;
    } else if (size === 0) {
      size = end - pos;
    }
    if (size < header || pos + size > end) break;
    yield { type, start: pos + header, end: pos + size };
    pos += size;
  }
}

// Track dimensions (tkhd) and frame rate (mdhd/stts) of an MP4's video track.
function mp4VideoTrack(src) {
  const buf = readFileSync(file(src));
  for (const box of mp4Boxes(buf, 0, buf.length)) {
    if (box.type !== "moov") continue;
    for (const child of mp4Boxes(buf, box.start, box.end)) {
      if (child.type !== "trak") continue;
      let isVideo = false;
      let width = 0;
      let height = 0;
      let timescale = 0;
      let sampleDelta = 0;
      for (const atom of mp4Boxes(buf, child.start, child.end)) {
        if (atom.type === "tkhd") {
          const offset = atom.start + (buf[atom.start] === 1 ? 88 : 76);
          width = buf.readUInt32BE(offset) / 65536;
          height = buf.readUInt32BE(offset + 4) / 65536;
        } else if (atom.type === "mdia") {
          for (const mdia of mp4Boxes(buf, atom.start, atom.end)) {
            if (mdia.type === "hdlr" && buf.toString("ascii", mdia.start + 8, mdia.start + 12) === "vide") {
              isVideo = true;
            } else if (mdia.type === "mdhd") {
              timescale = buf.readUInt32BE(mdia.start + (buf[mdia.start] === 1 ? 20 : 12));
            } else if (mdia.type === "minf") {
              for (const minf of mp4Boxes(buf, mdia.start, mdia.end)) {
                if (minf.type !== "stbl") continue;
                for (const stbl of mp4Boxes(buf, minf.start, minf.end)) {
                  if (stbl.type === "stts" && buf.readUInt32BE(stbl.start + 4) >= 1) {
                    sampleDelta = buf.readUInt32BE(stbl.start + 12);
                  }
                }
              }
            }
          }
        }
      }
      if (isVideo) return { width, height, fps: timescale && sampleDelta ? timescale / sampleDelta : 0 };
    }
  }
  assert.fail(`${src} has no video track`);
}

test("every product media entry points at real, correctly sized, budgeted files", () => {
  for (const [slug, media] of Object.entries(PRODUCT_MEDIA)) {
    assert.ok(PRODUCT_SLUGS.includes(slug), `Unknown product ${slug}`);
    const { video, gallery = [] } = media;
    if (video) {
      assert.ok(video.title && video.badge && video.caption && Number.isInteger(video.seconds) && video.seconds > 0);
      assert.deepEqual(webpSize(video.poster), [video.width, video.height]);
      assert.ok(statSync(file(video.poster)).size <= IMAGE_BUDGET, video.poster);
      assert.deepEqual(
        video.sources.map((s) => path.extname(s.src)),
        [".webm", ".mp4"],
        "WebM first, MP4 as the universal fallback",
      );
      for (const { src, type } of video.sources) {
        assert.ok(src.startsWith(`/media/${slug}/`) && type.startsWith("video/"), src);
        assert.ok(statSync(file(src)).size <= VIDEO_BUDGET, `${src} is over budget`);
      }
      assert.equal(head(video.sources[1].src).toString("ascii", 4, 8), "ftyp");
      const actual = mp4Seconds(video.sources[1].src);
      assert.ok(Math.abs(actual - video.seconds) <= 1, `${slug} says ${video.seconds} s but the MP4 runs ${actual.toFixed(2)} s`);
      const track = mp4VideoTrack(video.sources[1].src);
      assert.deepEqual([video.width, video.height], [1920, 1080], `${slug} demo video metadata must be 1920x1080`);
      assert.deepEqual([track.width, track.height], [1920, 1080], `${slug} MP4 track must be 1920x1080`);
      assert.ok(Math.abs(track.fps - 30) < 0.05, `${slug} MP4 must run at 30 fps (got ${track.fps.toFixed(2)})`);
      assert.deepEqual([...head(video.sources[0].src, 4)], [0x1a, 0x45, 0xdf, 0xa3]); // EBML
    }
    const alts = new Set();
    for (const shot of gallery) {
      assert.ok(shot.src.startsWith(`/media/${slug}/gallery/`), shot.src);
      assert.deepEqual(webpSize(shot.src), [shot.width, shot.height], shot.src);
      // Full views stay Retina-sharp in the 1600 px lightbox; details are 1:1 crops of the interface.
      assert.ok(shot.width >= (shot.detail ? 1920 : 2560), `${shot.src} is too small to stay sharp`);
      assert.ok(statSync(file(shot.src)).size <= IMAGE_BUDGET, shot.src);
      assert.ok(shot.label && shot.alt.length > 40, `${shot.src} needs a label and descriptive alt text`);
      assert.ok(!alts.has(shot.alt), `Duplicate alt text in ${slug}`);
      alts.add(shot.alt);
    }
  }
});

test("every product with a demo ships a 30-60 s video and an eight-shot gallery", () => {
  for (const [slug, { video, gallery }] of Object.entries(PRODUCT_MEDIA)) {
    if (!video) continue;
    assert.ok(video.seconds >= 30 && video.seconds <= 60, slug);
    assert.equal(gallery?.length, 8, slug);
  }
});

test("every product card shows a demo video or a fallback interface screenshot", () => {
  for (const slug of PRODUCT_SLUGS) {
    assert.ok(
      PRODUCT_MEDIA[slug]?.video || PRODUCT_IMAGES[slug],
      `${slug} needs a video in lib/media.mjs or a screenshot in lib/productImages.mjs`,
    );
  }
  for (const [slug, image] of Object.entries(PRODUCT_IMAGES)) {
    assert.ok(PRODUCT_SLUGS.includes(slug), `Unknown product ${slug}`);
    assert.ok(!PRODUCT_MEDIA[slug]?.video, `${slug} has a video, so its screenshot is never shown: drop it`);
    const screenshot = fileURLToPath(image.src);
    assert.ok(existsSync(screenshot), `${slug} screenshot ${image.src} is missing`);
    // next/image decodes the original on every build; a 5K interface PNG compresses to well under this.
    assert.ok(statSync(screenshot).size <= SCREENSHOT_BUDGET, `${slug} screenshot is over budget: recompress it`);
  }
});
