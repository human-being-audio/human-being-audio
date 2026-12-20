import assert from "node:assert/strict";
import {
  closeSync,
  existsSync,
  openSync,
  readFileSync,
  readSync,
  statSync,
} from "node:fs";
import { registerHooks } from "node:module";
import path from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

import {
  EXPERIMENTS,
  isReleasedSlug,
  RELEASED_SLUGS,
  PRODUCTS_BY_SLUG,
} from "../lib/catalog.ts";
import { LAB_MEDIA } from "../lib/lab.ts";
import { PRODUCT_MEDIA } from "../lib/media.ts";
import { ISO_DATETIME_WITH_TIMEZONE } from "../lib/structured-data.ts";

// lib/product-images.ts statically imports PNGs for next/image; outside the bundler each one
// loads as { src: <its file URL> }, so the test can still check the file exists.
registerHooks({
  load: (url, context, nextLoad) =>
    url.endsWith(".png")
      ? {
          format: "module",
          shortCircuit: true,
          source: `export default ${JSON.stringify({ src: url })};`,
        }
      : nextLoad(url, context),
});
const { PRODUCT_IMAGES, cardPicture } =
  await import("../lib/product-images.ts");

const PUBLIC = path.resolve(import.meta.dirname, "../public");
// Per encode; the page only fetches one, and only on play.
const VIDEO_BUDGET = 12 * 1024 * 1024;
const IMAGE_BUDGET = 400 * 1024;
// Originals in lib/product-images.ts.
const SCREENSHOT_BUDGET = 2 * 1024 * 1024;

const file = (src: string): string => path.join(PUBLIC, src);

const head = (src: string, bytes = 32): Buffer => {
  const fd = openSync(file(src), "r");
  const buf = Buffer.alloc(bytes);
  readSync(fd, buf, 0, bytes, 0);
  closeSync(fd);
  return buf;
};

// Width and height from a WebP's VP8, VP8L or VP8X header.
const webpSize = (src: string): [number, number] => {
  const buf = head(src);
  assert.equal(buf.toString("ascii", 0, 4), "RIFF", src);
  assert.equal(buf.toString("ascii", 8, 12), "WEBP", src);
  const chunk = buf.toString("ascii", 12, 16);
  if (chunk === "VP8X") {
    return [1 + buf.readUIntLE(24, 3), 1 + buf.readUIntLE(27, 3)];
  }
  if (chunk === "VP8L") {
    const bits = buf.readUInt32LE(21);
    const width = (bits % 16_384) + 1;
    const height = (Math.floor(bits / 16_384) % 16_384) + 1;
    return [width, height];
  }
  assert.equal(chunk, "VP8 ", src);
  return [buf.readUInt16LE(26) % 16_384, buf.readUInt16LE(28) % 16_384];
};

// Duration in seconds from an MP4's movie header (mvhd), version 0 or 1.
const mp4Seconds = (src: string): number => {
  const buf = readFileSync(file(src));
  const index = buf.indexOf("mvhd");
  assert.ok(index > 0, `${src} has no mvhd box`);
  return buf[index + 4] === 1
    ? Number(buf.readBigUInt64BE(index + 28)) / buf.readUInt32BE(index + 24)
    : buf.readUInt32BE(index + 20) / buf.readUInt32BE(index + 16);
};

interface Mp4Box {
  type: string;
  start: number;
  end: number;
}

const mp4Boxes = (buf: Buffer, start: number, end: number): Mp4Box[] => {
  const boxes: Mp4Box[] = [];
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
    if (size < header || pos + size > end) {
      break;
    }
    boxes.push({ end: pos + size, start: pos + header, type });
    pos += size;
  }
  return boxes;
};

const readSampleDelta = (buf: Buffer, minfBox: Mp4Box): number => {
  for (const stbl of mp4Boxes(buf, minfBox.start, minfBox.end)) {
    if (stbl.type !== "stbl") {
      continue;
    }
    for (const entry of mp4Boxes(buf, stbl.start, stbl.end)) {
      if (entry.type === "stts" && buf.readUInt32BE(entry.start + 4) >= 1) {
        return buf.readUInt32BE(entry.start + 12);
      }
    }
  }
  return 0;
};

const readMdiaInfo = (
  buf: Buffer,
  mdiaBox: Mp4Box
): { isVideo: boolean; timescale: number; sampleDelta: number } => {
  let isVideo = false;
  let timescale = 0;
  let sampleDelta = 0;
  for (const mdia of mp4Boxes(buf, mdiaBox.start, mdiaBox.end)) {
    if (
      mdia.type === "hdlr" &&
      buf.toString("ascii", mdia.start + 8, mdia.start + 12) === "vide"
    ) {
      isVideo = true;
    } else if (mdia.type === "mdhd") {
      timescale = buf.readUInt32BE(
        mdia.start + (buf[mdia.start] === 1 ? 20 : 12)
      );
    } else if (mdia.type === "minf") {
      sampleDelta = readSampleDelta(buf, mdia);
    }
  }
  return { isVideo, sampleDelta, timescale };
};

// Track dimensions (tkhd) and frame rate (mdhd/stts) of an MP4's video track.
const mp4VideoTrack = (
  src: string
): { width: number; height: number; fps: number } => {
  const buf = readFileSync(file(src));
  for (const box of mp4Boxes(buf, 0, buf.length)) {
    if (box.type !== "moov") {
      continue;
    }
    for (const child of mp4Boxes(buf, box.start, box.end)) {
      if (child.type !== "trak") {
        continue;
      }
      let width = 0;
      let height = 0;
      let mdia = { isVideo: false, sampleDelta: 0, timescale: 0 };
      for (const atom of mp4Boxes(buf, child.start, child.end)) {
        if (atom.type === "tkhd") {
          const offset = atom.start + (buf[atom.start] === 1 ? 88 : 76);
          width = buf.readUInt32BE(offset) / 65_536;
          height = buf.readUInt32BE(offset + 4) / 65_536;
        } else if (atom.type === "mdia") {
          mdia = readMdiaInfo(buf, atom);
        }
      }
      if (mdia.isVideo) {
        return {
          fps:
            mdia.timescale > 0 && mdia.sampleDelta > 0
              ? mdia.timescale / mdia.sampleDelta
              : 0,
          height,
          width,
        };
      }
    }
  }
  throw new Error(`${src} has no video track`);
};

void test("every product media entry points at real, correctly sized, budgeted files", () => {
  for (const [slug, media] of Object.entries({
    ...PRODUCT_MEDIA,
    ...LAB_MEDIA,
  })) {
    assert.ok(
      isReleasedSlug(slug) || EXPERIMENTS.some((item) => item.slug === slug),
      `Unknown product ${slug}`
    );
    if (media === undefined) {
      continue;
    }
    const { video, gallery = [] } = media;
    if (video !== undefined) {
      assert.ok(
        video.title.length > 0 &&
          video.badge.length > 0 &&
          video.caption.length > 0 &&
          Number.isInteger(video.seconds) &&
          video.seconds > 0
      );
      assert.deepEqual(webpSize(video.poster), [video.width, video.height]);
      assert.ok(
        statSync(file(video.poster)).size <= IMAGE_BUDGET,
        video.poster
      );
      assert.deepEqual(
        video.sources.map((source) => path.extname(source.src)),
        [".webm", ".mp4"],
        "WebM first, MP4 as the universal fallback"
      );
      for (const { src, type } of video.sources) {
        assert.ok(
          src.startsWith(`/media/${slug}/`) && type.startsWith("video/"),
          src
        );
        assert.ok(
          statSync(file(src)).size <= VIDEO_BUDGET,
          `${src} is over budget`
        );
      }
      const [webmSource, mp4Source] = video.sources;
      assert.ok(webmSource !== undefined && mp4Source !== undefined);
      assert.equal(head(mp4Source.src).toString("ascii", 4, 8), "ftyp");
      const actual = mp4Seconds(mp4Source.src);
      assert.ok(
        Math.abs(actual - video.seconds) <= 1,
        `${slug} says ${video.seconds} s but the MP4 runs ${actual.toFixed(2)} s`
      );
      const track = mp4VideoTrack(mp4Source.src);
      assert.deepEqual(
        [video.width, video.height],
        [1920, 1080],
        `${slug} demo video metadata must be 1920x1080`
      );
      assert.deepEqual(
        [track.width, track.height],
        [1920, 1080],
        `${slug} MP4 track must be 1920x1080`
      );
      assert.ok(
        Math.abs(track.fps - 30) < 0.05,
        `${slug} MP4 must run at 30 fps (got ${track.fps.toFixed(2)})`
      );
      // EBML magic bytes for WebM.
      assert.deepEqual([...head(webmSource.src, 4)], [0x1a, 0x45, 0xdf, 0xa3]);
    }
    const alts = new Set<string>();
    for (const shot of gallery) {
      assert.ok(shot.src.startsWith(`/media/${slug}/gallery/`), shot.src);
      assert.deepEqual(webpSize(shot.src), [shot.width, shot.height], shot.src);
      // Full views stay Retina-sharp in the 1600 px lightbox; details are 1:1 crops of the interface.
      const catalogueWidth = shot.detail === true ? 1920 : 2560;
      assert.ok(
        shot.width >= (slug in LAB_MEDIA ? 1600 : catalogueWidth),
        `${shot.src} is too small to stay sharp`
      );
      assert.ok(statSync(file(shot.src)).size <= IMAGE_BUDGET, shot.src);
      assert.ok(
        shot.label.length > 0 && shot.alt.length > 40,
        `${shot.src} needs a label and descriptive alt text`
      );
      assert.ok(!alts.has(shot.alt), `Duplicate alt text in ${slug}`);
      alts.add(shot.alt);
    }
  }
});

void test("Product Sessions have matching titles, poster descriptions and English captions", () => {
  const lengths = new Map<string, number>([
    ["livecut-redux", 89],
    ["hba-3x12", 88],
    ["afterbar", 58],
  ]);
  for (const slug of RELEASED_SLUGS) {
    const video = PRODUCT_MEDIA[slug]?.video;
    if (video === undefined) {
      continue;
    }
    const { name } = PRODUCTS_BY_SLUG[slug];
    assert.equal(video.title, `${name} · Product Sessions`);
    assert.equal(video.seconds, lengths.get(slug) ?? 56, slug);
    assert.match(video.uploadDate, ISO_DATETIME_WITH_TIMEZONE, slug);
    assert.ok(video.posterAlt.includes(name), slug);
    assert.notEqual(video.posterAlt, PRODUCTS_BY_SLUG[slug].alt, slug);
    assert.equal(video.captions, `/media/${slug}/${slug}-demo.vtt`);
    const captions = readFileSync(file(video.captions), "utf-8");
    assert.match(captions, /^WEBVTT\s/u, slug);
    assert.match(captions, /\d{2}:\d{2}:\d{2}\.\d{3} --> /u, slug);
    assert.match(captions, /Human Being Audio/u, slug);
  }
});

void test("every product with a demo ships a short video and an eight-shot gallery", () => {
  for (const [slug, media] of Object.entries({
    ...PRODUCT_MEDIA,
    ...LAB_MEDIA,
  })) {
    if (media?.video === undefined) {
      continue;
    }
    assert.ok(
      media.video.seconds >= 30 &&
        media.video.seconds <=
          (slug === "livecut-redux" || slug === "hba-3x12" ? 90 : 60),
      slug
    );
    assert.equal(media.gallery?.length, 8, slug);
  }
});

void test("catalogue cards show the editor independently of the film poster", () => {
  for (const slug of RELEASED_SLUGS) {
    const video = PRODUCT_MEDIA[slug]?.video;
    if (!video) {
      continue;
    }
    const card = cardPicture(slug);
    assert.equal(card.src, `/media/${slug}/${slug}-card.webp`);
    assert.deepEqual(webpSize(card.src), [card.width, card.height]);
    assert.ok(statSync(file(card.src)).size <= IMAGE_BUDGET, card.src);
    assert.notDeepEqual(
      readFileSync(file(card.src)),
      readFileSync(file(video.poster)),
      `Use an editor still for ${slug}, leaving the titled poster on its product page`
    );
  }
});

void test("every product page shows a demo video or a standalone interface screenshot", () => {
  for (const slug of RELEASED_SLUGS) {
    assert.ok(
      PRODUCT_MEDIA[slug]?.video !== undefined ||
        PRODUCT_IMAGES[slug] !== undefined,
      `${slug} needs a video in lib/media.ts or a screenshot in lib/product-images.ts`
    );
  }
  for (const [slug, image] of Object.entries(PRODUCT_IMAGES)) {
    assert.ok(isReleasedSlug(slug), `Unknown product ${slug}`);
    if (image === undefined) {
      continue;
    }
    assert.ok(
      PRODUCT_MEDIA[slug]?.video === undefined,
      `${slug} has a video, so its screenshot is never shown: drop it`
    );
    const screenshot = fileURLToPath(image.src);
    assert.ok(
      existsSync(screenshot),
      `${slug} screenshot ${image.src} is missing`
    );
    // next/image decodes the original on every build; a 5K interface PNG compresses to well under this.
    assert.ok(
      statSync(screenshot).size <= SCREENSHOT_BUDGET,
      `${slug} screenshot is over budget: recompress it`
    );
  }
});
