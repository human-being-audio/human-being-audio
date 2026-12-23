// Which page may hold the bridge: the app's own, from Vite when STAGE_DEV_URL is set.
export const APP_PAGE = process.env.STAGE_DEV_URL ?? "stage://app/";

// Compared by scheme and host: a custom scheme's origin reads "null" in Node.
export function isAppPage(address, page = APP_PAGE) {
  const [url, own] = [URL.parse(address), new URL(page)];
  return url?.protocol === own.protocol && url.host === own.host;
}

// The frame is null when it has gone or moved on since it called.
export const fromAppPage = ({ senderFrame }, window) => !window.isDestroyed() && senderFrame !== null && senderFrame === window.webContents.mainFrame && isAppPage(senderFrame.url);
