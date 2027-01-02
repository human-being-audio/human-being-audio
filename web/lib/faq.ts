import type { Platform } from "./catalog.ts";

// The questions a buyer asks before paying. Every place that sells a paid plug-in or the bundle
// links here (tests/faq.test.ts).
export const FAQ_PATH = "/faq";
// The FAQ's answer on single plug-ins counting towards the bundle, which the home page's bundle
// section links (tests/store.test.ts).
export const FAQ_CREDIT_PATH = `${FAQ_PATH}#credit`;

// What each platform's installer holds of a plug-in: factory/release/release.py's
// PLATFORM_FORMATS, which tests/faq.test.ts keeps this equal to.
export const INSTALLER_FORMATS: Record<Platform, readonly string[]> = {
  linux: ["VST3", "CLAP", "Standalone"],
  macos: ["VST3", "AU", "CLAP", "Standalone", "AAX"],
  windows: ["VST3", "CLAP", "Standalone", "AAX"],
};

const FORMAT_NAMES: Record<string, string> = {
  AAX: "AAX (Pro Tools)",
  AU: "Audio Unit (AUv2)",
  Standalone: "standalone app",
  VST3: "VST3",
};

export const formatList = (platform: Platform): string =>
  new Intl.ListFormat("en").format(
    INSTALLER_FORMATS[platform].map((format) => FORMAT_NAMES[format] ?? format)
  );
