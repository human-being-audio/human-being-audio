// Which page the bridge answers, built and in development.
import test from "node:test";
import assert from "node:assert/strict";
import { fromAppPage, isAppPage } from "../main/app-page.mjs";

test("the built app's page is the only one", () => {
  assert.ok(isAppPage("stage://app/"));
  assert.ok(isAppPage("stage://app/index.html?a=1#b"));
  for (const url of ["stage://output/home/library/scenes/a.html", "stage://app.evil/", "stage://output/#stage://app/", "blob:stage://app/1", "data:text/html,x", "about:blank", "http://app/", "http://localhost:5173/", "", undefined]) assert.equal(isAppPage(url), false, String(url));
});
test("in development it is Vite's page, on its own port, and not the built one", () => {
  const dev = "http://localhost:5173";
  assert.ok(isAppPage("http://localhost:5173/index.html", dev));
  for (const url of ["http://localhost:5174/", "https://localhost:5173/", "stage://app/", "stage://output/"]) assert.equal(isAppPage(url, dev), false, url);
});
test("only the window's top frame may call, while it is there", () => {
  const top = { url: "stage://app/" };
  const window = { isDestroyed: () => false, webContents: { mainFrame: top } };
  assert.ok(fromAppPage({ senderFrame: top }, window));
  assert.equal(fromAppPage({ senderFrame: { url: "stage://app/" } }, window), false);
  assert.equal(fromAppPage({ senderFrame: null }, window), false);
});
