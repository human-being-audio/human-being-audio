import { defineConfig, devices } from "@playwright/test";

const ci = process.env.CI !== undefined && process.env.CI.length > 0;

export default defineConfig({
  forbidOnly: ci,
  fullyParallel: true,
  projects: [
    { name: "desktop", use: { ...devices["Desktop Chrome"] } },
    { name: "mobile", use: { ...devices["Pixel 7"] } },
  ],
  // On CI, `list` beside `github` puts every test's time in the log.
  reporter: ci ? [["github"], ["list"]] : "list",
  testDir: "./tests/browser",
  use: { baseURL: "http://127.0.0.1:4371", trace: "retain-on-failure" },
  webServer: {
    command: "npm run start -- --port 4371",
    reuseExistingServer: !ci,
    url: "http://127.0.0.1:4371",
  },
});
