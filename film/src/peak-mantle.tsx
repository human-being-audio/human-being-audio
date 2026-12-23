import { Composition, Still, registerRoot } from "remotion";
import { PeakMantle, PeakMantlePoster, peakMantleFrames } from "./PeakMantle";

// Its own entry, so this film renders without the other films' restored media.
registerRoot(() => (
  <>
    <Composition
      id="PeakMantle"
      component={PeakMantle}
      width={1920}
      height={1080}
      fps={30}
      durationInFrames={peakMantleFrames}
    />
    <Still
      id="PeakMantlePoster"
      component={PeakMantlePoster}
      width={1920}
      height={1080}
    />
  </>
));
