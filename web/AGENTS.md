<!-- BEGIN:nextjs-agent-rules -->

## This is NOT the Next.js you know

This version has breaking changes — APIs, conventions, and file structure may all differ from your training data. Read the relevant guide in `node_modules/next/dist/docs/` (resolved from this file's directory; in monorepos the `next` package may not be visible from the repo root) before writing any code. Heed deprecation notices.

This block is written and re-added by `next dev` — verify at `node_modules/next/dist/server/lib/generate-agent-files.js`. Removing it from a diff only re-creates the uncommitted change; committing it with your work keeps the tree clean.

<!-- END:nextjs-agent-rules -->

## Effect

The server side is written with Effect 4. Read `node_modules/effect/AGENTS.md` completely before writing Effect code, and search `node_modules/effect/src` for anything it does not cover: never write an Effect API name from memory.

- `lib/`: plain TypeScript, shared by the browser, the server and the release scripts. It never loads `effect` (type-only imports are fine).
- `server/`: Effect. `config.ts` declares every environment variable once, `runtime.ts` is the one runtime, each vendor is a service (`github.ts`, `analytics.ts`, `polar.ts`) on the client in `http.ts`, and the programs sit beside them.
- `app/`: a server component awaits `run(program)`; a route handler is `route(name, handler)`. Read `cookies()` and `headers()` there and pass the values in.

`tests/boundaries.test.ts` and the lint hold these rules; `tests/effect.ts` runs a program on a fake fetch, a given environment and the test clock. `npm install` patches TypeScript and Oxlint with `@effect/tsgo`, so the lint, the typecheck and the editor report Effect's diagnostics. A route under `app/api` joins `EFFECT_ONLY` in `oxlint.config.ts` once it is a `route(...)` handler.
