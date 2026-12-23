import { Harmonics, HarmonicsPoster } from "./Harmonics";
import { Kindred, KindredPoster, length as kindredFrames } from "./Kindred";
import { Livecut, LivecutPoster, length as livecutFrames } from "./Livecut";
import { Session, slugs } from "./Sessions";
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
      id="HBA-3X12"
      component={Harmonics}
      width={1920}
      height={1080}
      fps={30}
      durationInFrames={2640}
    />
    <Still
      id="HarmonicsPoster"
      component={HarmonicsPoster}
      width={1920}
      height={1080}
    />
    <Composition
      id="Kindred"
      component={Kindred}
      width={1920}
      height={1080}
      fps={30}
      durationInFrames={kindredFrames}
      defaultProps={{ sound: true }}
    />
    <Still
      id="KindredPoster"
      component={KindredPoster}
      width={1920}
      height={1080}
    />
    <Composition
      id="Livecut3"
      component={Livecut}
      width={1920}
      height={1080}
      fps={30}
      durationInFrames={livecutFrames}
    />
    <Still
      id="LivecutPoster"
      component={LivecutPoster}
      width={1920}
      height={1080}
    />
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
    {slugs.map((slug) => (
      <Composition
        key={slug}
        id={"Session-" + slug}
        component={Session}
        width={1920}
        height={1080}
        durationInFrames={1680}
        fps={30}
        defaultProps={{ slug }}
      />
    ))}
  </>
);
