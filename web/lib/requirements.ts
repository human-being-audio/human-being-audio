import type { Platform, Product } from "./catalog.ts";
import { isComposer, STUDIO } from "./catalog.ts";
import { PRODUCT_MEDIA } from "./media.ts";

// What each plug-in page prints as its system requirements, all of it from studio.json's platforms,
// which factory/quality's repo rules hold to the build and release.yml, and whose Linux lists the
// release loads on each distribution (factory/release/linux-distros.sh).
const { platforms } = STUDIO;
const { linux } = platforms;

const list = (items: readonly string[]): string =>
  new Intl.ListFormat("en").format(items);

const FORMAT_NAMES: Record<string, string> = {
  AAX: "AAX (Pro Tools)",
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

export const releaseFormats = (
  formats: readonly string[],
  aax: boolean
): readonly string[] => formats.filter((format) => aax || format !== "AAX");

export const PRO_TOOLS_ANSWER =
  "Yes. The latest Mac and Windows installers include AAX Native for Pro Tools. Quit Pro Tools before installing. On Mac, select AAX in the installer. On Windows, AAX installs automatically. Reopen Pro Tools and look for the plugin in the insert menu. Older downloads may not include AAX.";

const requirements = (
  drawnWithGpu: boolean,
  aax = false
): readonly Requirement[] => [
  {
    details: [
      `Universal: ${list(platforms.macos.architectures.map((a) => ARCHITECTURE_NAMES[a] ?? a))}`,
      formatNames(releaseFormats(platforms.macos.formats, aax)),
      ...(drawnWithGpu ? [`Draws with ${platforms.macos.graphics}`] : []),
    ],
    platform: "macos",
    system: `macOS ${platforms.macos.minimum} or later`,
  },
  {
    details: [
      list(
        platforms.windows.architectures.map((a) => ARCHITECTURE_NAMES[a] ?? a)
      ),
      formatNames(releaseFormats(platforms.windows.formats, aax)),
      ...(drawnWithGpu ? [`Draws with ${platforms.windows.graphics}`] : []),
    ],
    platform: "windows",
    system: `Windows ${platforms.windows.minimum} or later`,
  },
  {
    details: [
      list(linux.architectures),
      formatNames(linux.formats),
      ...(drawnWithGpu
        ? [`Draws with ${linux.graphics}: needs a ${linux.graphics} driver`]
        : []),
      `Needs glibc ${linux.glibc} or newer and libstdc++ GLIBCXX_${linux.glibcxx} or newer`,
      `Doesn’t run on ${list(linux.doesNotRunOn.map((d) => d.name))}: their glibc is older`,
    ],
    platform: "linux",
    system: LINUX_DISTRIBUTION,
  },
];

export const REQUIREMENTS = requirements(true, true);

// A composer's editor is JUCE's own and needs no graphics driver; every other one is Visage's.
export const requirementsFor = (
  { slug }: Pick<Product, "slug">,
  aax = false
): readonly Requirement[] =>
  aax && !isComposer(slug)
    ? REQUIREMENTS
    : requirements(!isComposer(slug), aax);

// macOS, Windows, then Linux: the order every list of systems on the site uses.
export const SYSTEM_NAMES: readonly string[] = REQUIREMENTS.map(
  (r) => PLATFORM_NAMES[r.platform]
);

// What the offer says the installers are for: only the systems each is tested on.
export const SYSTEMS = `${SYSTEM_NAMES.slice(0, -1).join(", ")} and ${SYSTEM_NAMES.at(-1) ?? ""}`;

export const notOffered = (aax: boolean): string =>
  formatNames(
    aax ? STUDIO.formatsNotOffered : ["AAX", ...STUDIO.formatsNotOffered]
  );

export const TROUBLESHOOTING_PATH = "/support#troubleshooting";

const runners = list(
  Object.values(platforms).map((p) => RUNNER_NAMES[p.runner] ?? p.runner)
);

export interface HostVerificationRow {
  readonly scope: string;
  readonly target: string;
  readonly detail: string;
}

export const PRO_TOOLS_TEST =
  "We tested AAX Native audio processing, automation and session recall in Pro Tools Intro 2026.11.2 on macOS and Windows";
export const HOST_VERIFICATION: readonly HostVerificationRow[] = [
  {
    detail: `Ableton Live 12 on macOS, where most of our editor footage is recorded.`,
    scope: "Direct DAW testing",
    target: "Ableton Live 12 (macOS)",
  },
  {
    detail: `${PRO_TOOLS_TEST}.`,
    scope: "AAX Native",
    target: "Pro Tools Intro (macOS and Windows)",
  },
  {
    detail: `pluginval at strictness 10 on every VST3 and macOS Audio Unit on ${runners}.`,
    scope: "Automated VST3 & AU",
    target: "pluginval (strictness 10)",
  },
  {
    detail: `Apple’s auval -strict on every macOS Audio Unit on ${RUNNER_NAMES[platforms.macos.runner] ?? platforms.macos.runner}.`,
    scope: "Automated Audio Unit",
    target: "auval (macOS)",
  },
  {
    detail: `clap-validator and our own CLAP host probe on every CLAP on ${runners}.`,
    scope: "Automated CLAP",
    target: "clap-validator & CLAP probe",
  },
  {
    detail: `Every standalone app is launched and checked after installation on ${runners}.`,
    scope: "Standalone app",
    target: "macOS, Windows & Ubuntu",
  },
];

export const CLAP_FOLDERS: readonly {
  readonly platform: string;
  readonly paths: readonly string[];
}[] = [
  {
    paths: ["/Library/Audio/Plug-Ins/CLAP", "~/Library/Audio/Plug-Ins/CLAP"],
    platform: platforms.macos.name,
  },
  {
    paths: [String.raw`C:\Program Files\Common Files\CLAP`],
    platform: platforms.windows.name,
  },
  {
    paths: ["~/.clap", "/usr/lib/clap"],
    platform: PLATFORM_NAMES.linux,
  },
];

// What every release runs before it ships (release.yml), and the host used for the editor footage.
export const testedHosts = (product: Pick<Product, "slug">): string[] => {
  const hosts = [
    `pluginval at strictness 10 on every VST3 and macOS Audio Unit, auval on the Audio Unit, clap-validator on the CLAP and a launch of the app, on ${runners}, before each release`,
  ];
  const host = PRODUCT_MEDIA[product.slug]?.video?.editorHost;
  if (host !== undefined) {
    hosts.push(`${host} on macOS, where the editor footage was recorded`);
  }
  return hosts;
};
