// When to make the picture again. The graphics processor drops it when the computer sleeps, a driver restarts or a scene
// brings it down. A scene that does so each time must not be started over and over, so each loss that follows soon after
// another waits twice as long.
const FIRST = 500, LONGEST = 30000, CALM = 60000;

export function openRebuilder(rebuild: () => void) {
  let timer: ReturnType<typeof setTimeout> | undefined;
  let wait = FIRST, last = -Infinity;
  const stop = () => { clearTimeout(timer); timer = undefined; };
  const now = () => { stop(); rebuild(); };
  return {
    now, stop,
    lost() {
      if (timer !== undefined) return;
      wait = Date.now() - last > CALM ? FIRST : Math.min(wait * 2, LONGEST);
      last = Date.now();
      timer = setTimeout(now, wait);
    },
  };
}
