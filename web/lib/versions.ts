// How releases of one product are ordered and named on its changelog page. The browser loads this
// file, so it never imports the catalogue.
const SEMVER_PATTERN =
  /^(?<major>\d+)\.(?<minor>\d+)\.(?<patch>\d+)(?:-(?<pre>[0-9A-Za-z.-]+))?$/u;

const DIGITS_ONLY = /^\d+$/u;

interface ParsedSemver {
  readonly major: number;
  readonly minor: number;
  readonly patch: number;
  readonly prerelease: readonly string[];
}

export const versionAnchor = (version: string): string => `v-${version}`;

const parseSemver = (version: string): ParsedSemver | null => {
  const groups = SEMVER_PATTERN.exec(version)?.groups;
  if (
    groups?.major === undefined ||
    groups.minor === undefined ||
    groups.patch === undefined
  ) {
    return null;
  }
  return {
    major: Number(groups.major),
    minor: Number(groups.minor),
    patch: Number(groups.patch),
    prerelease: groups.pre === undefined ? [] : groups.pre.split("."),
  };
};

const comparePrereleaseSegment = (left: string, right: string): number => {
  const leftNum = DIGITS_ONLY.test(left);
  const rightNum = DIGITS_ONLY.test(right);
  if (leftNum && rightNum) {
    return Number(right) - Number(left);
  }
  if (leftNum !== rightNum) {
    // SemVer 2.0.0: numeric identifiers have lower precedence than non-numeric ones.
    return leftNum ? 1 : -1;
  }
  return right.localeCompare(left, "en");
};

const comparePrereleaseDesc = (
  left: readonly string[],
  right: readonly string[]
): number => {
  if (left.length === 0 && right.length === 0) {
    return 0;
  }
  // SemVer 2.0.0: a normal release sorts newer than any prerelease of the same version.
  if (left.length === 0) {
    return -1;
  }
  if (right.length === 0) {
    return 1;
  }
  const shared = Math.min(left.length, right.length);
  for (let index = 0; index < shared; index += 1) {
    const diff = comparePrereleaseSegment(left[index], right[index]);
    if (diff !== 0) {
      return diff;
    }
  }
  return right.length - left.length;
};

export const compareVersionsDesc = (left: string, right: string): number => {
  const parsedLeft = parseSemver(left);
  const parsedRight = parseSemver(right);
  if (parsedLeft === null || parsedRight === null) {
    return right.localeCompare(left, "en");
  }
  if (parsedLeft.major !== parsedRight.major) {
    return parsedRight.major - parsedLeft.major;
  }
  if (parsedLeft.minor !== parsedRight.minor) {
    return parsedRight.minor - parsedLeft.minor;
  }
  if (parsedLeft.patch !== parsedRight.patch) {
    return parsedRight.patch - parsedLeft.patch;
  }
  return comparePrereleaseDesc(parsedLeft.prerelease, parsedRight.prerelease);
};

export type InstalledVersion =
  | { readonly kind: "current"; readonly installed: string }
  | {
      readonly kind: "behind";
      readonly installed: string;
      readonly latest: string;
    };

const INSTALLED_FRAGMENT = /^#?(?<version>\d+\.\d+\.\d+)$/u;

// What a plug-in's "What's new" link (changelog#<installed version>) says about the installed
// copy: compared only with the newest published release, never with a note merged ahead of its
// release. With no published release (unreleased, or the release data unreadable), a version this
// page doesn't list, or one newer than the published release, it says nothing.
export const installedVersion = (
  fragment: string,
  versions: readonly string[],
  published: string | undefined
): InstalledVersion | null => {
  const installed = INSTALLED_FRAGMENT.exec(fragment)?.groups?.version;
  if (
    installed === undefined ||
    published === undefined ||
    !(versions.includes(installed) || installed === published)
  ) {
    return null;
  }
  if (installed === published) {
    return { installed, kind: "current" };
  }
  return compareVersionsDesc(installed, published) > 0
    ? { installed, kind: "behind", latest: published }
    : null;
};
