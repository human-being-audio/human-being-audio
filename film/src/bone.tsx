import { Composition, Still, registerRoot } from "remotion";
import { Breakbone, BreakbonePoster, breakboneFrames } from "./Breakbone";

registerRoot(() => (
  <>
    <Composition
      id="Breakbone"
      component={Breakbone}
      width={1920}
      height={1080}
      fps={30}
      durationInFrames={breakboneFrames}
    />
    <Still
      id="BreakbonePoster"
      component={BreakbonePoster}
      width={1920}
      height={1080}
    />
  </>
));
