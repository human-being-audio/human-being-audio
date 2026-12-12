import { createElement } from "react";

import { STUDIO_CHANNELS } from "../lib/catalog.ts";
import type { StudioChannel } from "../lib/catalog.ts";

interface StudioChannelsProps {
  channels?: readonly StudioChannel[];
}

// The footer's links to the studio's channels: nothing while the list is empty. Written without
// JSX so tests/structured-data.test.ts can render it under node:test.
const StudioChannels = ({ channels = STUDIO_CHANNELS }: StudioChannelsProps) =>
  channels.map(({ href, name }) =>
    createElement("a", { href, key: href }, `${name} ↗`)
  );

export default StudioChannels;
