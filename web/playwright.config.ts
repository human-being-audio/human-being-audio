import { defineConfig, devices } from "@playwright/test";

export default defineConfig({
  fullyParallel: true,
  projects: [
    { name: "desktop", use: { ...devices["Desktop Chrome"] } },
    { name: "mobile", use: { ...devices["Pixel 7"] } },
  ],
  testDir: "./tests/browser",
  use: { baseURL: "http://127.0.0.1:4371", trace: "retain-on-failure" },
  webServer: {
    command: "npm run start -- --port 4371",
    reuseExistingServer:
      process.env.CI === undefined || process.env.CI.length === 0,
    url: "http://127.0.0.1:4371",
  },
});
