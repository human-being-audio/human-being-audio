# Release a studio product

1. Merge the product changes with its new three-part version in the product’s top-level CMakeLists.txt. This version becomes the plug-in version, package filenames and product-scoped release tag.
Add its musician-facing changes in `products/<product>/docs/releases/<version>.md`. The workflow publishes that file with the source link and verification instructions.

2. To qualify a private release candidate, in GitHub Actions open **Studio release**, select **Run workflow**, keep the branch on **main** and choose the product. From any authenticated terminal, the equivalent command is `gh workflow run release.yml -R human-being-audio/human-being-audio --ref main -f product=livecut-redux`. Use the catalogue slug for the product you are shipping.
3. GitHub builds and tests all three platforms, signs and installs their packages, checks the installed VST3 publisher and host class IDs, opens the installed standalone, opens the plug-ins in pluginval at strictness 10, and verifies the Windows uninstaller. macOS also validates the Audio Unit and loads a saved session from `fixtures/` into the VST3 and the Audio Unit to confirm old projects still recall.
4. After qualification GitHub holds a private draft for repository writers. It contains three installers, `release.json` and `SHA256SUMS`. **Studio release** attests all five files at the workflow commit. For a pinned build, the attested record links that commit to the source used for every installer. The record includes the tier and stage, which must still agree with main. A draft made before those fields were recorded needs fresh qualification under a new version.

   Use **Publish a verified release** on **main**. Give the exact tag and an explicit action. Never publish by hand or run `gh release edit`. Published releases are immutable.

   - **Rehearse a paid delivery** with `gh workflow run publish.yml --ref main -f tag=<product>/v<version> -f action=rehearse` and the **release** environment configured for `POLAR_SERVER=sandbox`. Use the corresponding sandbox token and benefit IDs. The workflow verifies the uploaded files in Polar, leaves every draft asset in place and skips the archive and live checks. A rehearsal failure fails the job.
   - **Publish after approval** with `gh workflow run publish.yml --ref main -f tag=<product>/v<version> -f action=publish`. The immediate option `-f publish=true` on **Studio release** uses this same gate. Free releases keep all installers public. Free experiments keep them too and skip live checks because they appear only in the lab.
   - **Paid publication requires `POLAR_SERVER=production`** and the matching production credentials and benefits. After checking the files, hashes and attestations, the workflow saves all five originals in the private installer archive. It delivers the installers to the product and each eligible All Plugins edition, including those already set up for a future year. It reads back each benefit and requires one active, uploaded, unflagged installer per platform matching the attested name, size and SHA-256. Only then does it remove the installers, check that exactly the two verified records remain and publish.

5. After publication of a listed product, **Verify live downloads** opens the production site in Chromium and waits for the product card to show the published version. It clicks the macOS, Windows and Ubuntu links, checks the downloaded bytes against the attested release manifest, and runs `gh release verify-asset` on each file. For a paid installer that left the release for the store, it checks instead that the card has no link for it, that its Buy link points at the product's checkout (`/api/checkout?item=<product>`, marked `nofollow`), and that `/api/store` reports the product configured, live, priced as in `studio.json`, granting a benefit, offering the optional email checkbox, and named as in `studio.json`. It doesn't follow the link, which would open a real checkout in the store: the daily **Store watch** also checks every benefit's uploaded files. The job log records the filename, size and verified SHA-256 for each platform.

### Build optional Ableton Live 12 VST3 layouts

Run `python3 factory/release/live_layouts.py /path/to/staging` from the repository root. Append catalogue slugs such as `nitride diptych kindred` for a subset. A new staging folder contains a default configuration and a one-chain Rack per macro product. The command also accepts a Live User Library and keeps existing files. Use an empty staging directory for each package so that old files cannot mask a change.

The generator reads the current parameter references and class IDs. The XML template comes from an empty Rack in Live 12.4.17. Check the [bank order and automation workflow](../../docs/Host-Automation.md) on a fresh device and after reopening a saved Set. Run `python3 -m unittest discover -s factory/release -p test_live_layouts.py` to check every generated mapping.

### Recover a stopped publication

- Check the tag in GitHub Releases first. If it is still a draft, correct the reported configuration or service error and rerun **Publish a verified release** on main for that tag. Keep the original signed bytes. Rebuilding changes them. A retry reuses matching archived files and uploads already listed on a target benefit.
- Once any installer has left the draft, the retry downloads missing installers from the private archive. It verifies every attestation, archive digest and store benefit again, even when no installer remains on the draft. This path makes no new archive or store writes.
- If either private copy is incomplete, halt publication. Recover only the exact originals from the private archive or the matching store files using [the archive runbook](#keep-a-private-copy-of-every-delivered-installer). Check them against both original records and verify each attestation against the draft's target commit and `release.yml`. Restore the verified installers to the **private draft** if delivery needs to run again. Leave any conflicting copy untouched and reconcile its identity before retrying. If the original bytes cannot be proved, leave the draft private and qualify a new version.

A red download check means the release is already published. After fixing the site, rerun the failed job or dispatch **Verify live downloads** for the tag currently served by the site. This dispatch verifies the published files using read access to the release and its attestations.

```sh
gh workflow run verify-downloads.yml --ref main -f tag=pole-field/v0.1.0
```

Each release records a universal macOS PKG, a Windows x64 installer and an Ubuntu 26.04 x86_64 archive in SHA256SUMS and release.json. Verify a downloaded file with `gh attestation verify FILE -R human-being-audio/human-being-audio`. The repository moved from `seandearnaley/human-being-audio` to the organization on December 4, 2026, and GitHub keeps attestations made before then with the former owner: for an older file, use `gh attestation verify FILE --owner seandearnaley --signer-repo seandearnaley/human-being-audio`. Clone the source at the commit recorded in release.json as described in [Development](../../docs/DEVELOPMENT.md#first-build).

## A product's stage

Each product in `studio.json` has an optional `stage`. It decides what releases the product, what sells it and where the website shows it. `factory/catalog.py` reads it for every factory script, and the repo rules hold each product's fields to its stage.

| Stage | Built and tested in CI | Released | In the store | On the website |
| --- | --- | --- | --- | --- |
| `development` | yes | no: `release.yml` refuses it | no | no |
| `experiment` | yes | free, on GitHub | no | on the unlisted `/lab` page |
| none (released) | yes | yes | when its `tier` is `paid` | its page, manual and changelog |
| retired (in `studio.json`'s `archive`) | no: its code is deleted | no | no: archived in Polar | on `/archive` |

`PAID_PRODUCTS_LISTED` in `web/lib/listing.ts` decides whether the website lists the released `tier: paid` products at all. When it is `false`, none of them has a page, card, manual, changelog, price or Buy link, nothing links to one, `/api/checkout` refuses them and the All Plugins edition, and **Store watch** expects nothing on sale. They are still built, tested and released, and their installers still reach their Polar benefits. `factory/catalog.py` reads the same line (`paid_listed()`), so the factory scripts follow the site. To open sales after private qualification:

1. In Polar, under **Products**, show the archived products and unarchive every paid plug-in and the All Plugins edition on sale.
2. In one pull request, set `PAID_PRODUCTS_LISTED` to `true`. `npm test` in `web/` already runs every test both ways, so the pages, the store and the bundle are tested before the switch moves.

An experiment is always `tier: free`. Only a released product has a `price` and a `firstEdition`. A retired product's slug, name, bundle ID and plug-in codes, and its companions' too, are never used again. A host keys a plug-in's saved state to those identifiers, so a new plug-in using one would open in old sessions in the retired plug-in's place.

### Add a product in development

1. Add the product to `studio.json`'s `products` with `"stage": "development"` and the tier it will have. Leave out `price` and `firstEdition`. Pick a slug, name, bundle ID and plug-in code that no product has used, retired ones included.
2. Add its bullet to the `products/` list in `AGENTS.md`, its name to the marks in `TRADEMARKS.md`, and its two VST3 class IDs to `ProductIdentityTests` in `test_release.py`.
3. Run `python3 -m unittest discover -s factory/quality` and `python3 -m unittest discover -s factory/release`. Each failure says what is still missing.

CI builds and tests the product on every platform. It needs no release note, recall fixture or store setup until it is released.

### Open an experiment

1. Set its `stage` to `experiment` and its `tier` to `free`.
2. Add what a release reads:
   - its release note, `products/<slug>/docs/releases/<version>.md`
   - `fixtures/<slug>.vststate`, with its values in `fixtures/parameters.json`
   - its slug in `release.yml`'s `product` options, in `studio.json`'s order
   - a line in `LAB_NOTES` in `web/lib/lab.ts`, which its `/lab` entry shows
3. After it merges, release it as at the top of this guide. A free release publishes all three installers. The publish workflow skips **Verify live downloads**: that check reads a product's `/plugins` page, and an experiment has only its `/lab` entry.

### Release a product

1. For a paid product, set up the store before merging. Once it is released, the daily **Store watch** expects its benefit and its checkout's email-list checkbox, and `store.py deliver` stops if the benefit is missing.
   - In Polar, create the product at its price with a File Downloads benefit, started with a note on the plug-in's licence and source. Under **Checkout Page → Checkout Fields** add `email-updates` and leave **Required** off ([Email list](#email-list), step 5).
   - Add `"<slug>": "<benefit id>"` to the **release** environment's `POLAR_BENEFITS`.
   - Add `"<slug>": "<product id>"` to the website's `POLAR_PRODUCT_IDS` in Vercel.
2. In one pull request:
   - Remove the product's `stage`.
   - For a paid product, add `price` and `firstEdition`, and make its version at least 1.0.0.
   - Add the release note, recall fixture and `release.yml` option if it has none yet, and remove its `LAB_NOTES` line if it was an experiment.
   - Run both unit test suites, and run `npm test` in `web/`, which lists anything the product's page still needs.
3. After it merges, release it as at the top of this guide. A paid product joins the next nightly All Plugins bundle on its own.

### Make a paid product free

A free product's installers stay public on its GitHub release, so it needs a new release: the paid release's installers left it for the store.

1. In one pull request:
   - Set its `tier` to `free` and remove its `price` and `firstEdition`.
   - Bump its patch version and add the release note saying it is free.
   - Run both unit test suites and `npm test` in `web/`. The site reads the tier everywhere it offers, prices or lists the product.
2. After it merges and the website has deployed, release it as at the top of this guide. The free release keeps all three installers and **Verify live downloads** checks the card's links.
3. In Polar, open the product's menu under **Products** and choose **Archive**. Its buyers keep their downloads.
4. Remove the product's key from Vercel's `POLAR_PRODUCT_IDS` and from the **release** environment's `POLAR_BENEFITS`. The next nightly **All Plugins bundle** leaves it out on its own; edition owners keep the installers already delivered.

### Retire a product

A retired product's code is deleted, and its final release is given away free to everyone. Earlier buyers keep what they bought.

1. In one pull request:
   - Move the product's entry from `studio.json`'s `products` to its `archive`. Keep `name`, `bundle`, `manufacturerCode`, `pluginCode`, `license` and any `companions` (each with its `name`, `bundle` and `pluginCode`). Add `finalRelease`, the tag of its last published release (`<slug>/vX.Y.Z`), and `retired`, the date (`YYYY-MM-DD`).
   - Delete `products/<slug>/`.
   - Remove it from `release.yml`'s `product` options, `fixtures/` and `fixtures/parameters.json`, `ProductIdentityTests` and the `products/` list in `AGENTS.md`.
   - Keep its names in `TRADEMARKS.md`: the marks outlive the product.
   - Remove it from each edition's read-me note under `notes/edition-<year>/`.
   - Run both unit test suites and `npm test` in `web/`. Each failure names what is still left.
2. After it merges and the website has deployed, run **Retire a product**: `gh workflow run retire.yml -R human-being-audio/human-being-audio --ref main -f product=<slug>`. It gives away the final release. Add `-f tag=<slug>/vX.Y.Z` to give away an earlier one too.

   The free copy is a public release of its own, tagged `archive/<slug>/vX.Y.Z` on main: a workflow's token can't tag the original's commit, whose workflow files are no longer main's. Its notes link the original release and its source. The original release is immutable once published, so it can't take back the installers it left for the store. The workflow:
   - takes each installer from the original release where it is still there, and otherwise from the private installer archive
   - checks every file against the original's `SHA256SUMS`
   - uploads the files to a draft with that `SHA256SUMS` and `release.json`
   - publishes the draft without setting it as the latest release

   GitHub labels it **Latest** all the same, until the next product release is published. No release here is set as the latest, so GitHub shows the one on the newest commit, and the free release is tagged on main.

   Attestations are keyed to a file's digest, so the original release's attestations still verify each file. The run summary lists the files and the `gh attestation verify` lines. A rerun finishes a draft that stopped part way, and does nothing once the release is published. The `/archive` page links the installers from this release.
3. In Polar, open the product's menu under **Products** and choose **Archive**. It disappears from new checkouts, and its buyers keep their downloads. Don't edit its benefit: Polar's Update Benefit form drops all but the first 10 files.
4. Remove the product's key from Vercel's `POLAR_PRODUCT_IDS` and from the **release** environment's `POLAR_BENEFITS`. Until then, **Store watch** leaves that benefit alone and notes the key. With the key gone, `store.py credit` no longer counts the product's past single orders.
5. Run **Replace a store read-me note** for each edition whose note named the product.
6. Check that the next nightly **All Plugins bundle** run delivers a bundle without the product. Its summary says the product is retired.

## Build the All Plugins bundle

The bundle sells in yearly editions, paid once: **All Plugins 2027** holds every paid product whose `firstEdition` in `studio.json` is 2027 or earlier, which is every paid plug-in released so far and every one released during 2027. A product stays in every edition from its `firstEdition` on, so an edition's owners get each later version of its plug-ins. A plug-in first released in 2028 has `"firstEdition": 2028` and comes with All Plugins 2028 onwards. `store.bundle.edition` in `studio.json` names the edition on sale; the website sells it, and `bundle.py` and `store.py` default to it. Each edition is its own Polar product with its own downloadables benefit, keyed `edition-<year>` in `POLAR_BENEFITS` and in the website's `POLAR_PRODUCT_IDS`.

Buyers of an All Plugins edition get one installer per platform holding every paid plug-in in the edition plus the released free plug-ins from 2027 while the store is open, and tick the ones they want: Installer's Installation Type screen on macOS (one preselected checkbox per plug-in), the components page on Windows. Each plug-in installs exactly what its own installer installs, in the same places and under the same macOS package identifiers and Windows uninstall entry, so a product's own installer and the bundle update and remove each other's copies. On Windows each plug-in gets its own entry in Installed apps. On Linux the archive holds one directory per plug-in and an `INSTALL.txt`.

1. Release each paid product first. The bundle takes every product in the edition's newest published release (its highest `<product>/vX.Y.Z` tag that is neither a draft nor a prerelease) and stops if one has none, unless dispatched with **allow-unreleased**, which leaves such products out and lists them in the run summary.
2. In GitHub Actions open **All Plugins bundle**, select **Run workflow** on **main**, or run `gh workflow run bundle.yml -R human-being-audio/human-being-audio --ref main`. The edition defaults to the one on sale; pass `-f edition=2027` to rebuild an earlier edition's installers, for example after one of its products ships a fix. The version defaults to today's UTC date (`2026.12.2`); pass `-f version=2026.12.3` to make a second bundle the same day, since the store lists every delivered file by name.
3. The workflow reads each chosen release's `release.json` and, unless an earlier bundle built the same plug-ins ([What a bundle doesn't build again](#what-a-bundle-doesnt-build-again)), checks out the tag, confirms it is the recorded source commit, and builds and tests that product on all three platforms with the steps `release.yml` uses (`test_bundle.py` keeps them identical). Each tag passed those tests at its release, so on macOS and Ubuntu a test that fails here runs once more: when it passes, the run goes on with a `bundle tests` warning naming it. It stages each platform's unsigned plug-ins in a private draft release, `bundle-staging/<run id>`, with the product's LICENSE and, when the tag has `web/scripts/manual.ts`, the manual written from the tag's own sources. A release from before then gets the newest manual at packaging (`bundle.py manuals`), titled without a version and saying it may describe a newer version than the one installed. Then one job per platform signs every plug-in, builds the installer and qualifies it:
   - macOS: Developer ID Application signs every bundle, `macos-bundle.sh` builds the PKG, Developer ID Installer signs it and `notarize.sh --bundle` notarizes and staples it. `macos-bundle-test.sh` checks that Installer lists one visible, preselected choice per plug-in, installs only the last plug-in and checks nothing else arrived, installs everything and checks each bundle's signature and VST3 identity, and runs the first plug-in through auval, the standalone check, pluginval and, where its release built a CLAP, clap-validator.
   - Windows: Artifact Signing signs every standalone, VST3 and CLAP, NSIS builds `windows-bundle.nsi` with the sections `bundle.py nsis` writes, and Artifact Signing signs the uninstaller and the installer. `windows-bundle-test.ps1` installs only the last plug-in (`/S /PLUGINS=<product>`), registers it as a newer version and checks that a rerun leaves it alone, removes it with its own uninstaller, runs `windows-test.ps1` on the first plug-in after a full silent install, checks every other plug-in's signatures, Installed apps entry and VST3 identity, and uninstalls each one.
   - Ubuntu: `linux-bundle.sh` builds the archive, the job checks every VST3's identity and runs the first plug-in's standalone, pluginval and, where its release built a CLAP, clap-validator.

   A release from before CLAP recorded no formats in its `release.json`, so its plug-ins go into the bundle without a CLAP; `release.record` lists the formats since, and every packager and check reads them from the manifest (`bundle.py plugins` and `product-plugins`).
4. A run without **deliver** stops there and leaves the tested installers in the private draft. Download them with `gh release download bundle-staging/<run id> -R human-being-audio/human-being-audio -p 'Human-Being-Audio-All-Plugins-*'`. Never publish it: it holds the paid plug-ins. A run that fails or stops keeps its draft too, so `gh run rerun <run id> --failed` builds only what failed and delivers; each run's `sweep` job deletes the drafts of runs that ended three days ago or more, and a draft made a week ago or more whose run is gone.
5. With **deliver** (`-f deliver=true`), after all three platforms pass, the workflow attests the three installers, keeps a copy in the private installer archive, uploads them with `store.py deliver-bundle --edition <year>` to that edition's downloadables benefit only, on top of the list, with the bundle before it still listed and older ones archived, and deletes the staging draft. Buyers verify a download with `gh attestation verify FILE -R human-being-audio/human-being-audio` (an edition delivered before the move: see the note on older files above). Last, it replaces the edition's read-me note (`factory/release/notes/edition-<year>/`) with that text followed by the bundle's version and each plug-in's version, since the installers' names carry only the bundle's version. If that step fails, run **Replace a store read-me note** for `edition-<year>`, which lists the versions of the newest bundle in the installer archive.

### What a bundle doesn't build again

A bundle keeps the unsigned plug-ins it was packed from, its payloads, for the next one. They wait in the draft release `bundle-payloads` of the private installer archive, one `.tar.gz` for each product and platform, with `payloads.json` naming what each was built from. The next bundle uses a payload only when all of this is the same:

| What | How it is compared |
| --- | --- |
| The release: its version, tag, commit, plug-ins and formats. The commit fixes the product's sources, `modules/`, `cmake/`, `studio.json` and every pinned dependency | `plan` compares the product's whole record in the manifest |
| How the workflow builds it | `plan` compares the hash of `bundle.yml`, `cmake/apt-install.sh`, `toolchain.sh` and `payloads.py`, so an edit to any of them builds everything once |
| The runner's image (Xcode, Visual Studio, CMake, ccache), its Node and, on Ubuntu, every installed package, Clang among them | Each payload job runs `toolchain.sh` and compares the line it prints with the one packed in the payload |
| The payload's bytes | `plan` checks the SHA-256 in `payloads.json` as it stages the payload, and the payload job checks the staged file's again |

`plan` can't know which image a payload job will get, so every payload job still starts. One whose payload is kept ends in under a minute with the notice "Not built again". Anything else, a failed comparison and an archive that can't be read included, builds as if nothing were kept.

The `keep-payloads` job stores payloads only once all three installers are signed, installed and validated, and only the bytes they were packed from, by the SHA-256 each installer job recorded. It deletes the payloads they replace.

Each payload job runs a release's own build with a token that can write any file of the staging draft, so what the draft holds doesn't show which build made it. Stored on the draft's word, a payload one product's build had put in another's place would come back in every later bundle. So `keep-payloads` also needs the SHA-256 from the job that made the payload:

- For a payload reused in this run, `plan`'s own output gives it.
- For one built in this run, its job prints it in a `payload SHA-256` notice before uploading the archive. The notice lands on that job's check run, which takes a `checks: write` token to change, and no job here has one. After **Re-run failed jobs**, `keep-payloads` reads each job's newest run: GitHub lists the jobs it didn't run again under the new attempt too, but without their notices.

A payload whose job gave no SHA-256, two, a malformed one or another one isn't stored, and a warning on the run names it. The bundle goes on, and the next one builds that payload again. Look into a warning that names two different SHA-256s: something replaced that file after its job packed it.

The payloads are unsigned and not notarized: every bundle signs its plug-ins and installers itself, so a new certificate leaves the payloads usable.

A plug-in that isn't built again doesn't run its tests again either. Dispatch with `-f rebuild=true` to build and test everything whatever is kept; the new payloads then replace the old. Deleting the `bundle-payloads` draft does the same for the next bundle.

### Keep the bundle current

**All Plugins bundle** also runs every night (06:23 UTC) for the edition on sale. Its `current` job reads the newest bundle in the private installer archive (`delivered-bundle.sh`) and the bundle versions the store lists (`store.py bundle-versions`), and `bundle.py stale` compares that bundle's releases with each paid product's newest published release. An archived bundle the store doesn't list (a delivery that failed after archiving) counts as not delivered. When one has moved on, or the newest bundle never reached the store, the run builds, qualifies and delivers a bundle under today's date, with paid products that have no published release left out; otherwise it stops after that job, saying why in the run summary. A bundle never takes a version the store or the archive already holds, nor one older than the newest: if today's is taken (or a hand-started delivery used a later date), it takes the day after the newest bundle. So a paid release reaches the bundle by the next morning without anyone starting it. GitHub starts that timer hours late or not at all, so Queue watch also dispatches the same check (`-f nightly=true`, which ignores the other inputs) once the newest nightly check on main started a day ago, and once the merge queue is empty or six hours later still. Dispatch the workflow with `-f deliver=true` to deliver sooner.

### Open a new edition

Open next year's edition before the first plug-in that belongs to it ships, so that release reaches it:

1. In Polar create the product **All Plugins 2028** (one-time price) with a new File Downloads benefit. Polar won't create one without a file, so start it with a short read-me naming the edition's plug-ins and the source repository, as each benefit was started. Under **Checkout Page → Checkout Fields** add `email-updates` and leave **Required** off ([Email list](#email-list), step 5).
2. Add `"edition-2028": "<benefit id>"` to the **release** environment's `POLAR_BENEFITS` variable, and `"edition-2028": "<product id>"` to the website's `POLAR_PRODUCT_IDS` in Vercel. From then on `store.py deliver` adds every paid release to the new edition too, even before it goes on sale.
3. In GitHub Actions run **Open an All Plugins edition** with `year` 2028 (`gh workflow run edition.yml -R human-being-audio/human-being-audio --ref main -f year=2028`). It copies every installer the edition's products' own buyers can download into the edition's benefit, leaving archived files and the products' read-me notes out.
4. Run **All Plugins bundle** with `-f edition=2028 -f deliver=true` to add the edition's own installers.
5. Set `store.bundle.edition` to 2028 in `studio.json` and give each new plug-in `"firstEdition": 2028`. Merging puts the new edition on the website.
6. Give the earlier edition's owners their codes. Every sale of All Plugins 2027 promised "Owners of All Plugins 2027 get All Plugins 2028 for at least 50% off" (`NEXT_EDITION_PROMISE` in `web/lib/legal.ts`). Polar can't limit a discount to them, so each owner gets a code of their own. From the repository root, with `POLAR_SERVER`, `POLAR_BENEFITS` and a token as for [credit](#credit-single-plug-ins-towards-all-plugins), plus `discounts:read`:

   ```bash
   python3 factory/release/store.py loyalty 2027 2028 --ends 2028-03-31 --dry-run
   ```

   It reads every paid or partly refunded order of All Plugins 2027, from each product that granted its benefit, archived ones included, and plans one code per customer: `--percent` off All Plugins 2028's product (50 by default, and it refuses less), one use, working until the end of the `--ends` day (UTC). It prints a table of each owner's email and code (`would get one` in a dry run). Run it again without `--dry-run` to create the codes, then send each one to its address. A rerun creates none for an owner who has one, and shows theirs as `already has one (CODE)`, so a run that stopped part way can be finished by running it again.

Why rebuild: publishing a paid release deletes its macOS, Windows and Linux installers from GitHub, and workflow artifacts can be downloaded by anyone signed in to GitHub from a public repository, so neither can carry signed paid payloads to the bundle. Rebuilding each tag runs the product jobs in parallel (one per product and platform) and adds roughly one product release's time, for the products released since the last bundle. The build steps are main's `release.yml` steps; the sources, CMake presets and build scripts are the tag's.

To try the macOS installer locally without signing, lay out `PAYLOADS/<product>/` with `VST3/`, `AU/`, `CLAP/`, `Standalone/` and `LICENSE` from each product's universal Release build, write a manifest with `bundle.py plan`, and, with Node 22.18 or newer on `PATH` for the manuals `bundle.py manuals` writes, run `bash factory/release/macos-bundle.sh PAYLOADS bundle.json dist --unsigned`. `installer -showChoicesXML -pkg dist/<file>.pkg -target /` prints what the Installation Type screen shows.

The Windows installer also compiles on macOS or Linux with NSIS 3.13 (`brew install makensis`), as a check that the script and generated sections build. Export the variables `bundle.py env MANIFEST` prints, plus `PAYLOADS` (each product's Windows `VST3/`, `CLAP/`, `Standalone/`, `LICENSE` and `<Name> manual.html`, which `bundle.py manuals MANIFEST PAYLOADS` writes with Node 22.18 or newer), `BUNDLE_SECTIONS` (written by `bundle.py nsis MANIFEST FILE`) and `GITHUB_WORKSPACE` (a folder holding `design/studio/*.bmp`, `THIRD-PARTY-NOTICES.txt` and an empty `dist/`). Put a `pwsh` that exits 0 on `PATH` in place of the uninstaller signing, then run `makensis -WX factory/release/windows-bundle.nsi` under a UTF-8 locale such as `LC_ALL=en_US.UTF-8`: Homebrew's makensis crashes with `std::bad_alloc` under the `C` locale.

## Rename a product's slug

A product's slug is its name in lower case with hyphens, which a repo rule checks, so a new name brings a new slug.

In the pull request that renames `products/<slug>/`, add the old slug, name, bundle ID and plug-in code to `former-names.json` under the new slug. The site reads it to keep offering the releases tagged with the old slug, and a repo rule keeps any other product from taking an old identifier.

Release a renamed paid product soon after. The bundle can't rebuild a release tagged with the old slug, so no All Plugins bundle is delivered until every paid product has a release under its present one: the nightly run says which it waits for, and the last bundle stays in the store.

## After a paid product changes name

Once its new release is published, record the signed filenames’ version range in `installer-history.json` and commit the new `<Product> - source code and licence.txt` in `factory/release/notes/<slug>/`. Run `gh workflow run note.yml --ref main -f benefit=<slug> -f rename=true` only to retire the former name. This checks the current installers in the product and all its editions before replacing the product note and archiving the former name’s installers. It reads back the full file lists and archive flags. A retry can finish an interrupted run.

## Replace a benefit's read-me note

For a product’s `<Product> - source code and licence.txt`, use its current name. The workflow also recognises the same note under the product’s previous signed name in `installer-history.json` when the slug still matches that previous name. Only the note changes.

Each downloadables benefit carries a short read-me note, since Polar won't create one without a file. Change a note through the workflow, never in Polar's dashboard: its Update Benefit form loads only the first 10 of a benefit's files, and saving it after an upload leaves the benefit with those 10 and the new file, dropping every other installer.

1. Commit the new text as the only file in `factory/release/notes/<key>/`, where `<key>` is the benefit's key in `POLAR_BENEFITS` (a paid product's slug or `edition-<year>`), named exactly as the note it replaces, such as `All Plugins 2027 - read me.txt` or `Cutline - source code and licence.txt`.
2. After it merges, in GitHub Actions run **Replace a store read-me note** with that key (for `edition-<year>` the workflow adds the versions of the newest bundle in the installer archive, as each bundle delivery does), or run `gh workflow run note.yml -R human-being-audio/human-being-audio --ref main -f benefit=edition-2027`. It waits in the `studio-polar-benefits` queue, then runs `store.py note`.
3. The job log lists how many files the benefit has before and after, with how many of them are active, and the size of the note it added and of each note it archived. Expect one more file listed and the same number active.

`store.py note` uploads the file, adds it to the benefit, then archives every other unarchived file of the same name. Polar hides an archived file from every buyer, earlier buyers included, so everyone sees only the new note. No file leaves the list and no installer changes: the command takes only a `.txt` file, uploads nothing unless the benefit has an unarchived note of that name, and fails unless the benefit ends up with exactly its earlier files plus the new note, the old note archived and nothing else changed. A rerun after a run that stopped part way reuses the uploaded note and finishes archiving the old one.

## Keep a private copy of every delivered installer

Once a paid release's installers leave GitHub, the store holds them, and a rebuild gives new signatures and checksums that match neither `SHA256SUMS` nor the attestations. So before each delivery, `publish.yml` and `bundle.yml`'s deliver job copy the installers into the private repository `human-being-audio/installer-archive` (`store.archiveRepository` in `studio.json`) with `archive.py`, and stop before the store if the copy fails. Each delivery gets one release there, tagged as on GitHub (`cutline/v3.1.1`) or `all-plugins-<edition>/v<version>` for a bundle, holding the installers with `SHA256SUMS` and `release.json` (`bundle.json` for a bundle). A rerun skips a file already archived under the same name and SHA-256. A different file under an archived name is refused before anything is uploaded, since the store may have the archived one: finish a delivery that stopped with **Re-run failed jobs**, which sends the same bytes, and give a rebuilt bundle a new version. The archive's `bundle-payloads` draft is no delivery: it holds [what the next bundle doesn't build again](#what-a-bundle-doesnt-build-again). A sandbox rehearsal leaves every installer on the private draft and writes nothing to the archive. `test_archive.py` checks the bundle workflow and `test_publish.py` exercises product delivery against simulated services.

To restore a file the store lost, download it with `gh release download <tag> -R human-being-audio/installer-archive`, check it against `SHA256SUMS` and its attestation, and deliver it again.

### Copy the installers only the store holds

Installers delivered before the archive existed are only in the store. Polar's API gives an organization no download link for its own files (`GET /v1/files/` returns names and checksums; only the dashboard has a Download menu), but it gives a customer signed links to their downloads. So **Copy the store's installers to the private archive** (`archive-backfill.yml`) reads them as one customer:

1. In Polar, choose a customer holding the benefit of the edition on sale, which lists every paid product's installers and the edition's bundles: the studio's own customer account, given the benefit with **Grant benefit** on its customer page, will do. Copy the customer id.
2. Create an organization access token with `benefits:read`, `files:read` and `customer_sessions:write`, and save it as the **release** environment's `POLAR_BACKFILL_TOKEN`.
3. Run the workflow with that id: `gh workflow run archive-backfill.yml -R human-being-audio/human-being-audio --ref main -f customer=<id>`. It downloads every installer the benefits in `POLAR_BENEFITS` list and checks each against Polar's SHA-256, its attestation and, while its release is published, that release's `SHA256SUMS`, which goes into the archive with `release.json`. A bundle, or a release no longer on GitHub, gets a `SHA256SUMS` written from the copies once all three came back. The run summary lists each archive release and its result. It fails on any installer it could not get back: one Polar flagged as malicious (no one can download it, the studio included), one the customer's downloads don't include, a failed download, or a second store file of the same name.
4. When the check is clean, run it again with `-f copy=true` to copy everything into the archive. Then delete `POLAR_BACKFILL_TOKEN` and revoke the token in Polar.

Its downloads count in the benefits' download statistics.

## Watch the store

**Store watch** (`store-watch.yml`) runs `store_watch.py` every day at 14:23 UTC (Queue watch starts it when GitHub's timer is a day late), and on demand with `gh workflow run store-watch.yml -R human-being-audio/human-being-audio --ref main`. It checks each paid product and the All Plugins edition on sale against `studio.json` and `POLAR_BENEFITS`. While `web/lib/listing.ts` hides the paid products, the site sells nothing, so the watch expects nothing from `/api/store` and checks only the benefits:

- The live site's `/api/store` (`web/server/store-status.ts`) reads, with the site's own Polar token, every product named in Vercel's `POLAR_PRODUCT_IDS`, and reports what Polar answers (cached for 60 seconds at the edge and inside `PolarLive` so public traffic cannot spend Polar's rate limit; transient errors answer `no-store`). That shows Polar still accepts the token, and the watch checks that each item has a product, that the product isn't archived, is named as `studio.json` says, sells once at `studio.json`'s price, grants the benefit `POLAR_BENEFITS` names for it, and offers the email list's `email-updates` checkbox at checkout without requiring it ([Email list](#email-list), step 5). The site names no token or product id, gives each benefit only as the SHA-256 of its id, and each checkout field as its slug, type and whether it is required. It never opens a checkout, so the watch leaves nothing in Polar's checkouts or the site's analytics.
- With the release token, `POLAR_SERVER` and `POLAR_BENEFITS`, the watch reads every benefit `POLAR_BENEFITS` names: each lists a file a buyer can download, and every such file finished uploading and isn't flagged as malicious.
- Polar's API doesn't say when a token expires. When the release environment's `POLAR_TOKEN_EXPIRY` variable records each token's expiry date as JSON, such as `{"Vercel": "2027-12-04", "GitHub release": "2027-12-04"}`, the watch fails from 14 days before a token expires.

When anything needs attention the run fails, and it opens the issue **Store watch: the store needs attention** listing what to fix, or updates it and comments when the list changes. The first run that passes closes it. Polar or the site failing to answer is tried twice more, 20 seconds apart, before it counts.

## Answer a buyer

### Credit single plug-ins towards All Plugins

The support page promises a buyer of single plug-ins a one-use code, worth what they paid for them up to the bundle's price, off the edition on sale. When the request comes from the address they bought with, run `store.py credit` from the repository root with `POLAR_SERVER=production`, `POLAR_BENEFITS` set from `gh variable get POLAR_BENEFITS --env release -R human-being-audio/human-being-audio`, and `POLAR_ACCESS_TOKEN` set to an organization access token with `customers:read`, `orders:read`, `products:read` and `discounts:write`:

```bash
python3 factory/release/store.py credit buyer@example.com --dry-run
```

It lists each single plug-in order it counts (paid, tax included, less any refund) and the discount it would create: that total, at most the bundle's price, off the edition's product only, one use, ending in 30 days. Run it again without `--dry-run` to create it; it prints the code, which you send to that address. It refuses an address with no customer, a buyer who already owns the edition on sale, and an order paid in another currency. Polar can't list discounts by the customer they were made for, so a second run before the first code is redeemed issues a second code: check your sent mail before running it again for the same address.

### A lost purchase email with no receipt

1. Find the order under **Sales → Orders** in Polar from what they bought and roughly when.
2. Download its receipt (**Download Receipt** in the order's actions menu): it shows the card brand and last four digits. The order holds the billing name and address.
3. If the last four digits, billing name and country, product and date all match, open the customer with the new address under **Customers** (create it with **+** if there is none) and, under **Benefit Grants**, grant the product's downloads benefit.
4. Leave the original order and its customer as they are. A manual grant can be revoked from the same list if the claim turns out false.
5. If anything doesn't match, ask for the receipt or invoice number instead. Never ask for a full card number.

## Email list

Polar doesn't email buyers when a benefit gets a new file, so the site keeps an opt-in list in Resend (`web/server/email-list.ts`): a signup form on the home page's release notes, `/email`, Support and under every free plug-in's downloads (optional: the download never waits on it), with a confirmation mail; a daily run (`/api/email/buyers`) that adds every buyer of the last three days who ticked the checkout box; and on the 1st of each month (`/api/email/digest`) a "What's new" for the previous month's releases, free plug-ins' included. The site sends only the signup's confirmation mail. Every other mail is a draft in Resend that you read and send. Vercel's Analytics counts `signup` (someone asked to join, by the plug-in page and the link's `utm_source`), `subscribed` (a Confirm put an address on the list) and `download_source` (a free download from a tagged link, by plug-in and source) beside `download`; the list itself holds only the address. Until every variable below is set in Vercel, the site shows no form and says nothing about a list, and the scheduled runs do nothing.

1. Create a Resend account. Under **Domains**, add the domain you'll send from and add the DKIM and SPF records (TXT and MX) Resend lists to its DNS exactly as shown, without a proxy; wait until it shows Verified ([Resend: add a domain](https://resend.com/docs/add-a-domain)).
2. Create a segment for the list and copy its id.
3. Under **API keys**, create a key with **Full access**: a Sending access key can't add contacts or create broadcasts.
4. In Vercel's Production environment set `RESEND_API_KEY` (the key), `RESEND_SEGMENT_ID` (the segment's id), `EMAIL_FROM` (a sender on the verified domain, such as `Human Being Audio <news@humanbeingaudio.com>`), `EMAIL_SIGNING_SECRET` and `CRON_SECRET` (each from `openssl rand -hex 32`). The site's `POLAR_ACCESS_TOKEN` also needs `orders:read`. Redeploy: the pages read the variables when they build. The postal address every mail's footer carries is `POSTAL_ADDRESS` in `web/lib/legal.ts`, the one the site's footer shows.
5. In Polar, under **Settings → Custom Fields**, create a **Checkbox** field with the slug `email-updates` (the site reads that slug) and a label such as "Email me about updates and new plugins, about once a month". On every paid product and every All Plugins edition, under **Checkout Page → Checkout Fields**, add it and leave **Required** off: a required checkbox must be ticked to pay. It starts unticked. A product added later needs it too: [Store watch](#watch-the-store) fails each day, naming the product, while a product the site sells lacks the field or requires it.
6. Check it: sign up on `/email` with your own address, press Confirm in the mail, and see the contact in the segment in Resend. Vercel's **Settings → Cron Jobs** runs either scheduled route on demand.
7. Send each draft by hand. On the 1st a "What's new" appears under **Broadcasts** as a draft (none in a month without releases): open it, read it, send a test to yourself, then **Send**. For a new plug-in's launch mail, from `web/` run `vercel env pull --environment=production .env.production.local`, then `node --env-file=.env.production.local scripts/launch-draft.ts <slug>`, delete `.env.production.local`, and send the draft the same way.

### When someone wants to leave the list

Mark the contact unsubscribed in Resend. The daily import looks back three days for paid orders with the email box ticked. It respects an unsubscribe, but deleting the contact during that window lets the next import create it again. For a deletion request, check when the last opted-in order leaves the import window and verify the address stays absent after the next run. Keep addresses out of tickets and logs.

Use Resend to check list membership. The website counts a new subscription only when it can confirm the change. If Resend adds a contact and the reply is lost, the retry finds an existing member and the count can be low.

## Scripts in this directory

The release workflow (`.github/workflows/release.yml`) runs these from the repository root. They read the product from environment variables that `release.py env` exports (`PRODUCT`, `NAME`, `VERSION`, `TAG`, `PUBLISHER`, `WEBSITE`, `BUNDLE`, `ARTIFACTS`, `PAYLOAD`, `MACOS_FILE`, `WINDOWS_FILE`, `LINUX_FILE`).

| Script | Purpose |
| --- | --- |
| `release.py env\|notes\|record <product>` | Reads the version from the product's `CMakeLists.txt` and the identity from `studio.json`. `env` exports the variables above to `$GITHUB_ENV`, `notes` prints the release notes, `record` writes `dist/release.json` and `dist/SHA256SUMS`. |
| `release.py plugins\|mac-distribution\|stage\|sign-list\|nsis <product>` | The one plug-in a product's installers hold. `plugins` lists it, `stage` copies its built bundles into `PAYLOAD`, the one directory every packager reads, and the rest write what macOS, signing and NSIS need. |
| `release.py manual <product> DIR [--version VERSION]` | Writes `DIR/<Name> manual.html`, the manual every installer carries so a player has it offline: one HTML file naming the version it came with and linking its newest copy on the website, rendered by `web/scripts/manual.ts` from the same document as the website's manual page. Needs Node 22.18 or newer on `PATH` (each job that runs it sets up Node 26). `release.yml`'s prepare job runs it first, so a manual that fails to render stops the release before any build; then `macos-components.sh`, `linux.sh` and `release.py nsis` write the product's, and `bundle.yml`'s payload job writes each bundled release's from its own tag. |
| `release.py store-files <product> [--record release.json]` | Prints the installers a paid product sells through the store (none for a free product or an experiment), named from the draft's record when given. |
| `store.py deliver <product> FILE...` | Uploads the files to Polar and adds them to the product's downloadables benefit and to each edition's that holds the product, keeping earlier versions listed. A file one of those benefits already lists under the same name and SHA-256 is reused rather than uploaded again, so a rerun after a delivery that stopped part way lists each installer once (`deliver-bundle` does the same). Stops before uploading if a benefit from the product's `firstEdition` through the edition on sale is missing, and fails if a benefit does not list the new files once updated. Polar replaces a benefit's whole file list on each write, so `publish.yml`, `bundle.yml`'s deliver job, `edition.yml` and `note.yml` wait in one concurrency queue, `studio-polar-benefits` (`test_store.py` checks every job that runs `store.py`). |
| `store.py deliver-bundle [--edition YEAR] FILE...` | Uploads one edition's All Plugins installers and adds them to that edition's benefit only. Refuses any other file, including another edition's installers, and a file name the benefit already lists with other bytes. |
| `store.py open-edition YEAR` | Adds every installer the edition's products' buyers can download to the edition's benefit (`edition.yml`): each product's macOS, Windows and Linux installers, not the read-me note its benefit was started with. |
| `store.py note <product\|edition-YEAR> FILE` | Replaces a benefit's read-me note with FILE, a `.txt` named as the note it replaces (`note.yml`, from `factory/release/notes/<key>/`): adds it and archives the old one, leaving every installer as it was. See [Replace a benefit's read-me note](#replace-a-benefits-read-me-note). |
| `store.py credit EMAIL [--dry-run]` | Creates the one-use code that credits what EMAIL paid for single plug-ins towards the All Plugins edition on sale. See [Credit single plug-ins towards All Plugins](#credit-single-plug-ins-towards-all-plugins). |
| `store.py loyalty OLD NEW --ends YYYY-MM-DD [--percent N] [--dry-run]` | Creates one single-use code per owner of edition OLD, N percent (at least 50) off edition NEW, skipping owners an earlier run gave one, and prints each email and code. See [Open a new edition](#open-a-new-edition). |
| `archive.py keep [--notes TEXT] FILE...` | Copies one delivery's installers, with its `SHA256SUMS`, `release.json` or `bundle.json`, into the private installer archive's release for their tag, and checks GitHub's SHA-256 of each. See [Keep a private copy of every delivered installer](#keep-a-private-copy-of-every-delivered-installer). |
| `archive.py free TAG DIR` | Gives away a retired product's release: publishes its installers, checked against its `SHA256SUMS`, as the public release `archive/TAG` (`retire.yml`). See [Retire a product](#retire-a-product). |
| `archive.py fetch --customer ID DIR` | Downloads every installer the store's benefits list through that customer's session, checked against Polar's SHA-256, into `DIR/<tag>/` (`archive-backfill.yml`). |
| `store_watch.py [--issue]` | The daily store check (`store-watch.yml`): reads the site's `/api/store` and every benefit in `POLAR_BENEFITS`, prints what needs attention and exits 1 if anything does. `--issue` keeps the store-watch issue. See [Watch the store](#watch-the-store). Its tests replay Polar answers in `fixtures/store/`, which the website's tests share. |
| `queue_status.py [--issue] [--build-main] [--start-daily] [--comment-conflicts] [--json] [--dry-run]` | Reads the merge queue into `main` in one screen: minutes since the last merge, whether main's head is built, each entry's merge-group jobs per platform and any that failed, pull requests the queue ejected, who holds the runners, and GitHub's own word on Actions during an outage, ending with the verdict (main is red when `native.yml`'s newest finished push run on `main` failed, failing, stalled (pull requests queued and nothing merged for an hour after the later of the last merge and the first one's queueing), unreadable, waiting on runners or moving) and the next action. Times are Boston's, America/New_York. Exits 1 when main is red or the queue is stalled or failing, 2 when gh can't read it. A job GitHub cancelled before any runner took it is no answer: such a build doesn't turn main red. `--issue` keeps the one `Merge queue:` issue and `--build-main` starts main's build when its head is unbuilt and the newest build is two hours old, and `--start-daily` starts the bundle's nightly check and Store watch when their newest daily check on main started a day ago (`queue-watch.yml`, after every Studio checks run, every push to main and on a timer, since GitHub's timers ran hours late or never from 2026-12-07 to 12-13). It also pairs the open pull requests into `main`: git fetches their heads, merges each onto main with `git merge-tree` and two that change a common path with each other, and the screen and verdict line name those that conflict. Of two, one in the queue lands first, then one with auto-merge on, then the older; `--comment-conflicts` keeps one comment on the later, naming the earlier, the files and how to take the conflict in with rerere, and deletes it once they merge cleanly. `--json` prints the verdict, the pairs and the screen as JSON. `--dry-run` prints the issue, start and comment commands instead. |
| `bundle.py latest\|plan\|delivered\|stale [--edition YEAR]\|env\|rows\|plugins\|product-plugins\|field\|summary\|distribution\|choices\|check-choices\|nsis\|manuals\|sign-list\|install-txt\|install-list\|note` | The bundle: picks the newest published release of each product in the edition (`latest`), checks the releases' records into the manifest `bundle.json` (`plan`), and writes everything the platform scripts read from it. `manuals MANIFEST PAYLOADS` gives each payload without its release's own manual the newest one, which says so. `delivered` and `stale` decide whether the nightly run delivers, and `note` writes the edition's read-me note with the bundle's plug-in versions. |
| `payloads.py restore\|packed\|keep` | The payloads one bundle keeps for the next, in the private installer archive's `bundle-payloads` draft (`bundle.yml`). See [What a bundle doesn't build again](#what-a-bundle-doesnt-build-again). |
| `toolchain.sh` | Prints one line naming what a GitHub-hosted runner builds a payload with: its image, Node and, on Ubuntu, the hash of its installed packages, which it lists in the job's log. |
| `delivered-bundle.sh OUT [--edition YEAR]` | Prints the version of the edition's newest bundle in the private installer archive and writes its `bundle.json` to OUT (with `INSTALLER_ARCHIVE_TOKEN`). |
| `store.py bundle-versions [--edition YEAR]` | Prints the version of every bundle the edition's benefit lists, archived ones included. |
| `notarize.sh` / `notarize.sh --bundle MANIFEST PAYLOADS` | macOS: imports the signing certificates into a temporary keychain, runs `macos.sh --sign` (or `macos-bundle.sh --sign`), notarizes and staples the PKG. For a product it then installs the PKG and checks the installed signatures. |
| `macos.sh PAYLOAD VERSION OUTPUT --sign APPLICATION_ID INSTALLER_ID \| --unsigned` | Builds the universal PKG (each plug-in's VST3, AU, CLAP and app, and the notices). `--unsigned` gives a local test package. Needs `PRODUCT`, `NAME` and `BUNDLE`. |
| `macos-components.sh PAYLOAD VERSION PACKAGES --sign APPLICATION_ID \| --unsigned` | Signs one product's bundles and builds its component packages: `<key>-vst3.pkg`, `-au.pkg`, `-clap.pkg` and `-app.pkg` for each plug-in (`release.py plugins` keys them, or for a bundle the `PLUGIN_LIST` its release built), and `<product>-notices.pkg`, which puts the product's `LICENSE`, `THIRD-PARTY-NOTICES.txt` and its manual in `/Library/Application Support/Human Being Audio/<Name>`. Called by `macos.sh` and `macos-bundle.sh`. |
| `macos-bundle.sh PAYLOADS MANIFEST OUTPUT --sign APPLICATION_ID INSTALLER_ID \| --unsigned` | Builds the All Plugins PKG from every product's component packages, with one choice per plug-in. |
| `macos-bundle-test.sh MANIFEST PKG` | Qualifies the bundle PKG: the choices Installer lists, a one-plug-in install, the full install's signatures and identities, and auval, standalone, pluginval and clap-validator for the first plug-in. |
| `macos-welcome.py` | Adds the welcome panel and background to the PKG's `distribution.xml`. Called by `macos.sh` and, with `--bundle MANIFEST`, by `macos-bundle.sh`. |
| `audio-input.entitlements` | Hardened Runtime entitlement for standalones that process live input. |
| `windows.nsi` | NSIS installer. `sign-uninstaller.ps1` signs the uninstaller it embeds. |
| `windows-bundle.nsi` | NSIS All Plugins installer: a components page with one section per plug-in (`bundle.py nsis`), each installed as `windows.nsi` installs it, with its own uninstall entry. `/S /PLUGINS=a,b` installs only those plug-ins. A plug-in already installed in a newer version (its Installed apps entry's `DisplayVersion`) is unticked, locked and kept; when every chosen plug-in is newer, the installer says so and exits with 0. |
| `windows-bundle-test.ps1 -Manifest bundle.json` | Windows: installs one chosen plug-in and uninstalls it, runs `windows-test.ps1` on the first plug-in, checks every other plug-in, then uninstalls everything. |
| `windows-test.ps1` | Windows: installs silently, checks signatures, that no binary imports the Visual C++ runtime, and registry metadata, opens the standalone (`verify_windows_editor.py`), runs `verify_product.py`, pluginval and clap-validator, scans the event log for crashes, then uninstalls. |
| `windows-common.ps1` | `Test-Signature`, `Test-StaticRuntime` (`dumpbin /dependents`) and `Invoke-Installer`, which `windows-test.ps1` and `windows-bundle-test.ps1` dot-source. |
| `linux.sh` | Builds the Ubuntu archive with `INSTALL.txt` and `install.sh`. |
| `linux-bundle.sh PAYLOADS MANIFEST OUTPUT` | Builds the All Plugins Ubuntu archive: one directory per plug-in, one `INSTALL.txt` and `install.sh`. |
| `linux-install.sh` | Packed as `install.sh` in both Ubuntu archives, beside the `install.list` that names each plug-in's directory, name and version: `./install.sh [PLUG-IN...]` copies the VST3s into `~/.vst3`, the CLAPs into `~/.clap` and the app into `~/.local/bin` for the user who runs it, saying what it replaces, and writes what went where under `~/.local/share/Human Being Audio/installed`; `--uninstall` removes only that. `test_linux_install.py` runs it with a stand-in home. |
| `linux_runtime.py`, `linux-distros.sh` | Holds built Linux plug-ins and standalones to `studio.json`'s `platforms.linux` glibc/libstdc++ and library lists (`linux_runtime.py check`), and loads them inside clean containers for every distribution in `runsOn` and `doesNotRunOn` (`linux-distros.sh`, which installs each distribution's packages once a machine and a week, so a job that checks several products pays for them once). |
| `released_names.py [SLUG...]` | Folds the choice labels and factory preset names that releases newer than a product's fixture shipped into it. `test_released_names.py` holds every later build to loading them. |
| `standalone-mac.swift`, `standalone-linux.py` | Launch the installed standalone and wait for its window (Linux also checks that the editor painted). |
| `validate-installed.sh NAME VST3 [STANDALONE [CLAP]]` | macOS and Ubuntu: runs one installed plug-in through auval (macOS), the standalone check (when it has an app), pluginval and clap-validator (when given its CLAP), for `release.yml` and for the first plug-in of each bundle test. Needs `RUNNER_OS`. |
| `verify_product.py <product> <bundle.vst3> [--version X.Y.Z]` | Checks the installed `moduleinfo.json` name, version, publisher and class IDs against `studio.json`, for the plug-in the bundle's file name names. `--version` expects a released version other than the catalogue's. |
| `verify_recall.py <product> <bundle.vst3> [--au COMPONENT]` | Loads `fixtures/<key>.vststate` into the installed VST3 and compares the parameters in `fixtures/parameters.json`, keyed as `release.py plugins` keys the plug-in. On macOS `au-session.swift` then opens the same sessions in the Audio Unit (the one installed in `/Library/Audio/Plug-Ins/Components` unless `--au` names another; it fails when the system would open another copy of a different version) as an Audio Unit host saves them, checks the same parameters, and saves and reopens each in a new instance, which must come back with every parameter as it was. It renders nothing: pedalboard's JUCE host crashes opening any effect Audio Unit with a sidechain input. Needs `pedalboard` 0.9.26. |
| `notices.py --cache DIR` | Rewrites `THIRD-PARTY-NOTICES.txt`, which every installer puts beside `LICENSE`: each third-party component a build contains, with its licence text read from the sources `cmake/StudioDependencies.cmake` pins, in `DIR` (the `CPM_SOURCE_CACHE` a build filled). Run it and commit the file whenever a pin changes; `test_notices.py` fails until the file names the new versions. A new dependency gets an entry in the script's `components()`. |
| `pluginval.sh PLUGIN` / `pluginval.sh --fetch DIR` | The one pinned, checksum-verified pluginval; the release check runs it at strictness 10, as CI does (`factory/quality/test_repo_rules.py` holds every pluginval run there). Needs `RUNNER_OS`. |
| `clap-validator.sh PLUGIN...` | The one pinned, checksum-verified clap-validator: fails if any test fails, and skips `param-default-values`, since a plug-in may open on a factory preset. `CLAP_VALIDATOR_CACHE=DIR` keeps the archive in a CI cache. Needs `RUNNER_OS`. |
| `auval.sh COMPONENT...` | macOS: runs auval on Audio Units that are built but not installed, as CI does for every product. Each is copied to `~/Library/Audio/Plug-Ins/Components` for its run, and a copy already there is put back afterwards. |
| `aax.sh [--install] [PRODUCT...]` | macOS: builds unsigned AAX for Pro Tools Developer and the signing workflow. See [Build AAX for Pro Tools Developer](#build-aax-for-pro-tools-developer). |
| `test_*.py` (`test_release.py`, `test_store.py`, `test_store_watch.py`, `test_archive.py`, `test_bundle.py`, `test_recall.py`, `test_manual.py`, `test_linux_install.py`, `test_linux_runtime.py`, `test_linux_window.py`, `test_queue_status.py`, `test_released_names.py`) | Unit tests: `python3 -m unittest discover -s factory/release`. `fixtures/bundle-choices.plist` is Installer's real `-showChoicesXML` answer for a bundle PKG. It is a partial capture: 9 plug-ins, without Backplane. Its test checks the listing against the fixture's own choices, not the catalogue, so it still passes as products are added. |

A product's installers hold its one plug-in. A second plug-in is a product of its own. [A product's stage](#a-products-stage) lists what each stage needs.

## Build AAX for Pro Tools Developer

The AAX build is opt-in. A product's Mac and Windows installers include AAX when a release supplies both signed
payloads. Every AAX uses the studio's registered code
`Hbmu`, including Livecut Redux, whose VST3 and Audio Unit keep `Sdrn` for session recall. The checked-in
`docs/parameters.json` for each product supplies the control surface order. The first eight controls are macros
on products with that bank. The default automation list also covers JUCE's master bypass when automatable.
The generated `Contents/Resources/HBA.xml` lists the native layouts and, for effects alone, AudioSuite.

On a Mac, build universal bundles and check both architectures, entry points, product identity and page tables.
Omit the product names to run the whole catalogue. Set `HBA_AAX_DSH` to the absolute path of the local Avid
DigiShell executable to run the validator after building. Only one validator session can use its local port at a time.

```sh
bash factory/release/aax.sh diptych afterbar
python3 factory/release/aax.py check diptych afterbar --dsh "$HBA_AAX_DSH"
```

The second command rechecks an existing build. It covers product IDs, description, AudioSuite eligibility,
parameters, page loading, automation coverage, data-model creation, a short randomized parameter traversal
and repeated loading and unloading. Duplicate AAX
names fail the check even when their parameter IDs differ. Give separate sections distinct names in the first
31 characters that JUCE passes to AAX. Keep Avid's tools and raw logs private. The release unit tests
exercise the generator, validator failure cases and signing boundaries on CI without licensed tools.

The optional `aax.sh --install PRODUCT` copies an unsigned development build to
`/Library/Application Support/Avid/Audio/Plug-Ins` for **Pro Tools Developer**. It refuses to replace an existing
bundle. Close the host before changing its plug-ins. A validator pass does not establish session recall, surface
navigation or host compatibility. Test insert, playback, automation write/read, bypass, save/reopen and bounce
in Pro Tools on each platform. Include a MIDI instrument, sidechain, mono-to-stereo effect and AudioSuite render.

On Windows x64, use a Visual Studio developer shell with Python 3.9+ and the usual build environment.

```powershell
Push-Location products/diptych
cmake --preset ci -B build/aax -DHBA_AAX=ON
cmake --build build/aax --target hba_aax
Pop-Location
python factory/release/aax.py check diptych
```

Put LLVM's `llvm-readobj` on PATH on both machines. The Windows check reads the x64 exports, product name,
product and file versions, and compares the page file with the generated control map. To check or stage these
on the signing Mac, copy the entire AAX folder and add `--windows --source PATH`. Keep separate staging folders.

### Recheck the entire catalogue and prepare the listening session

Run on the Mac with a new output path. Both directories must contain exactly the catalogue's .aaxplugin bundles.
The Mac validator runs first, so the Windows transfer can finish during its run. The TSV appears only after all
products pass. It records versions, IDs, binary hashes, matching page hashes, control and layout counts and the
checks on each platform. A Windows pass covers the binary and resources. Only the Mac runs the Avid validator.
Keep the source commits, logs and builds alongside the report in private storage.

```bash
python3 factory/release/aax_qualify.py --mac "$MAC_BUNDLES" --windows "$WIN_BUNDLES" \
  --dsh "$HBA_AAX_DSH" --output "$OUT/AAX-checks.tsv"
python3 factory/release/aax_kit.py "$OUT/Pro Tools Kit"
```

The [session kit](aax_kit/README.md) contains synchronized WAV and MIDI inputs, an automation guide and a blank
result sheet for each product on both platforms. Its generator refuses to overwrite an existing session folder.

### Exercise the processors used by AAX

From a product directory on macOS or in a Windows developer shell (Ninja), run the following in a private
build directory. On Windows use the absolute path to `aax_probe.cmake` in place of the shell expansion.
Use the same architecture and compiler settings as the AAX build. A graphical login is needed for the editors.

```bash
cmake --preset ci -B build/aax -DHBA_AAX=ON \
  -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES="$PWD/../../factory/release/aax_probe.cmake"
cmake --build build/aax --target hba_aax hba_aax_probe
build/aax/hba_aax_probe > probe.csv
```

Keep each CSV with its source revision. Discard incomplete output on a nonzero exit. The probe links the
product's shared code and selects JUCE's AAX wrapper type before construction. It holds a second editor open
through three open, resize and close cycles and changes programs where available while a worker plays blocks.
It drives the processor directly. Pro Tools window attachment, host automation and AudioSuite operations
still need the [session kit](aax_kit/README.md).

At 44.1, 48 and 96 kHz and 64 and 512 samples per block, check each row for the main channel counts and
the mono key bus where offered. For Tract Form and Kick Stencil the input itself is the key. Instrument
runs send MIDI notes 36 and 60. Kindred starts without samples, so use its pinned-sound processor test
and load a pad in the session before judging its sound. Products with separate outputs (Cutline and Kindred)
are also rendered with every output on. The `all_out` column counts a row's channels over all its outputs, the
main one's included. Effect rows cover ordinary processing, offline
processing, sustained bypass and a bypass transition. The probe fails on nonfinite audio, unexpected silence,
coupled parameters or a sustained bypass residual of at least 0.000001 against the dry input delayed by the
reported latency. Peak and tail are linear amplitudes. Tail measures the largest sample in roughly the
first half second after the delayed input ends. A nonzero tail can be intentional. The key input exercises
routing, while detecting musical response needs a key-sensitive preset.

For unsigned Mac development copies, archive the previous bundle outside the system folder before rebuilding.
After closing the host, use `python3 factory/release/aax_local.py upgrade diptych --previous "$OLD_BUNDLE"`
to replace it with the checked build, or use `remove` with the matching archived copy to remove it. Both
refuse differences anywhere in the installed tree. A failed swap restores the old copy. If recovery itself
fails, keep the adjacent `.previous` backup and inspect it before retrying.

### Private signing and installer rehearsal

Retail Pro Tools requires PACE signing. The local workflow needs provisioned PACE tools and two private
executables on the iLok machine. Each receives exactly one absolute bundle path. The signer must finish all
platform and PACE signing on that copy, in the order required by the tools. The verifier must independently
check the PACE signature, expected identity and platform signature and exit nonzero on any failure. Keep the
credentials, configuration and executables outside Git and CI. The Mac check also runs `codesign --verify --strict`.
No signing tool or credential is supplied by this repository.

```sh
python3 factory/release/aax.py stage diptych --output "$STAGE" --signer "$SIGNER" --verifier "$VERIFIER"
python3 factory/release/aax.py package diptych --source "$STAGE" --output "$PACKAGES" --verifier "$VERIFIER"
python3 factory/release/aax.py check diptych --source "$INSTALLED_PLUGINS" --verifier "$VERIFIER"
```

Stage works on a fresh copy and keeps it only after verification. Package rechecks a private copy before
`pkgbuild` or, with `--windows`, `makensis` builds a component for the Avid system plug-in folder.
Use the last command after installation on a test machine with verification tools. The Windows destination
is `%CommonProgramFiles%\Avid\Audio\Plug-Ins`. The Windows component stages a replacement alongside the old
bundle and checks the previous installation against its adjacent hash receipt before upgrading or removing it.
Run that component with `/S /REMOVE` for a silent removal. A foreign or edited bundle and an interrupted swap
require inspection. A receipt whose bundle is gone is deleted, and the installation goes on. Keep the `.previous` folder and receipt until recovery. Mac packages request whole-bundle
upgrades at a fixed destination. These components are for local qualification only. Installer
signing, notarization where applicable, notices, clean-machine installation, upgrade and removal checks,
and retail Pro Tools validation still precede public distribution.

### Test All Plugins from private AAX drafts

After all products qualify on the same approved source, use
`gh workflow run bundle.yml --ref main -f draft_source="$APPROVED_SHA" -f rebuild=true -f deliver=false`.
Use the current product versions on main. This run includes released free products even before the storefront opens.
It refuses partial editions, checks each private release record against its main workflow attestation and the approved
source, then builds from that commit. It cannot deliver to the store. Test the resulting private staging installers
before publishing individual releases. Free products retain their separate public downloads and need no paid benefit.

### Qualify a batch while main advances

Choose a green main commit and record its full SHA with the product list and versions. For AAX, dispatch
**Prepare AAX for signing** for each product while main is at that commit. Check each run's head SHA
before signing. Group the Windows signatures together, remove any temporary signing grant, then move
the iLok once for Mac signing. Keep each product's two archive digests with its SHA.

Dispatch **Studio release** from main for each product with the approved SHA in `release_source`.
For example, with the two digests in `PAYLOADS` as described below, run

```bash
gh workflow run release.yml --ref main -f product=nitride -f publish=false \
  -f release_source="$APPROVED_SHA" -f aax_payloads="$PAYLOADS"
```

Omit `aax_payloads` for products without AAX. Pinned runs only create private drafts. The selected commit
must be on main's first-parent history and have the same Studio release workflow. A later product edit on
main stays out of this batch. If the workflow changed, review it and cut a new candidate. Leave
`release_source` blank for the usual build of current main.

The draft target, notes, manual, packages and `release.json` source all refer to the selected commit.
When different, `workflowSource` identifies the main commit that attested all five files. Publication
checks those attestations and compares the reconstructed record against the draft target and catalogue.
Keep `aax_source` empty when signing and packaging the same pin. Retry failed jobs with the same inputs.
Test the installed packages, including retail Pro Tools processing, automation and session recall, before
publishing separately. If a fix is needed in the product, cut and test a new candidate.

### Include AAX in a product release

1. Dispatch **Prepare AAX for signing** on main for the product and wait for both hosted builds. Download
   `unsigned-aax-macos.zip` and `unsigned-aax-windows.zip` from the private `aax-candidate/<run-id>` draft.
   On each signing machine use a checkout of the run's exact source commit.
2. Run `python3 factory/release/aax_payload.py seal PRODUCT PLATFORM UNSIGNED_ZIP SIGNER VERIFIER OUTPUT_ZIP`.
   The signer and verifier are the private executables described above. The command verifies the candidate's
   GitHub attestation, signs a fresh bundle copy, verifies it and prints the archive tag and SHA-256.
   A signing station with an unauthenticated GitHub CLI can use a downloaded attestation. On an authenticated
   machine run `gh attestation download UNSIGNED_ZIP --repo human-being-audio/human-being-audio`. Transfer the
   ZIP and its JSONL file together and pass `--attestation FILE.jsonl` to `seal`. Both paths check the
   workflow and source commit before signing.
   On Mac the signer applies both the PACE and timestamped hardened Developer ID signatures.
   On Windows the signing tool uses the Artifact Signing profile for the timestamped Authenticode signature
   during the PACE step. The local signer needs its own approved authentication for this profile.
   The hosted release job uses GitHub OIDC for the Windows installer and uninstaller.
3. In the private installer archive, create a draft with the printed `aax/<product>/v<version>-<source>` tag.
   Upload the two sealed archives as `aax-macos.zip` and `aax-windows.zip`. Keep the archives for later All
   Plugins editions, which retrieve the same bytes using the digests in the published product record.
   Use a new source or version if a sealed upload needs replacement.
4. Dispatch **Studio release** on the same main commit with the product and `aax_payloads` set to a JSON object
   holding the two printed SHA-256s under `macos` and `windows`. The hosted jobs package those signed bundles
   without re-signing them, verify installed copies and record AAX and its payload digests in `release.json`.
   The usual three installer names, draft, attestations, archive and store deliveries still apply.
   Supply new sealed payloads each time a new version of an AAX product ships. Retries use the same archive digests.
   If main advanced only in the release workflow, packaging tools or their documentation and tests, set
   `aax_source` to the original signing commit. The workflow checks ancestry and compares the trees before
   accepting the signed bundles. The release record keeps both source commits when they differ.
5. On both test machines install the actual candidate installer and check retail Pro Tools. Verify processing with
   the saved fixture, a deliberate plug-in automation change, and save/close/reopen. Test an upgrade from the
   previous installer and removal using the product's installer workflow. Use **Publish a verified release**
   after sign-off. The product page reads AAX availability from its current published manifest.

The USB signing step can move to PACE AAX Cloud Signing once provisioned. Keep the sealed payload and installer checks
in place when changing signing providers. macOS and Windows are the AAX targets.

## Launch SEO checklist

Run this check whenever releasing a new product, changing a product's tier, or flipping `PAID_PRODUCTS_LISTED` in `web/lib/listing.ts`:

1. **Automated pre-merge gates (`cd web && npm test && npm run build && npm run test:e2e`):**
   - `tests/metadata.test.ts` fails if any released product's `<title>` drops its ` · <kind>` descriptor (add a concise `SHORT_KIND` entry in `web/lib/metadata.ts`), if a free plugin omits `Free`, if any product description drops `macOS, Windows & Linux` or exceeds 160 chars, or if any collection/manual/Field Guide snippet misses budget.
   - `tests/lifecycle.test.ts` and `tests/listing.test.ts` verify that no product shares its address with a collection hub and that unstocked shelf hubs return `404` while hidden.
2. **Host canonicalization and preview protection (Vercel):**
   - Keep `www.humanbeingaudio.com` configured as a permanent `308` redirect to `https://humanbeingaudio.com` in Vercel **Settings → Domains** so all backlinks consolidate on the apex domain.
   - Keep Vercel preview deployments emitting `X-Robots-Tag: noindex` (Vercel's default on `*.vercel.app` previews) so preview URLs never compete with production.
3. **Hidden-product and research transitions:**
   - Setting `PAID_PRODUCTS_LISTED = true` in `web/lib/listing.ts` automatically activates all released product pages, stocked shelf hubs (`/plugins/synths`, `/plugins/bass`, `/plugins/spectral`, `/plugins/mix`), `Product` bundle JSON-LD, and sitemap entries (including `<image:image>` and `<video:video>`).
   - Keep `/research/breakbone` (`web/app/research/breakbone/page.tsx`) at `robots: { index: false }` while it remains an unlisted manuscript; if promoted to a public research asset later, remove `noindex`, add it to `web/lib/sitemap.ts`, and attach `ScholarlyArticle` JSON-LD.
4. **Post-deploy indexing verification:**
   - Fetch `https://humanbeingaudio.com/sitemap.xml` and confirm the new canonical brand URL, `/manual`, `/changelog`, any newly stocked shelf hub, and `<video:video>` / `<image:image>` entries appear with accurate `<lastmod>`.
   - Submit the new product page and updated `/sitemap.xml` in **Google Search Console** (URL Inspection → Request Indexing) and **Bing Webmaster Tools** (or IndexNow) so newly launched or unhidden plugins are crawled promptly.
   - Spot-check the live product page and manual URL in Google's **Rich Results Test** to confirm `SoftwareApplication`, `VideoObject`, `BreadcrumbList`, and `TechArticle` validate cleanly.

## Investigating a slow or failed qualification

Report the product, platform, failed step and run link when the error appears. For a DAW crash, capture the host PID and its crash record, reproduce the smallest failing gesture with one plugin, and run that gesture against the fix before resuming family checks. A publication hold leaves diagnosis and repair active.

Start desktop validation as each platform asset arrives. Record the source commit and package SHA-256 alongside each result. A retry can reuse completed checks for those exact bytes. For a slow workflow, separate time in the runner queue from compile, CTest, notarization and installed-package checks using the Actions job timestamps.

## Signing credentials and access

Contributors need only the development toolchain. Signing runs on disposable GitHub-hosted machines. The **release** environment accepts only the main branch. Maintainers with workflow access can dispatch a release from any machine.

| Platform | What the workflow uses | What maintainers renew |
| --- | --- | --- |
| Apple | Developer ID Application signs the VST3, AU, CLAP and app. Developer ID Installer signs the PKG. App Store Connect submits the PKG for notarization, then the workflow staples and checks the ticket. | Replace the two base64 PKCS#12 exports, their shared export password and identity names when the certificates change. Replace the notary key, key ID and issuer ID if rotated. |
| Windows | GitHub OIDC authenticates to Azure Artifact Signing. Its signer role covers the selected Public Trust profile. Microsoft timestamps the standalone EXE, the VST3 and CLAP binaries, the uninstaller and the installer. NSIS builds the installer. | Maintain the Azure identity validation and certificate profile. The environment contains Azure resource identifiers. Microsoft rotates the short-lived signing certificates. |
| Ubuntu | GitHub signs provenance for the final archive and the other release assets. | GitHub issues the workflow identity for each run. |
| Store | Publishing a paid product, delivering the bundle, opening an edition and replacing a read-me note use `POLAR_ACCESS_TOKEN` (secret: an organization access token with `files:write`, `benefits:read` and `benefits:write`), `POLAR_SERVER` (`production` or `sandbox`, explicitly) and `POLAR_BENEFITS` (JSON mapping each paid slug and each `edition-<year>` to its downloadables benefit id), all in the **release** environment. **Store watch** reads with the same token and variables, and with `POLAR_TOKEN_EXPIRY`. The website's own token, `POLAR_ACCESS_TOKEN` in Vercel, needs `checkouts:write` for Buy and `products:read` for the watch. | Rotate each token before it expires, and record its new expiry date in `POLAR_TOKEN_EXPIRY`. Add a benefit id when a product becomes paid or an edition opens. A new File Downloads benefit needs one file: the existing ones start with a note on the plug-in's licence and source. Polar's product form warns that a name suggesting physical goods breaks its policy, so Backplane is named **Backplane plug-in** there. |
| Installer archive | `publish.yml` and `bundle.yml` copy each delivery, and `bundle.yml` the payloads it keeps, into the private repository `human-being-audio/installer-archive` with `INSTALLER_ARCHIVE_TOKEN` (secret in the **release** environment: a fine-grained token whose resource owner is `human-being-audio`, with access to that repository only and Contents read and write). The repository must have a first commit, such as a README, for its releases' tags. The one-off backfill also reads Polar with `POLAR_BACKFILL_TOKEN`. | Renew the token before it expires: while it can't write to the archive, publishing a paid product or delivering a bundle stops before the store, leaving the draft as it was, and every bundle builds all its payloads. |

To set the Apple export password, run `gh secret set MACOS_P12_PASSWORD --env release -R human-being-audio/human-being-audio` and enter it at the hidden prompt. The other Apple secret names are in the signing step of the workflow.

A packaging failure prevents publication. Open the failed step in Actions. After correcting an external credential, use **Re-run failed jobs**. A source fix needs a fresh run from the corrected commit. A draft for the same source commit can be resumed. An existing tag or a draft targeting different source prevents another run for that version.

[Apple notarization](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution) · [Microsoft Artifact Signing](https://github.com/Azure/artifact-signing-action) · [NSIS licensing](https://nsis.sourceforge.io/License) · [GitHub artifact attestations](https://docs.github.com/en/actions/how-tos/secure-your-work/use-artifact-attestations/use-artifact-attestations)
