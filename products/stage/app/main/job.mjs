// The agent's jobs, one at a time. A job can be stopped from the moment it is asked for, and the next one waits for a
// stopped one to clear up after itself.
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
