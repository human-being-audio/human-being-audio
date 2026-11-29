// JavaScript, React hooks and Next.js rules for the site's .js/.jsx/.mjs sources. TypeScript files
// are left to `npm run typecheck`: eslint-config-next's typescript-eslint does not support
// TypeScript 7, so the hooks and Next plugins are configured directly instead.
import js from "@eslint/js";
import nextPlugin from "@next/eslint-plugin-next";
import reactHooks from "eslint-plugin-react-hooks";
import globals from "globals";

const sources = ["**/*.{js,jsx,mjs}"];

export default [
  { ignores: [".next/", "public/", "test-results/", "playwright-report/"] },
  {
    ...js.configs.recommended,
    files: sources,
    languageOptions: {
      ecmaVersion: "latest",
      sourceType: "module",
      parserOptions: { ecmaFeatures: { jsx: true } },
      globals: { ...globals.browser, ...globals.node, ...globals.audioWorklet },
    },
    linterOptions: { reportUnusedDisableDirectives: "error" },
  },
  { ...reactHooks.configs.flat.recommended, files: sources },
  { ...nextPlugin.configs["core-web-vitals"], files: sources },
];
