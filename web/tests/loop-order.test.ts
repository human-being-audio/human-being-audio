import assert from "node:assert/strict";
import { test } from "node:test";
import { setImmediate as settled } from "node:timers/promises";

import { startLoopOrder } from "../lib/loop-order.ts";
import type { Hearing, Levels, LoopStatus } from "../lib/loop-order.ts";

const TRACKS = ["mix", "a", "b", "c", "d"];

// A player whose files arrive when the test says so. `heard` is the last thing it was told to sound.
const rig = (first: Hearing, held: readonly string[] = []) => {
  const waiting = new Map<string, PromiseWithResolvers<string>>();
  const asked: string[] = [];
  const joined: string[] = [];
  const statuses: LoopStatus[] = [];
  const now: { errors: number; heard: Levels } = { errors: 0, heard: {} };
  const loaded = new Map(held.map((id) => [id, `${id}.flac`]));
  const order = startLoopOrder(
    {
      join: (id, sound) => {
        assert.equal(sound, `${id}.flac`);
        joined.push(id);
      },
      load: async (id) => {
        asked.push(id);
        const file = Promise.withResolvers<string>();
        waiting.set(id, file);
        return await file.promise;
      },
      loaded,
      onError: () => {
        now.errors += 1;
      },
      onStatus: (status) => {
        statuses.push(status);
      },
      setLevels: (levels) => {
        for (const id of Object.keys(levels)) {
          assert.ok(joined.includes(id), `${id} is heard before it joined`);
        }
        now.heard = levels;
      },
      tracks: TRACKS,
    },
    first
  );
  return {
    ...order,
    arrive: async (...ids: readonly string[]) => {
      for (const id of ids) {
        waiting.get(id)?.resolve(`${id}.flac`);
      }
      await settled();
    },
    asked,
    fail: async (id: string) => {
      waiting.get(id)?.reject(new Error("offline"));
      await settled();
    },
    joined,
    loaded,
    now,
    statuses,
  };
};

void test("the track heard first loads alone and sounds before any other is asked for", async () => {
  const player = rig({ levels: { b: 0.9 } });
  assert.deepEqual(player.asked, ["b"]);
  assert.deepEqual(player.statuses, ["loading"]);

  await player.arrive("b");
  assert.deepEqual(player.now.heard, { b: 0.9 });
  assert.deepEqual(player.statuses, ["loading", "playing"]);
  assert.deepEqual(player.asked, ["b", "mix", "a"]);
});

void test("the rest load two at a time and join as they arrive, without a change in what is heard", async () => {
  const player = rig({ levels: { b: 0.9 } });
  await player.arrive("b");
  await player.arrive("a");
  assert.deepEqual(player.asked, ["b", "mix", "a", "c"]);
  await player.arrive("mix", "c");
  assert.deepEqual(player.asked, ["b", "mix", "a", "c", "d"]);
  await player.arrive("d");
  assert.deepEqual(player.joined, ["b", "a", "mix", "c", "d"]);
  assert.deepEqual(player.now.heard, { b: 0.9 });
  assert.deepEqual(player.statuses, ["loading", "playing"]);
});

void test("a track chosen before it has loaded is asked for at once, and nothing else sounds in its name", async () => {
  const player = rig({ levels: { a: 0.9 } });
  await player.arrive("a");
  assert.deepEqual(player.asked, ["a", "mix", "b"]);

  player.hear({ levels: { d: 0.9 } });
  assert.deepEqual(player.asked, ["a", "mix", "b", "d"]);
  assert.deepEqual(player.now.heard, {});
  assert.equal(player.statuses.at(-1), "loading");

  await player.arrive("d");
  assert.deepEqual(player.now.heard, { d: 0.9 });
  assert.equal(player.statuses.at(-1), "playing");
});

void test("a track that has loaded is heard the moment it is chosen", async () => {
  const player = rig({ levels: { a: 0.9 } });
  await player.arrive("a");
  await player.arrive("mix", "b");
  player.hear({ levels: { b: 0.9 } });
  assert.deepEqual(player.now.heard, { b: 0.9 });
  assert.deepEqual(player.statuses, ["loading", "playing"]);
});

void test("tracks heard together start together", async () => {
  const player = rig({ levels: { a: 0.7, d: 0.7 } });
  assert.deepEqual(player.asked, ["a", "d"]);
  await player.arrive("a");
  assert.deepEqual(player.now.heard, {});
  assert.deepEqual(player.joined, []);
  await player.arrive("d");
  assert.deepEqual(player.now.heard, { a: 0.7, d: 0.7 });
});

void test("a stand-in loads first and is heard until every track it stands in for has loaded", async () => {
  const player = rig({ levels: { a: 0.9, b: 0.9 }, standIn: { mix: 0.9 } });
  assert.deepEqual(player.asked, ["mix"]);
  await player.arrive("mix");
  assert.deepEqual(player.now.heard, { mix: 0.9 });
  assert.equal(player.statuses.at(-1), "standing-in");
  assert.deepEqual(player.asked, ["mix", "a", "b"]);

  await player.arrive("a");
  assert.deepEqual(player.now.heard, { mix: 0.9 });
  await player.arrive("b");
  assert.deepEqual(player.now.heard, { a: 0.9, b: 0.9 });
  assert.equal(player.statuses.at(-1), "playing");
});

void test("a blind pair is silent until both have loaded, so a wait never says which one is playing", async () => {
  const player = rig({ levels: { a: 0.9 } });
  await player.arrive("a");
  player.hear({ levels: { a: 0.9 }, together: ["a", "d"] });
  assert.deepEqual(player.now.heard, {});
  assert.equal(player.statuses.at(-1), "loading");
  assert.ok(player.asked.includes("d"));

  await player.arrive("d");
  assert.deepEqual(player.now.heard, { a: 0.9 });
  assert.equal(player.statuses.at(-1), "playing");
});

void test("a track nobody is listening to can fail without stopping the one that plays, and is asked for again when chosen", async () => {
  const player = rig({ levels: { a: 0.9 } });
  await player.arrive("a");
  await player.fail("mix");
  assert.equal(player.now.errors, 0);
  assert.deepEqual(player.now.heard, { a: 0.9 });
  assert.deepEqual(player.asked, ["a", "mix", "b", "c"]);

  player.hear({ levels: { mix: 0.9 } });
  assert.deepEqual(player.asked, ["a", "mix", "b", "c", "mix"]);
  await player.fail("mix");
  assert.equal(player.now.errors, 1);
});

void test("a stand-in that fails once the tracks it stands in for play stops nothing", async () => {
  const hearing = { levels: { a: 0.9, b: 0.9 }, standIn: { mix: 0.9 } };
  const player = rig(hearing, ["a", "b"]);
  assert.deepEqual(player.asked, ["mix", "c"]);
  await player.fail("mix");
  assert.equal(player.now.errors, 0);
  assert.deepEqual(player.now.heard, { a: 0.9, b: 0.9 });
});

void test("the track heard first failing is an error, once", async () => {
  const player = rig({ levels: { a: 0.7, b: 0.7 } });
  await player.fail("a");
  await player.fail("b");
  assert.equal(player.now.errors, 1);
  assert.deepEqual(player.asked, ["a", "b"]);
});

void test("a track that arrives after the player stopped is not played", async () => {
  const player = rig({ levels: { a: 0.9 } });
  player.stop();
  await player.arrive("a");
  assert.deepEqual(player.joined, []);
  assert.deepEqual(player.asked, ["a"]);
});

void test("what an earlier play loaded is heard at once and never asked for again", async () => {
  const player = rig({ levels: { a: 0.9 } }, ["mix", "a"]);
  assert.deepEqual(player.now.heard, { a: 0.9 });
  assert.deepEqual(player.statuses, ["playing"]);
  assert.deepEqual(player.joined, ["mix", "a"]);
  assert.deepEqual(player.asked, ["b", "c"]);
  await player.arrive("b");
  assert.equal(player.loaded.get("b"), "b.flac");
});
