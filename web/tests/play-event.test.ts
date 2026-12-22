import assert from "node:assert/strict";
import { test } from "node:test";

import {
  dispatchPlay,
  getPlayEventSlug,
  onPlay,
  PLAY_EVENT,
} from "../lib/play-event.ts";

void test("an announcement carries the player's slug as { slug } on hba:showcase-play", () => {
  const page = new EventTarget();
  const seen: unknown[] = [];
  page.addEventListener(PLAY_EVENT, (event) => {
    assert.ok(event instanceof CustomEvent);
    seen.push(event.detail);
  });
  dispatchPlay("pole-field", page);
  assert.equal(PLAY_EVENT, "hba:showcase-play");
  assert.deepEqual(seen, [{ slug: "pole-field" }]);
});

void test("the guard reads a slug only from an announcement shaped as one", () => {
  assert.equal(
    getPlayEventSlug(
      new CustomEvent(PLAY_EVENT, { detail: { slug: "kick-stencil:video" } })
    ),
    "kick-stencil:video"
  );
  for (const event of [
    new Event(PLAY_EVENT),
    new CustomEvent(PLAY_EVENT),
    new CustomEvent(PLAY_EVENT, { detail: "kick-stencil" }),
    new CustomEvent(PLAY_EVENT, { detail: null }),
    new CustomEvent(PLAY_EVENT, { detail: { slug: 7 } }),
    new CustomEvent(PLAY_EVENT, { detail: { name: "kick-stencil" } }),
  ]) {
    assert.equal(getPlayEventSlug(event), undefined);
  }
});

void test("every listener hears each announcement's slug until it stops listening", () => {
  const page = new EventTarget();
  const heard: (string | undefined)[] = [];
  const stop = onPlay((slug) => {
    heard.push(slug);
  }, page);
  dispatchPlay("blind-corner", page);
  page.dispatchEvent(new CustomEvent(PLAY_EVENT, { detail: "foreign" }));
  stop();
  dispatchPlay("kick-stencil", page);
  assert.deepEqual(heard, ["blind-corner", undefined]);
});
