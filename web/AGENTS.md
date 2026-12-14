<!-- BEGIN:nextjs-agent-rules -->

## This is NOT the Next.js you know

This version has breaking changes — APIs, conventions, and file structure may all differ from your training data. Read the relevant guide in `node_modules/next/dist/docs/` (resolved from this file's directory; in monorepos the `next` package may not be visible from the repo root) before writing any code. Heed deprecation notices.

This block is written and re-added by `next dev` — verify at `node_modules/next/dist/server/lib/generate-agent-files.js`. Removing it from a diff only re-creates the uncommitted change; committing it with your work keeps the tree clean.

<!-- END:nextjs-agent-rules -->

## Effect

The server side is written with Effect 4. Read `node_modules/effect/AGENTS.md` completely before writing Effect code, and search `node_modules/effect/src` for anything it does not cover: never write an Effect API name from memory.

- `lib/`: plain TypeScript, shared by the browser, the server and the release scripts. It never loads `effect` (type-only imports are fine) and never reads the environment: what it needs from the deployment (`Sales` in `store.ts`) comes in as an argument.
- `server/`: Effect. `config.ts` declares every environment variable once, `runtime.ts` is the one runtime, and each vendor is a service on `vendorClient` from `http.ts`: `github.ts`, `polar.ts`, `resend.ts`, and `analytics.ts` (Vercel's own `track`). A new vendor is a service there too, added to `AppLayer` in `runtime.ts`; its programs sit beside it (`checkout.ts`, `releases.ts`, `email-list.ts`, `press.ts`).
- `app/`: a server component awaits `run(program)` and passes the values down as props (`run(readSales)` for what the deployment sells); a route handler is `export const GET = route("GET /path", program)`, which hands the program Next's arguments (the params included). Read `cookies()` and `headers()` in the page or route and pass the values in. A `"use client"` file gets plain values as props and never imports `server/`.
- A program answers every failure it expects with a value or a `Response`; `run` and `route` take only programs that cannot fail. A page that must throw (so ISR keeps the last good page) says so with `Effect.orDie`.

Tests use `tests/effect.ts`: `runWith(layer, program)` runs on the test clock, `fakeFetch(answer)` stands in for a vendor (give its `layer` to the service's live layer with `FetchHttpClient.layer`), `environment({...})` is the environment, `capturedLogs()` keeps the log lines, and `after("8 seconds")` moves time for a program that waits. No test changes `globalThis.fetch` or `process.env`.

`tests/boundaries.test.ts` and the lint hold these rules. `npm install` patches TypeScript and Oxlint with `@effect/tsgo`, so the lint, the typecheck and the editor report Effect's diagnostics. In `lib/` and `app/` the lint refuses `process.env` and `fetch` (a browser file that fetches is listed in `BROWSER_FETCH` in `oxlint.config.ts`); in `server/` and every `route(...)` file, listed in `EFFECT_ONLY`, it also refuses `Date`, `console`, timers, `Math.random`, `JSON`, `new Promise` and `async`. A `switch` over a closed union ends with `default: { return value satisfies never; }`.
