import type { Product, ProductFamily } from "../lib/catalog.ts";
import { PRODUCTS, STUDIO } from "../lib/catalog.ts";

const REPOSITORY_SLUG = new URL(STUDIO.repository).pathname.slice(1);
const FORMER_SLUG = new URL(STUDIO.formerRepository).pathname.slice(1);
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

interface InstallNotesProps {
  product?: Pick<Product, "family" | "name" | "slug">;
}

// The same notes on the home page (#install) and under every plug-in's downloads. `product`
// narrows the macOS note to that plug-in's Audio Unit type.
const InstallNotes = ({ product }: InstallNotesProps) => {
  const auType =
    product === undefined
      ? `Audio Unit (Music Effect for ${names("effect")}, MIDI FX for ${names("midi")})`
      : AU_TYPE[product.family];
  return (
    <div className="faq">
      <details>
        <summary>macOS</summary>
        <div className="faq__body">
          <p>
            Close your host and open the signed, notarized PKG. It installs the{" "}
            {auType} and the VST3 in the system Audio Plug-Ins folder and the
            standalone in Applications.{" "}
            {product === undefined
              ? `All ${spell(PRODUCTS.length)} plugins`
              : product.name}{" "}
            require macOS 12 or later and contain universal Apple Silicon and
            Intel binaries.
          </p>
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
          On Ubuntu 26.04 x86_64, extract the archive and copy the entire .vst3
          directory into <code>~/.vst3/</code>. Rescan in your host. The
          standalone runs from the extracted Standalone folder.
        </div>
      </details>
      <details>
        <summary>Verify a download</summary>
        <div className="faq__body">
          Compare its SHA-256 with the value under Files and checksums. The
          GitHub release also includes SHA256SUMS and build provenance. Check
          provenance with{" "}
          <code>gh attestation verify FILE --repo {REPOSITORY_SLUG}</code>. If
          it finds no attestation, the file was built before the repository
          moved on December 4, 2026: use{" "}
          <code>
            gh attestation verify FILE --owner {FORMER_SLUG.split("/")[0]}{" "}
            --signer-repo {FORMER_SLUG}
          </code>
          .
        </div>
      </details>
    </div>
  );
};

export default InstallNotes;
