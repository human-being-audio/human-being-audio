import { readFileSync } from "node:fs";
import path from "node:path";

export interface Import {
  readonly file: string;
  readonly specifier: string;
  // `import type` and `export type` are erased: nothing is loaded. An inline `{ type X }` is not,
  // since verbatimModuleSyntax keeps the import statement.
  readonly typeOnly: boolean;
}

const STATIC =
  /^(?:import|export)\s+(?<kind>type\s+)?(?:[^;]*?\bfrom\s+)?"(?<specifier>[^"]+)"/gmu;
const DYNAMIC = /\bimport\(\s*"(?<specifier>[^"]+)"\s*\)/gu;

const importsOf = (file: string): Import[] => {
  const source = readFileSync(file, "utf-8");
  return [
    ...[...source.matchAll(STATIC)].map(({ groups }) => ({
      file,
      specifier: groups?.specifier ?? "",
      typeOnly: groups?.kind !== undefined,
    })),
    ...[...source.matchAll(DYNAMIC)].map(({ groups }) => ({
      file,
      specifier: groups?.specifier ?? "",
      typeOnly: false,
    })),
  ];
};

// Every import of these files and of the source files they load, type-only imports included, each
// file read once.
export const importClosure = (entries: readonly string[]): Import[] => {
  const seen = new Set<string>();
  const found: Import[] = [];
  const visit = (file: string): void => {
    if (seen.has(file)) {
      return;
    }
    seen.add(file);
    for (const imported of importsOf(file)) {
      found.push(imported);
      if (
        !imported.typeOnly &&
        imported.specifier.startsWith(".") &&
        /\.tsx?$/u.test(imported.specifier)
      ) {
        visit(path.resolve(path.dirname(file), imported.specifier));
      }
    }
  };
  for (const entry of entries) {
    visit(entry);
  }
  return found;
};
