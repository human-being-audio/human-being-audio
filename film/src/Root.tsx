import { Film } from "./Composition";
import { Composition, Still } from "remotion";
import { Thumbnail } from "./Design";
import { Feature } from "./Feature";
import { Recordings } from "./Signal";

const Detail = ({ index }: { index: number }) => (
  <Recordings>
    <Feature index={index} />
  </Recordings>
);
export const RemotionRoot = () => (
  <>
    <Composition
      id="SignalMatter"
      component={Film}
      durationInFrames={2184}
      width={1920}
      height={1080}
      fps={30}
    />
    <Still id="Cover" component={Thumbnail} width={1920} height={1080} />
    <Composition
      id="Detail"
      component={Detail}
      durationInFrames={168}
      width={1920}
      height={1080}
      fps={30}
      defaultProps={{ index: 0 }}
    />
  </>
);
