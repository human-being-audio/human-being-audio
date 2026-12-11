import { AbsoluteFill, Track, Sequence, staticFile } from "remotion";
import { Video, Audio } from "@remotion/media";
import { Hook, Rise, Drop, Reprise, Collection, Out } from "./HeadTail";
import { Feature } from "./Feature";
import { Recordings } from "./Signal";

export const Film = () => (
  <AbsoluteFill style={{ background: "#07080a" }}>
    <Recordings>
      <Track name="Picture">
        <Sequence name="Hook" durationInFrames={168}>
          <Hook />
        </Sequence>
        <Sequence name="Kick" from={168} durationInFrames={168}>
          <Feature index={0} />
        </Sequence>
        <Sequence name="Backbeat" from={336} durationInFrames={168}>
          <Feature index={1} />
        </Sequence>
        <Sequence name="Vowels" from={504} durationInFrames={168}>
          <Feature index={2} />
        </Sequence>
        <Sequence name="Reese" from={672} durationInFrames={168}>
          <Feature index={3} />
        </Sequence>
        <Sequence name="Chords" from={840} durationInFrames={168}>
          <Feature index={4} />
        </Sequence>
        <Sequence name="Space" from={1008} durationInFrames={168}>
          <Feature index={5} />
        </Sequence>
        <Sequence name="Cuts" from={1176} durationInFrames={168}>
          <Feature index={6} />
        </Sequence>
        <Sequence name="Build" from={1344} durationInFrames={168}>
          <Rise />
        </Sequence>
        <Sequence name="Drop" from={1512} durationInFrames={168}>
          <Drop />
        </Sequence>
        <Sequence name="Seven stems" from={1680} durationInFrames={84}>
          <Reprise />
        </Sequence>
        <Sequence name="The suite" from={1764} durationInFrames={168}>
          <Collection />
        </Sequence>
        <Video
          name="Tunnel"
          from={1932}
          durationInFrames={84}
          src={staticFile("metal/tunnel.mp4")}
          style={{ width: "100%", height: "100%" }}
          muted
          disallowFallbackToOffthreadVideo
        />
        <Sequence name="Signature" from={2016} durationInFrames={168}>
          <Out />
        </Sequence>
      </Track>
      <Audio
        name="Music and voice"
        src={staticFile("mix.wav")}
        disallowFallbackToHtml5Audio
      />
    </Recordings>
  </AbsoluteFill>
);
