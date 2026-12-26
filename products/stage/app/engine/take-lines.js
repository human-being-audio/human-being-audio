// A take's lines, read as they are needed: an hour of them is more text than one string can hold.

// The lines of a text stream, a batch for each piece that arrives.
async function* batches(stream) {
  let rest = "";
  for await (const text of stream.pipeThrough(new TextDecoderStream())) {
    const lines = text.split("\n");
    lines[0] = rest + lines[0];
    rest = lines.pop();
    if (lines.length) yield lines.map((line) => JSON.parse(line));
  }
  // A crash while recording cuts the last line short. Only a line without its end can be one.
  let last = null;
  try { last = JSON.parse(rest); } catch {}
  if (last) yield [last];
}

// `peek` gives the next line, or null after the last. The same one until `skip` passes it.
export async function openTake(url) {
  let reading = null, batch = [], at = 0;
  const take = {
    url, header: null,
    async rewind() {
      await reading?.return();
      const response = await fetch(url);
      if (!response.ok) throw new Error("the take is missing");
      [reading, batch, at] = [batches(response.body), [], 0];
      take.header = await take.peek();
      if (!take.header) throw new Error("the take is empty");
      take.skip();
    },
    async peek() {
      while (at === batch.length) {
        const { value, done } = await reading.next();
        if (done) return null;
        [batch, at] = [value, 0];
      }
      return batch[at];
    },
    skip() { at += 1; },
  };
  await take.rewind();
  return take;
}
