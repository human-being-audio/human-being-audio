import type { Product, ProductFamily } from "../lib/catalog.ts";
import { PRODUCTS, STUDIO } from "../lib/catalog.ts";
import { LINUX_DISTRIBUTION } from "../lib/requirements.ts";

const MACOS = `macOS ${STUDIO.platforms.macos.minimum} or later`;
const LINUX_ARCHITECTURES = STUDIO.platforms.linux.architectures.join("/");

const REPOSITORY_SLUG = new URL(STUDIO.repository).pathname.slice(1);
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

interface InstallNotesProps {
  product?: Pick<Product, "family" | "name" | "slug">;
}

// The same notes on the home page (#install) and under every plug-in's downloads. `product`
// narrows the macOS note to that plug-in's Audio Unit type and exact uninstall bundle paths.
const InstallNotes = ({ product }: InstallNotesProps) => {
  const auType =
    product === undefined
      ? `Audio Unit (Music Effect for ${names("effect")}, MIDI FX for ${names("midi")})`
      : AU_TYPE[product.family];
  const companions = product === undefined ? [] : companionNames(product.slug);
  const bundleNames =
    product === undefined ? [] : [product.name, ...companions];
  return (
    <div className="faq">
      <details>
        <summary>macOS</summary>
        <div className="faq__body">
          <p>
            Close your host and open the signed, notarized PKG. It installs the{" "}
            {auType} and the VST3 in the system Audio Plug-Ins folder and the
            standalone in Applications — click Customize on the Installation
            Type screen to pick formats.{" "}
            {product === undefined
              ? `All ${spell(PRODUCTS.length)} plugins require ${MACOS} and contain`
              : `${product.name} requires ${MACOS} and contains`}{" "}
            universal Apple Silicon and Intel binaries.
          </p>
          {product === undefined ? (
            <p>
              To uninstall a plug-in, quit your host and remove its bundles from{" "}
              <code>/Library/Audio/Plug-Ins/Components</code>,{" "}
              <code>/Library/Audio/Plug-Ins/VST3</code>,{" "}
              <code>/Applications</code> and{" "}
              <code>/Library/Application Support/Human Being Audio</code>.
            </p>
          ) : (
            <p>
              To uninstall, quit your host and move{" "}
              {bundleNames.map((name) => (
                <span key={`${name}-au`}>
                  <code>
                    /Library/Audio/Plug-Ins/Components/{name}.component
                  </code>
                  ,{" "}
                </span>
              ))}
              {bundleNames.map((name) => (
                <span key={`${name}-vst3`}>
                  <code>/Library/Audio/Plug-Ins/VST3/{name}.vst3</code>,{" "}
                </span>
              ))}
              <code>/Applications/{product.name}.app</code> and{" "}
              <code>
                /Library/Application Support/Human Being Audio/{product.name}
              </code>{" "}
              to the Trash.
            </p>
          )}
          {(product === undefined || product.slug === "tract-form") && (
            <p>
              If Tract Form still shows the old publisher, quit your host. In{" "}
              <code>~/Library/Audio/Plug-Ins</code>, check VST3 and Components
              for older Tract Form bundles. Move those copies to a backup folder
              outside the plug-in folders, then reopen your host and rescan.
            </p>
          )}
        </div>
      </details>
      <details>
        <summary>Windows</summary>
        <div className="faq__body">
          Close your host and run the signed x64 installer. It puts the VST3 in
          the system VST3 folder and adds the standalone to the Human Being
          Audio Start menu folder. Use Installed apps to uninstall.
        </div>
      </details>
      <details>
        <summary>Ubuntu</summary>
        <div className="faq__body">
          On {LINUX_DISTRIBUTION} ({LINUX_ARCHITECTURES}), extract the archive
          and copy the entire .vst3 directory into <code>~/.vst3/</code>. Rescan
          in your host. The standalone runs from the extracted Standalone
          folder.
        </div>
      </details>
      <details>
        <summary>Verify a download</summary>
        <div className="faq__body">
          Compare its SHA-256 with the value under Files and checksums. The
          GitHub release also includes SHA256SUMS and build provenance. Check
          provenance with{" "}
          <code>gh attestation verify FILE --repo {REPOSITORY_SLUG}</code>.
        </div>
      </details>
    </div>
  );
};

export default InstallNotes;
