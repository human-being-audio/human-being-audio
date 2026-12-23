import { Composition, Still, registerRoot } from "remotion";
import { PhaseWeld, PhaseWeldPoster, weldFrames } from "./PhaseWeld";

registerRoot(() => (
  <>
    <Composition
      id="PhaseWeld"
      component={PhaseWeld}
      width={1920}
      height={1080}
      fps={30}
      durationInFrames={weldFrames}
    />
    <Still
      id="PhaseWeldPoster"
      component={PhaseWeldPoster}
      width={1920}
      height={1080}
    />
  </>
));
