# Release a studio product

1. Merge the product changes with its new three-part version in the product’s top-level CMakeLists.txt. This version becomes the plug-in version, package filenames and product-scoped release tag.
Add its musician-facing changes in `products/<product>/docs/releases/<version>.md`. The workflow publishes that file with the source link and verification instructions.

2. To qualify a private release candidate, in GitHub Actions open **Studio release**, select **Run workflow**, keep the branch on **main** and choose the product. From any authenticated terminal, the equivalent command is `gh workflow run release.yml -R seandearnaley/human-being-audio --ref main -f product=livecut-redux`. Use the catalogue slug for the product you are shipping.
3. GitHub builds and tests all three platforms, signs and installs their packages, checks the installed VST3 publisher and host class IDs, opens the installed standalone, opens the plug-ins in pluginval, and verifies the Windows uninstaller. macOS also validates the Audio Unit and loads a saved VST3 session from `fixtures/` to confirm old projects still recall.
4. When all three packages pass, the workflow verifies provenance and attaches the catalogue record and checksums to the draft. Maintainers can download the exact signed files with `gh release download <product>/v<version>`. The draft is visible to repository writers. After explicit release approval, publish the verified draft with **Publish a verified release** (`gh workflow run publish.yml -R seandearnaley/human-being-audio --ref main -f tag=<product>/v<version>`), which also runs **Verify live downloads**. Don't publish with `gh release edit`: for a paid product that would make its installers public, and a published release can't be changed. To build and publish in one previously approved run, pass `-f publish=true` when dispatching the workflow; it calls the same publish workflow.

   Each product's `tier` in `studio.json` is `free` or `paid`. A free product publishes all three packages. For a paid product, the publish workflow verifies the macOS and Windows installers against `SHA256SUMS` and their attestations, uploads them to the Polar store with `store.py`, adds them to the product's downloadables benefit and to the benefit of every All Plugins edition that holds the product, and deletes them from the draft before publishing. It deletes them only after delivering to the production store (`POLAR_SERVER=production`): while the store is the Polar sandbox, the sandbox gets a rehearsal copy (a failed rehearsal is a warning, not a stop) and the installers stay on the public release, as before the store. The Linux archive, `release.json`, `SHA256SUMS` and the attestations stay public, so buyers can verify what the store delivered.

5. After publication, **Verify live downloads** opens the production site in Chromium and waits for the product card to show the published version. It clicks the macOS, Windows and Ubuntu links, checks the downloaded bytes against the attested release manifest, and runs `gh release verify-asset` on each file. For a paid installer that left the release for the store, it checks instead that the card has no link for it and that its Buy link opens the product's checkout. The job log records the filename, size and verified SHA-256 for each platform.

A red download check means the release is already published. After fixing the site, rerun the failed job or dispatch **Verify live downloads** for the tag currently served by the site. This dispatch verifies the published files using read access to the release and its attestations.

```sh
gh workflow run verify-downloads.yml --ref main -f tag=pole-field/v0.1.0
```

Each release contains a universal macOS PKG, a Windows x64 installer, an Ubuntu 26.04 x86_64 archive, SHA256SUMS and release.json. Verify a downloaded file with `gh attestation verify FILE -R seandearnaley/human-being-audio`. Clone the source at the commit recorded in release.json as described in the repository README.

## Build the All Plugins bundle

The bundle sells in yearly editions, paid once: **All Plugins 2027** holds every paid product whose `firstEdition` in `studio.json` is 2027 or earlier, which is every paid plug-in released so far and every one released during 2027. A product stays in every edition from its `firstEdition` on, so an edition's owners get each later version of its plug-ins. A plug-in first released in 2028 has `"firstEdition": 2028` and comes with All Plugins 2028 onwards. `store.bundle.edition` in `studio.json` names the edition on sale; the website sells it, and `bundle.py` and `store.py` default to it. Each edition is its own Polar product with its own downloadables benefit, keyed `edition-<year>` in `POLAR_BENEFITS` and in the website's `POLAR_PRODUCT_IDS`.

Buyers of an All Plugins edition get one installer per platform holding every paid plug-in, and tick the ones they want: Installer's Installation Type screen on macOS (one preselected checkbox per plug-in), the components page on Windows. Each plug-in installs exactly what its own installer installs, in the same places and under the same macOS package identifiers and Windows uninstall entry, so a product's own installer and the bundle update and remove each other's copies. On Windows each plug-in gets its own entry in Installed apps. On Linux the archive holds one directory per plug-in and an `INSTALL.txt`.

1. Release each paid product first. The bundle takes every product in the edition's newest published release (its highest `<product>/vX.Y.Z` tag that is neither a draft nor a prerelease) and stops if one has none, unless dispatched with **allow-unreleased**, which leaves such products out and lists them in the run summary.
2. In GitHub Actions open **All Plugins bundle**, select **Run workflow** on **main**, or run `gh workflow run bundle.yml -R seandearnaley/human-being-audio --ref main`. The edition defaults to the one on sale; pass `-f edition=2027` to rebuild an earlier edition's installers, for example after one of its products ships a fix. The version defaults to today's UTC date (`2026.12.2`); pass `-f version=2026.12.3` to make a second bundle the same day, since the store lists every delivered file by name.
3. The workflow reads each chosen release's `release.json`, checks out the tag, confirms it is the recorded source commit, and builds and tests that product on all three platforms with the steps `release.yml` uses (`test_bundle.py` keeps them identical). It stages each platform's unsigned plug-ins in a private draft release, `bundle-staging/<run id>`. Then one job per platform signs every plug-in, builds the installer and qualifies it:
   - macOS: Developer ID Application signs every bundle, `macos-bundle.sh` builds the PKG, Developer ID Installer signs it and `notarize.sh --bundle` notarizes and staples it. `macos-bundle-test.sh` checks that Installer lists one visible, preselected choice per plug-in, installs only the last plug-in and checks nothing else arrived, installs everything and checks each bundle's signature and VST3 identity, and runs the first plug-in through auval, the standalone check and pluginval.
   - Windows: Artifact Signing signs every standalone and VST3, NSIS builds `windows-bundle.nsi` with the sections `bundle.py nsis` writes, and Artifact Signing signs the uninstaller and the installer. `windows-bundle-test.ps1` installs only the last plug-in (`/S /PLUGINS=<product>`) and removes it with its own uninstaller, runs `windows-test.ps1` on the first plug-in after a full silent install, checks every other plug-in's signatures, Installed apps entry and VST3 identity, and uninstalls each one.
   - Ubuntu: `linux-bundle.sh` builds the archive, the job checks every VST3's identity and runs the first plug-in's standalone and pluginval.
4. A run without **deliver** stops there and leaves the tested installers in the private draft. Download them with `gh release download bundle-staging/<run id> -R seandearnaley/human-being-audio -p 'Human-Being-Audio-All-Plugins-*'`, and delete the draft with `gh release delete bundle-staging/<run id> --yes` when done. Never publish it: it holds the paid plug-ins.
5. With **deliver** (`-f deliver=true`), after all three platforms pass, the workflow attests the three installers, uploads them with `store.py deliver-bundle --edition <year>` to that edition's downloadables benefit only, keeping earlier bundles listed, and deletes the staging draft. Buyers verify a download with `gh attestation verify FILE -R seandearnaley/human-being-audio`.

### Open a new edition

Open next year's edition before the first plug-in that belongs to it ships, so that release reaches it:

1. In Polar create the product **All Plugins 2028** (one-time price) with a new File Downloads benefit. Polar won't create one without a file, so start it with a short read-me naming the edition's plug-ins and the source repository, as each benefit was started.
2. Add `"edition-2028": "<benefit id>"` to the **release** environment's `POLAR_BENEFITS` variable, and `"edition-2028": "<product id>"` to the website's `POLAR_PRODUCT_IDS` in Vercel. From then on `store.py deliver` adds every paid release to the new edition too, even before it goes on sale.
3. In GitHub Actions run **Open an All Plugins edition** with `year` 2028 (`gh workflow run edition.yml -R seandearnaley/human-being-audio --ref main -f year=2028`). It copies every installer the edition's products' own buyers can download into the edition's benefit, leaving archived files and the products' read-me notes out.
4. Run **All Plugins bundle** with `-f edition=2028 -f deliver=true` to add the edition's own installers.
5. Set `store.bundle.edition` to 2028 in `studio.json` and give each new plug-in `"firstEdition": 2028`. Merging puts the new edition on the website.

Polar can't limit a discount to an earlier edition's owners, so offer them next year's edition with a discount code sent to them, limited in uses and with an end date.

Why rebuild: publishing a paid release deletes its macOS and Windows installers from GitHub, and workflow artifacts can be downloaded by anyone signed in to GitHub from a public repository, so neither can carry signed paid payloads to the bundle. Rebuilding each tag runs the product jobs in parallel (one per product and platform) and adds roughly one product release's time. The build steps are main's `release.yml` steps; the sources, CMake presets and build scripts are the tag's.

To try the macOS installer locally without signing, lay out `PAYLOADS/<product>/` with `VST3/`, `AU/`, `Standalone/`, `LICENSE` and `README.md` from each product's universal Release build, write a manifest with `bundle.py plan`, and run `bash factory/release/macos-bundle.sh PAYLOADS bundle.json dist --unsigned`. `installer -showChoicesXML -pkg dist/<file>.pkg -target /` prints what the Installation Type screen shows.

The Windows installer also compiles on macOS or Linux with NSIS 3.13 (`brew install makensis`), as a check that the script and generated sections build. Export the variables `bundle.py env MANIFEST` prints, plus `PAYLOADS` (each product's Windows `VST3/`, `Standalone/`, `LICENSE` and `README.md`), `BUNDLE_SECTIONS` (written by `bundle.py nsis MANIFEST FILE`) and `GITHUB_WORKSPACE` (a folder holding `design/studio/*.bmp` and an empty `dist/`). Put a `pwsh` that exits 0 on `PATH` in place of the uninstaller signing, then run `makensis -WX factory/release/windows-bundle.nsi` under a UTF-8 locale such as `LC_ALL=en_US.UTF-8`: Homebrew's makensis crashes with `std::bad_alloc` under the `C` locale.

## Scripts in this directory

The release workflow (`.github/workflows/release.yml`) runs these from the repository root. They read the product from environment variables that `release.py env` exports (`PRODUCT`, `NAME`, `VERSION`, `TAG`, `PUBLISHER`, `WEBSITE`, `BUNDLE`, `ARTIFACTS`, `MACOS_FILE`, `WINDOWS_FILE`, `LINUX_FILE`).

| Script | Purpose |
| --- | --- |
| `release.py env\|notes\|record <product>` | Reads the version from the product's `CMakeLists.txt` and the identity from `studio.json`. `env` exports the variables above to `$GITHUB_ENV`, `notes` prints the release notes, `record` writes `dist/release.json` and `dist/SHA256SUMS`. |
| `release.py store-files <product> [--record release.json]` | Prints the installers a paid product sells through the store (none for a free product), named from the draft's record when given. |
| `store.py deliver <product> FILE...` | Uploads the files to Polar and adds them to the product's downloadables benefit and to each edition's that holds the product, keeping earlier versions listed. A file one of those benefits already lists under the same name and SHA-256 is reused rather than uploaded again, so a rerun after a delivery that stopped part way lists each installer once (`deliver-bundle` does the same). Stops before uploading if a benefit from the product's `firstEdition` through the edition on sale is missing, and fails if a benefit does not list the new files once updated. Polar replaces a benefit's whole file list on each write, so `publish.yml`, `bundle.yml`'s deliver job and `edition.yml` wait in one concurrency queue, `studio-polar-benefits`. |
| `store.py deliver-bundle [--edition YEAR] FILE...` | Uploads one edition's All Plugins installers and adds them to that edition's benefit only. Refuses any other file, including another edition's installers. |
| `store.py open-edition YEAR` | Adds every installer the edition's products' buyers can download to the edition's benefit (`edition.yml`): each product's macOS and Windows installers, not the read-me note its benefit was started with. |
| `bundle.py latest\|plan [--edition YEAR]\|env\|rows\|field\|summary\|distribution\|choices\|check-choices\|nsis\|sign-list\|install-txt` | The bundle: picks the newest published release of each product in the edition (`latest`), checks the releases' records into the manifest `bundle.json` (`plan`), and writes everything the platform scripts read from it. |
| `notarize.sh` / `notarize.sh --bundle MANIFEST PAYLOADS` | macOS: imports the signing certificates into a temporary keychain, runs `macos.sh --sign` (or `macos-bundle.sh --sign`), notarizes and staples the PKG. For a product it then installs the PKG and checks the installed signatures. |
| `macos.sh ARTIFACTS VERSION OUTPUT --sign APPLICATION_ID INSTALLER_ID \| --unsigned` | Builds the universal PKG (VST3, AU, app and notices). `--unsigned` gives a local test package. Needs `PRODUCT`, `NAME` and `BUNDLE`. |
| `macos-components.sh ARTIFACTS VERSION PACKAGES --sign APPLICATION_ID \| --unsigned` | Signs one product's bundles and builds its component packages, `<product>-vst3.pkg`, `-au.pkg`, `-app.pkg` and `-notices.pkg`. Called by `macos.sh` and `macos-bundle.sh`. |
| `macos-bundle.sh PAYLOADS MANIFEST OUTPUT --sign APPLICATION_ID INSTALLER_ID \| --unsigned` | Builds the All Plugins PKG from every product's component packages, with one choice per plug-in. |
| `macos-bundle-test.sh MANIFEST PKG` | Qualifies the bundle PKG: the choices Installer lists, a one-plug-in install, the full install's signatures and identities, and auval, standalone and pluginval for the first plug-in. |
| `macos-welcome.py` | Adds the welcome panel and background to the PKG's `distribution.xml`. Called by `macos.sh` and, with `--bundle MANIFEST`, by `macos-bundle.sh`. |
| `audio-input.entitlements` | Hardened Runtime entitlement for standalones that process live input. |
| `windows.nsi` | NSIS installer. `sign-uninstaller.ps1` signs the uninstaller it embeds. |
| `windows-bundle.nsi` | NSIS All Plugins installer: a components page with one section per plug-in (`bundle.py nsis`), each installed as `windows.nsi` installs it, with its own uninstall entry. `/S /PLUGINS=a,b` installs only those plug-ins. |
| `windows-bundle-test.ps1 -Manifest bundle.json` | Windows: installs one chosen plug-in and uninstalls it, runs `windows-test.ps1` on the first plug-in, checks every other plug-in, then uninstalls everything. |
| `windows-test.ps1` | Windows: installs silently, checks signatures and registry metadata, opens the standalone (`verify_windows_editor.py`), runs `verify_product.py` and pluginval, scans the event log for crashes, then uninstalls. |
| `windows-common.ps1` | `Test-Signature` and `Invoke-Installer`, which `windows-test.ps1` and `windows-bundle-test.ps1` dot-source. |
| `linux.sh` | Builds the Ubuntu archive with `INSTALL.txt`. |
| `linux-bundle.sh PAYLOADS MANIFEST OUTPUT` | Builds the All Plugins Ubuntu archive: one directory per plug-in and one `INSTALL.txt`. |
| `standalone-mac.swift`, `standalone-linux.py` | Launch the installed standalone and wait for its window (Linux also checks that the editor painted). |
| `validate-installed.sh NAME VST3 STANDALONE` | macOS and Ubuntu: runs one installed plug-in through auval (macOS), the standalone check and pluginval, for `release.yml` and for the first plug-in of each bundle test. Needs `RUNNER_OS`. |
| `verify_product.py <product> <bundle.vst3> [--version X.Y.Z]` | Checks the installed `moduleinfo.json` name, version, publisher and class IDs against `studio.json`. `--version` expects a released version other than the catalogue's. |
| `verify_recall.py <product> <bundle.vst3>` | Loads `fixtures/<product>.vststate` into the installed VST3 and compares the parameters in `fixtures/parameters.json`. Needs `pedalboard` 0.9.26. |
| `pluginval.sh PLUGIN` / `pluginval.sh --fetch DIR` | The one pinned, checksum-verified pluginval. Needs `RUNNER_OS`. |
| `test_release.py`, `test_store.py`, `test_bundle.py`, `test_recall.py`, `test_linux_window.py` | Unit tests: `python3 -m unittest discover -s factory/release`. `fixtures/bundle-choices.plist` is Installer's real `-showChoicesXML` answer for a bundle PKG. It is a partial capture: 9 plug-ins, without Bench. Its test checks the listing against the fixture's own choices, not the catalogue, so it still passes as products are added. |

A new product needs `fixtures/<product>.vststate` with its expected values in `fixtures/parameters.json`, an entry in the `product` options of `release.yml`, and its two VST3 class IDs in the table in `test_release.py` (`ProductIdentityTests`); the unit tests fail without them.

## Investigating a slow or failed qualification

Report the product, platform, failed step and run link when the error appears. For a DAW crash, capture the host PID and its crash record, reproduce the smallest failing gesture with one plugin, and run that gesture against the fix before resuming family checks. A publication hold leaves diagnosis and repair active.

Start desktop validation as each platform asset arrives. Record the source commit and package SHA-256 alongside each result. A retry can reuse completed checks for those exact bytes. For a slow workflow, separate time in the runner queue from compile, CTest, notarization and installed-package checks using the Actions job timestamps.

## Signing credentials and access

Contributors need only the development toolchain. Signing runs on disposable GitHub-hosted machines. The **release** environment accepts only the main branch. Maintainers with workflow access can dispatch a release from any machine.

| Platform | What the workflow uses | What maintainers renew |
| --- | --- | --- |
| Apple | Developer ID Application signs the VST3, AU and app. Developer ID Installer signs the PKG. App Store Connect submits the PKG for notarization, then the workflow staples and checks the ticket. | Replace the two base64 PKCS#12 exports, their shared export password and identity names when the certificates change. Replace the notary key, key ID and issuer ID if rotated. |
| Windows | GitHub OIDC authenticates to Azure Artifact Signing. Its signer role covers the selected Public Trust profile. Microsoft timestamps the standalone EXE, the VST3 binary, the uninstaller and the installer. NSIS builds the installer. | Maintain the Azure identity validation and certificate profile. The environment contains Azure resource identifiers. Microsoft rotates the short-lived signing certificates. |
| Ubuntu | GitHub signs provenance for the final archive and the other release assets. | GitHub issues the workflow identity for each run. |
| Store | Publishing a paid product, delivering the bundle and opening an edition use `POLAR_ACCESS_TOKEN` (secret: an organization access token with `files:write`, `benefits:read` and `benefits:write`), `POLAR_SERVER` (`production`, or anything else for the sandbox) and `POLAR_BENEFITS` (JSON mapping each paid slug and each `edition-<year>` to its downloadables benefit id), all in the **release** environment. | Rotate the token before it expires. Add a benefit id when a product becomes paid or an edition opens. A new File Downloads benefit needs one file: the existing ones start with a note on the plug-in's licence and source. Polar's product form warns that a name suggesting physical goods breaks its policy, so Bench is named **Bench plug-in** there. |

To set the Apple export password, run `gh secret set MACOS_P12_PASSWORD --env release -R seandearnaley/human-being-audio` and enter it at the hidden prompt. The other Apple secret names are in the signing step of the workflow.

A packaging failure prevents publication. Open the failed step in Actions. After correcting an external credential, use **Re-run failed jobs**. A source fix needs a fresh run from the corrected commit. A draft for the same source commit can be resumed. An existing tag or a draft targeting different source prevents another run for that version.

[Apple notarization](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution) · [Microsoft Artifact Signing](https://github.com/Azure/artifact-signing-action) · [NSIS licensing](https://nsis.sourceforge.io/License) · [GitHub artifact attestations](https://docs.github.com/en/actions/how-tos/secure-your-work/use-artifact-attestations/use-artifact-attestations)
