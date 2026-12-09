import type { Platform, Product } from "./catalog.ts";
import { STUDIO } from "./catalog.ts";
import { PRODUCT_MEDIA } from "./media.ts";

// What each plug-in page prints as its system requirements, all of it from studio.json's platforms,
// which factory/quality's repo rules hold to the build and release.yml, and whose Linux lists the
// release loads on each distribution (factory/release/linux-distros.sh).
const { platforms } = STUDIO;
const { linux } = platforms;

const list = (items: readonly string[]): string =>
  new Intl.ListFormat("en").format(items);

const FORMAT_NAMES: Record<string, string> = {
  AU: "Audio Unit",
  CLAP: "CLAP",
  Standalone: "standalone app",
  VST3: "VST3",
};

// Every format offered on at least one platform, in studio.json's order.
export const ALL_FORMATS: readonly string[] = [
  ...new Set(Object.values(platforms).flatMap((p) => p.formats)),
];

const ARCHITECTURE_NAMES: Record<string, string> = {
  arm64: "Apple Silicon",
  x64: "64-bit (x64)",
  x86_64: "Intel",
};

// The GitHub-hosted runner each release.yml package job builds and tests on.
export const RUNNER_NAMES: Record<string, string> = {
  "macos-26": "macOS 26",
  "ubuntu-26.04": "Ubuntu 26.04",
  "windows-2025-vs2026": "Windows Server 2025",
};

export const formatNames = (formats: readonly string[]): string =>
  list(formats.map((format) => FORMAT_NAMES[format] ?? format));

export const LINUX_DISTRIBUTION = list(linux.runsOn.map((d) => d.name));

// The name a download or the Buy button gives each system: Linux is only the distributions it is tested on.
export const PLATFORM_NAMES: Record<Platform, string> = {
  linux: list(linux.runsOn.map((d) => d.name.replace(/ LTS$/u, ""))),
  macos: platforms.macos.name,
  windows: platforms.windows.name,
};

export interface Requirement {
  platform: Platform;
  system: string;
  details: string[];
}

export const REQUIREMENTS: readonly Requirement[] = [
  {
    details: [
      `Universal: ${list(platforms.macos.architectures.map((a) => ARCHITECTURE_NAMES[a] ?? a))}`,
      formatNames(platforms.macos.formats),
      `Draws with ${platforms.macos.graphics}`,
    ],
    platform: "macos",
    system: `macOS ${platforms.macos.minimum} or later`,
  },
  {
    details: [
      list(
        platforms.windows.architectures.map((a) => ARCHITECTURE_NAMES[a] ?? a)
      ),
      formatNames(platforms.windows.formats),
      `Draws with ${platforms.windows.graphics}`,
    ],
    platform: "windows",
    system: `Windows ${platforms.windows.minimum} or later`,
  },
  {
    details: [
      list(linux.architectures),
      formatNames(linux.formats),
      `Draws with ${linux.graphics}: needs a ${linux.graphics} driver`,
      `Needs glibc ${linux.glibc} or newer and libstdc++ GLIBCXX_${linux.glibcxx} or newer`,
      `Doesn’t run on ${list(linux.doesNotRunOn.map((d) => d.name))}: their glibc is older`,
    ],
    platform: "linux",
    system: LINUX_DISTRIBUTION,
  },
];

// macOS, Windows, then Linux: the order every list of systems on the site uses.
export const SYSTEM_NAMES: readonly string[] = REQUIREMENTS.map(
  (r) => PLATFORM_NAMES[r.platform]
);

// What the offer says the installers are for: only the systems each is tested on.
export const SYSTEMS = `${SYSTEM_NAMES.slice(0, -1).join(", ")} and ${SYSTEM_NAMES.at(-1) ?? ""}`;

export const NOT_OFFERED = list(
  STUDIO.formatsNotOffered.map((format) =>
    format === "AAX" ? "AAX (Pro Tools)" : format
  )
);

// What every release runs before it ships (release.yml), and the host a product's demo was recorded in.
export const testedHosts = (product: Pick<Product, "slug">): string[] => {
  const runners = list(
    Object.values(platforms).map((p) => RUNNER_NAMES[p.runner] ?? p.runner)
  );
  const hosts = [
    `pluginval at strictness 10 on every VST3 and macOS Audio Unit, auval on the Audio Unit and a launch of the app, on ${runners}, before each release`,
  ];
  const title = PRODUCT_MEDIA[product.slug]?.video?.title;
  const live = title === undefined ? null : / in (?<host>.+)$/u.exec(title);
  if (live?.groups?.host !== undefined) {
    hosts.push(`${live.groups.host} on macOS, where its demo was recorded`);
  }
  return hosts;
};
