import { createElement, Fragment } from "react";
import { Composition, registerRoot, Still } from "remotion";
import { Kindred, KindredPoster, length } from "./Kindred";

// The walkthrough alone: Root also needs every other film's media in public/ before it opens.
const size = { width: 1920, height: 1080 };
registerRoot(() =>
  createElement(
    Fragment,
    null,
    createElement(Composition, {
      ...size,
      id: "Kindred",
      component: Kindred as never,
      fps: 30,
      durationInFrames: length,
      defaultProps: { sound: true },
    }),
    createElement(Still, {
      ...size,
      id: "KindredPoster",
      component: KindredPoster,
    }),
  ),
);
