import { Composition, Still, registerRoot } from "remotion";
import { Backplane, BackplanePoster, backplaneFrames } from "./Backplane";

registerRoot(() => (
  <>
    <Composition
      id="Backplane"
      component={Backplane}
      width={1920}
      height={1080}
      fps={30}
      durationInFrames={backplaneFrames}
    />
    <Still
      id="BackplanePoster"
      component={BackplanePoster}
      width={1920}
      height={1080}
    />
  </>
));
