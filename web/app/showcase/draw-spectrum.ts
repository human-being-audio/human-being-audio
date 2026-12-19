// DPR-aware canvas waveform + live Web Audio FFT spectrum renderer for ShowcasePlayer.
// `width` and `height` are the canvas's CSS size, cached by the caller's ResizeObserver so a
// frame never reads layout; `--energy` is written to `root` only when it moves by over 0.01.

export interface ShowcaseTrack {
  duration?: number;
  peaks?: readonly number[];
}

export interface DrawShowcaseFrameOptions {
  canvas: HTMLCanvasElement | null;
  width: number;
  height: number;
  root: HTMLElement | null;
  audio: HTMLAudioElement | null;
  track: ShowcaseTrack | null | undefined;
  hue: number;
  isPlaying: boolean;
  reducedMotion: boolean;
  analyser: AnalyserNode | null;
  freqData: Uint8Array<ArrayBuffer> | null;
  energyRef: { current: number };
  writtenEnergyRef: { current: number };
  hover: number | null;
  currentTime: number;
  duration: number;
}

const ENERGY_WRITE_STEP = 0.01;
const PAD_X = 10;

const resolveDuration = (
  audio: HTMLAudioElement | null,
  duration: number,
  trackDuration: number | undefined
): number => {
  if (audio !== null && Number.isFinite(audio.duration) && audio.duration > 0) {
    return audio.duration;
  }
  if (duration > 0) {
    return duration;
  }
  if (trackDuration !== undefined && trackDuration > 0) {
    return trackDuration;
  }
  return 1;
};

const drawGridAndHorizon = (
  ctx: CanvasRenderingContext2D,
  width: number,
  height: number,
  usableW: number,
  centerY: number
): void => {
  // Grid hairlines at 25%, 50% and 75% of the clip
  ctx.strokeStyle = "rgba(255, 255, 255, 0.065)";
  ctx.lineWidth = 1;
  for (let q = 1; q <= 3; q += 1) {
    const gx = Math.round(PAD_X + usableW * (q / 4)) + 0.5;
    ctx.beginPath();
    ctx.moveTo(gx, 8);
    ctx.lineTo(gx, height - 8);
    ctx.stroke();
  }

  // Center horizon axis
  ctx.strokeStyle = "rgba(255, 255, 255, 0.09)";
  ctx.beginPath();
  ctx.moveTo(PAD_X, Math.round(centerY) + 0.5);
  ctx.lineTo(width - PAD_X, Math.round(centerY) + 0.5);
  ctx.stroke();
};

const drawLiveSpectrumRibbon = (
  ctx: CanvasRenderingContext2D,
  freqData: Uint8Array<ArrayBuffer>,
  hue: number,
  progress: number,
  usableW: number,
  centerY: number,
  maxUp: number
): void => {
  const grad = ctx.createLinearGradient(PAD_X, 0, PAD_X + usableW, 0);
  grad.addColorStop(0, `oklch(0.75 0.16 ${hue} / 0.06)`);
  grad.addColorStop(
    Math.max(0.05, Math.min(0.95, progress)),
    `oklch(0.80 0.17 ${hue} / 0.30)`
  );
  grad.addColorStop(1, `oklch(0.75 0.16 ${hue} / 0.04)`);
  ctx.fillStyle = grad;
  ctx.beginPath();
  ctx.moveTo(PAD_X, centerY);
  const pts = 32;
  for (let i = 0; i <= pts; i += 1) {
    const u = i / pts;
    const bin = Math.min(freqData.length - 1, Math.floor(u ** 1.35 * 44));
    const amp = (freqData[bin] / 255) * maxUp * 0.85;
    ctx.lineTo(PAD_X + u * usableW, centerY - amp);
  }
  ctx.lineTo(PAD_X + usableW, centerY);
  ctx.closePath();
  ctx.fill();
};

interface PeakBarsInput {
  ctx: CanvasRenderingContext2D;
  peaks: readonly number[];
  barCount: number;
  usableW: number;
  centerY: number;
  maxUp: number;
  maxDown: number;
  progress: number;
  hover: number | null;
  hue: number;
  freqData: Uint8Array<ArrayBuffer> | null;
  smoothEnergy: number;
}

const drawPeakBars = ({
  ctx,
  peaks,
  barCount,
  usableW,
  centerY,
  maxUp,
  maxDown,
  progress,
  hover,
  hue,
  freqData,
  smoothEnergy,
}: PeakBarsInput): void => {
  const step = usableW / barCount;
  const barW = Math.max(1.8, Math.min(4.5, step * 0.62));

  for (let i = 0; i < barCount; i += 1) {
    // Manifest bars are already floored at 8 by factory/showcase/build_showcase.py (PEAK_FLOOR);
    // keep 0.08 here as a defensive floor for fallback/unmeasured inputs.
    const normPeak = Math.max(0.08, (peaks[i] ?? 12) / 100);
    const frac = (i + 0.5) / barCount;
    const x = PAD_X + i * step + (step - barW) * 0.5;
    const played = frac <= progress;
    const inHover = hover !== null && frac <= hover && !played;

    let lift = 1;
    if (freqData !== null) {
      const dist = Math.abs(frac - progress);
      const bin = Math.min(
        freqData.length - 1,
        Math.floor((i / barCount) * 46)
      );
      const specBoost = (freqData[bin] / 255) * 0.26;
      const localPulse = Math.exp(-dist * 11) * smoothEnergy * 0.34;
      lift = 1 + specBoost + localPulse;
    }

    const hUp = Math.min(maxUp, Math.max(2.5, normPeak * maxUp * lift));
    const hDown = Math.min(
      maxDown,
      Math.max(1.5, normPeak * maxDown * (0.85 + 0.2 * lift))
    );

    if (played) {
      ctx.fillStyle = `oklch(0.79 0.16 ${hue})`;
    } else if (inHover) {
      ctx.fillStyle = `oklch(0.75 0.15 ${hue} / 0.45)`;
    } else {
      ctx.fillStyle = "rgba(232, 234, 246, 0.28)";
    }

    ctx.beginPath();
    ctx.roundRect(x, centerY - hUp, barW, hUp - 1, [
      barW * 0.5,
      barW * 0.5,
      1,
      1,
    ]);
    ctx.fill();

    ctx.fillStyle = played
      ? `oklch(0.75 0.16 ${hue} / 0.36)`
      : "rgba(232, 234, 246, 0.11)";
    ctx.beginPath();
    ctx.roundRect(x, centerY + 1.5, barW, hDown, [
      1,
      1,
      barW * 0.5,
      barW * 0.5,
    ]);
    ctx.fill();
  }
};

const drawCursors = (
  ctx: CanvasRenderingContext2D,
  height: number,
  usableW: number,
  centerY: number,
  progress: number,
  hover: number | null,
  isPlaying: boolean,
  reducedMotion: boolean,
  hue: number,
  smoothEnergy: number
): void => {
  // Hover seek ghost hairline
  if (hover !== null && !reducedMotion) {
    const hx = PAD_X + hover * usableW;
    ctx.strokeStyle = "rgba(255, 255, 255, 0.32)";
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(hx, 6);
    ctx.lineTo(hx, height - 6);
    ctx.stroke();
  }

  // Active playhead hairline + luminous bead
  if (progress > 0 || isPlaying) {
    const px = PAD_X + progress * usableW;
    ctx.strokeStyle = `oklch(0.88 0.14 ${hue})`;
    ctx.lineWidth = 1.75;
    ctx.beginPath();
    ctx.moveTo(px, 6);
    ctx.lineTo(px, height - 6);
    ctx.stroke();

    ctx.fillStyle = "#ffffff";
    ctx.beginPath();
    ctx.arc(px, centerY, 3 + smoothEnergy * 1.6, 0, Math.PI * 2);
    ctx.fill();
  }
};

const sampleFftEnergy = (
  analyser: AnalyserNode,
  freqData: Uint8Array<ArrayBuffer>
): number => {
  analyser.getByteFrequencyData(freqData);
  let sum = 0;
  const bins = Math.min(48, freqData.length);
  for (let i = 0; i < bins; i += 1) {
    sum += freqData[i];
  }
  return sum / (bins * 255);
};

const prepareContext = (
  canvas: HTMLCanvasElement,
  width: number,
  height: number
): CanvasRenderingContext2D | null => {
  const rawDpr = globalThis.devicePixelRatio;
  const dpr = Math.min(rawDpr > 0 ? rawDpr : 1, 2);
  const targetW = Math.round(width * dpr);
  const targetH = Math.round(height * dpr);
  if (canvas.width !== targetW || canvas.height !== targetH) {
    canvas.width = targetW;
    canvas.height = targetH;
  }
  const ctx = canvas.getContext("2d");
  if (ctx === null) {
    return null;
  }
  ctx.save();
  ctx.scale(dpr, dpr);
  ctx.clearRect(0, 0, width, height);
  return ctx;
};

const syncEnergyCssVar = (
  root: HTMLElement | null,
  reducedMotion: boolean,
  smoothEnergy: number,
  writtenEnergyRef: { current: number }
): void => {
  if (
    root !== null &&
    !reducedMotion &&
    Math.abs(smoothEnergy - writtenEnergyRef.current) > ENERGY_WRITE_STEP
  ) {
    writtenEnergyRef.current = smoothEnergy;
    root.style.setProperty("--energy", smoothEnergy.toFixed(3));
  }
};

export const drawShowcaseFrame = ({
  canvas,
  width,
  height,
  root,
  audio,
  track,
  hue,
  isPlaying,
  reducedMotion,
  analyser,
  freqData,
  energyRef,
  writtenEnergyRef,
  hover,
  currentTime,
  duration,
}: DrawShowcaseFrameOptions): void => {
  if (canvas === null || track === null || track === undefined) {
    return;
  }
  if (!(width > 0 && height > 0)) {
    return;
  }

  const ctx = prepareContext(canvas, width, height);
  if (ctx === null) {
    return;
  }

  const peaks = track.peaks ?? [];
  const barCount = peaks.length > 0 ? peaks.length : 64;
  const liveDur = resolveDuration(audio, duration, track.duration);
  const liveTime =
    isPlaying && audio !== null ? audio.currentTime : currentTime;
  const progress = Math.max(0, Math.min(1, liveTime / liveDur));

  const liveFft =
    isPlaying && !reducedMotion && analyser !== null && freqData !== null
      ? { analyser, freqData }
      : null;

  const energy =
    liveFft === null ? 0 : sampleFftEnergy(liveFft.analyser, liveFft.freqData);
  energyRef.current += (energy - energyRef.current) * 0.16;
  const smoothEnergy = energyRef.current;

  syncEnergyCssVar(root, reducedMotion, smoothEnergy, writtenEnergyRef);

  const usableW = Math.max(1, width - PAD_X * 2);
  const centerY = height * 0.56;
  const maxUp = height * 0.44;
  const maxDown = height * 0.28;

  drawGridAndHorizon(ctx, width, height, usableW, centerY);

  // Soft live spectrum ribbon behind the waveform when playing
  if (liveFft !== null && smoothEnergy > 0.01) {
    drawLiveSpectrumRibbon(
      ctx,
      liveFft.freqData,
      hue,
      progress,
      usableW,
      centerY,
      maxUp
    );
  }

  // 64 studio peak bars with mirror reflection
  drawPeakBars({
    barCount,
    centerY,
    ctx,
    freqData: liveFft === null ? null : liveFft.freqData,
    hover,
    hue,
    maxDown,
    maxUp,
    peaks,
    progress,
    smoothEnergy,
    usableW,
  });

  drawCursors(
    ctx,
    height,
    usableW,
    centerY,
    progress,
    hover,
    isPlaying,
    reducedMotion,
    hue,
    smoothEnergy
  );

  ctx.restore();
};
