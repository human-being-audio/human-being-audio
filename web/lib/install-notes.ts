import type { Product, ProductFamily } from "./catalog.ts";
import { PRODUCTS, STUDIO } from "./catalog.ts";
import type { Inline, Paragraph } from "./inline.ts";
import { LINUX_DISTRIBUTION } from "./requirements.ts";

// What each installer puts where and how to take it out again: the notes on the home page and under every
// plug-in's downloads (app/install-notes.tsx), and the Install section of each manual, which every installer
// carries (lib/manual-document.ts).

export interface InstallNote {
  id: "macos" | "windows" | "linux" | "verify";
  title: string;
  paragraphs: readonly Paragraph[];
}

type InstallProduct = Pick<Product, "family" | "name" | "slug">;

const MACOS = `macOS ${STUDIO.platforms.macos.minimum} or later`;
const LINUX_ARCHITECTURES = STUDIO.platforms.linux.architectures.join("/");
const REPOSITORY_SLUG = new URL(STUDIO.repository).pathname.slice(1);
const SUPPORT = `/Library/Application Support/${STUDIO.publisher}`;

const SPELLED = [
  "zero",
  "one",
  "two",
  "three",
  "four",
  "five",
  "six",
  "seven",
  "eight",
  "nine",
  "ten",
  "eleven",
  "twelve",
  "thirteen",
  "fourteen",
  "fifteen",
];

export const spell = (n: number): string => SPELLED[n] ?? String(n);

const names = (family: ProductFamily): string =>
  new Intl.ListFormat("en").format(
    PRODUCTS.filter((p) => p.family === family).map((p) => p.name)
  );

const AU_TYPE: Record<ProductFamily, string> = {
  effect: "Audio Unit Music Effect",
  instrument: "Audio Unit instrument",
  midi: "Audio Unit MIDI FX",
};

const companionNames = (slug: Product["slug"]): string[] => {
  const entry = STUDIO.products[slug];
  if (!("companions" in entry)) {
    return [];
  }
  return Object.values(entry.companions).map((companion) => companion.name);
};

const macosUninstall = (product: InstallProduct | undefined): Paragraph => {
  if (product === undefined) {
    return [
      "To uninstall a plug-in, quit your host and remove its bundles from ",
      { code: "/Library/Audio/Plug-Ins/Components" },
      ", ",
      { code: "/Library/Audio/Plug-Ins/VST3" },
      ", ",
      { code: "/Library/Audio/Plug-Ins/CLAP" },
      ", ",
      { code: "/Applications" },
      " and ",
      { code: SUPPORT },
      ".",
    ];
  }
  const bundles = [product.name, ...companionNames(product.slug)];
  return [
    "To uninstall, quit your host and move ",
    ...bundles.flatMap((name): Inline[] => [
      { code: `/Library/Audio/Plug-Ins/Components/${name}.component` },
      ", ",
    ]),
    ...bundles.flatMap((name): Inline[] => [
      { code: `/Library/Audio/Plug-Ins/VST3/${name}.vst3` },
      ", ",
    ]),
    ...bundles.flatMap((name): Inline[] => [
      { code: `/Library/Audio/Plug-Ins/CLAP/${name}.clap` },
      ", ",
    ]),
    { code: `/Applications/${product.name}.app` },
    " and ",
    { code: `${SUPPORT}/${product.name}` },
    " to the Trash.",
  ];
};

const macosNotes = (product: InstallProduct | undefined): Paragraph[] => {
  const auType =
    product === undefined
      ? `Audio Unit (Music Effect for ${names("effect")}, MIDI FX for ${names("midi")})`
      : AU_TYPE[product.family];
  const requires =
    product === undefined
      ? `All ${spell(PRODUCTS.length)} plugins require ${MACOS} and contain`
      : `${product.name} requires ${MACOS} and contains`;
  const notes: Paragraph[] = [
    [
      `Close your host and open the signed, notarized PKG. It installs the ${auType}, the VST3 and the CLAP in the system Audio Plug-Ins folder and the standalone in Applications — click Customize on the Installation Type screen to pick formats. ${requires} universal Apple Silicon and Intel binaries.`,
    ],
    macosUninstall(product),
  ];
  if (product === undefined || product.slug === "tract-form") {
    notes.push([
      "If Tract Form still shows the old publisher, quit your host. In ",
      { code: "~/Library/Audio/Plug-Ins" },
      ", check VST3 and Components for older Tract Form bundles. Move those copies to a backup folder outside the plug-in folders, then reopen your host and rescan.",
    ]);
  }
  // products/livecut-redux/packaging/macos/scripts/preinstall
  if (product?.slug === "livecut-redux") {
    notes.push([
      "Before it installs, the PKG removes Livecut 0.1.0 to 1.0.0-beta.1 from ",
      { code: "/Library/Audio/Plug-Ins" },
      " and ",
      { code: "/Applications" },
      ", since Livecut Redux has the same plug-in IDs and a host would list it twice. Anything else called Livecut, such as the original 2004 Livecut, stays.",
    ]);
  }
  return notes;
};

// `product` narrows the macOS note to that plug-in's Audio Unit type and exact uninstall bundle paths.
export const installNotes = (product?: InstallProduct): InstallNote[] => [
  { id: "macos", paragraphs: macosNotes(product), title: "macOS" },
  {
    id: "windows",
    paragraphs: [
      [
        `Close your host and run the signed x64 installer. It puts the VST3 and CLAP plug-ins in the system VST3 and CLAP folders and adds the standalone to the ${STUDIO.publisher} Start menu folder. Use Installed apps to uninstall.`,
      ],
    ],
    title: "Windows",
  },
  {
    id: "linux",
    paragraphs: [
      [
        // factory/release/linux-install.sh, which linux.sh and linux-bundle.sh pack as install.sh
        `On ${LINUX_DISTRIBUTION} (${LINUX_ARCHITECTURES}), extract the archive, close your host and run `,
        { code: "./install.sh" },
        " in the extracted folder. Without sudo, it puts the VST3 in ",
        { code: "~/.vst3" },
        ", the CLAP in ",
        { code: "~/.clap" },
        " and the standalone in ",
        { code: "~/.local/bin" },
        ", and says what it replaced. Rescan in your host. ",
        { code: "./install.sh --uninstall" },
        " removes what it installed and nothing else.",
      ],
    ],
    title: "Ubuntu",
  },
  {
    id: "verify",
    paragraphs: [
      [
        "Compare its SHA-256 with the value under Files and checksums. The GitHub release also includes SHA256SUMS and build provenance. Check provenance with ",
        { code: `gh attestation verify FILE --repo ${REPOSITORY_SLUG}` },
        ".",
      ],
    ],
    title: "Verify a download",
  },
];
