// Jobs, one at a time: the agent's, and the exports. A job can be stopped from the moment it is asked for, and the next
// one waits for a stopped one to clear up after itself.
export function openJobs() {
  let job = null;
  return {
    stop: () => job?.stopper.abort(),
    // Runs `work(signal)` and gives what it answers, or null while another job runs.
    start(work) {
      if (job && !job.stopper.signal.aborted) return null;
      const before = job?.over, mine = (job = { stopper: new AbortController() });
      mine.over = (async () => {
        await before?.catch(() => {});
        return work(mine.stopper.signal);
      })().finally(() => { if (job === mine) job = null; });
      return mine.over;
    },
  };
}

// Work that must not overlap: each piece begins once the one before it has ended, whatever its end, in the order asked.
export function takeTurns() {
  let last = Promise.resolve();
  return (work) => {
    const mine = last.then(work);
    last = mine.catch(() => {});
    return mine;
  };
}

// What `work()` answers, or the reason `signal` was stopped for as soon as it is: a page caught in a scene that never
// ends its frame answers nothing, so whoever opened its window closes it once this is over.
export async function orStopped(signal, work) {
  signal?.throwIfAborted();
  const { promise: stopped, reject } = Promise.withResolvers();
  const stop = () => reject(signal.reason);
  signal?.addEventListener("abort", stop);
  try {
    return await Promise.race([work(), stopped]);
  } finally {
    signal?.removeEventListener("abort", stop);
  }
}
