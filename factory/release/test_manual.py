"""Every installer carries the plug-in's user manual (release.py manual), never the developer README.md, and a
copy never claims to be the manual of a version it was not written from."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import unittest
from unittest import mock

import bundle
import release
import test_bundle

HERE = Path(__file__).resolve().parent
ROOT = release.ROOT
README = ("Installers carry the plug-in's manual (release.py manual, `<Name> manual.html`), not the developer "
          "README.md; {where} still {what}")

# Node for the packaging tests: checks it was asked for web/scripts/manual.ts SLUG VERSION OUT [--newest] and writes
# a stand-in saying which.
STUB_NODE = r"""#!/usr/bin/env bash
set -eu
if [[ $1 == --version ]]; then echo v26.0.0; exit; fi
[[ $1 == */web/scripts/manual.ts && ($# -eq 4 || ($# -eq 5 && $5 == --newest)) ]] || { echo "unexpected node $*" >&2; exit 9; }
printf 'manual of %s %s%s\n' "$2" "$3" "${5:+ newest}" > "$4"
"""
# The macOS tools macos-components.sh calls, so its layout can be checked on any system. pkgbuild writes the
# install location and then each file of its root, and keeps a copy of the root beside the package.
MAC_STUBS = {
    "ditto": 'shift 2; mkdir -p "$(dirname "$2")"; cp -R "$1" "$2"',
    "lipo": "echo x86_64 arm64",
    "plutil": '[[ $1 != -extract ]]',
    "codesign": ":",
    "pkgbuild": r"""analyze= root= location= out=
while (($#)); do
  case $1 in
    --analyze) analyze=1; shift ;;
    --root) root=$2; shift 2 ;;
    --install-location) location=$2; shift 2 ;;
    --identifier|--version|--component-plist|--scripts) shift 2 ;;
    *) out=$1; shift ;;
  esac
done
if [[ -n $analyze ]]; then echo '<plist/>' > "$out"; exit; fi
{ echo "$location"; (cd "$root" && find . -type f | sed 's|^\./||' | LC_ALL=C sort); } > "$out"
cp -R "$root" "$out.root"
""",
}


def stub_tools(directory, tools):
    directory.mkdir(parents=True, exist_ok=True)
    for name, body in tools.items():
        path = directory / name
        path.write_text(body if body.startswith("#!") else "#!/usr/bin/env bash\n" + body + "\n")
        path.chmod(0o755)
    return dict(os.environ, PATH=f"{directory}{os.pathsep}{os.environ['PATH']}")


def usable_node():
    found = shutil.which("node")
    if found is None:
        return None
    version = subprocess.run([found, "--version"], capture_output=True, text=True).stdout.strip()
    return found if release.runs_typescript(version) else None


def members(archive):
    with tarfile.open(archive) as tar:
        return {member.name: member for member in tar.getmembers()}


def read_member(archive, name):
    with tarfile.open(archive) as tar:
        return tar.extractfile(name).read().decode()


def installed_from(archive, folder, work):
    """Extracts a Linux archive and runs its install.sh for a user whose home is in `work`, then --uninstall: what
    each left in the home, as paths relative to it, files and plug-in bundles only."""
    with tarfile.open(archive) as tar:
        mode = tar.getmember(f"{folder}/install.sh").mode
        if sys.version_info >= (3, 12):
            tar.extractall(work / "extracted", filter="tar")
        else:
            tar.extractall(work / "extracted")
    assert mode & 0o111, "install.sh must be packed runnable, so ./install.sh works"
    home = work / "home"
    home.mkdir()
    env = {"HOME": str(home), "PATH": os.environ["PATH"]}
    script = work / "extracted" / folder / "install.sh"
    left = []
    for args in ([], ["--uninstall"]):
        subprocess.run([str(script), *args], env=env, check=True, capture_output=True)
        left.append({str(p.relative_to(home)) for p in home.rglob("*") if p.is_file() or p.suffix == ".vst3"})
    return left


def job(workflow, name):
    """One job's text in a workflow, failing with what to do when the job is not there."""
    text = (ROOT / ".github/workflows" / workflow).read_text()
    found = re.search(rf"(?ms)^  {re.escape(name)}:\n(.*?)(?=^  [\w-]+:\n|\Z)", text)
    if found is None:
        raise AssertionError(f"{workflow} has no `{name}` job, which test_manual.py checks writes or packs the "
                             "manual: if it was renamed, rename it here too")
    return found[1]


def manual_staging(env, checkout, runner_temp, slug):
    """Runs bundle.yml's payload job's line that stages the manual, from a release's tag checked out at `checkout`."""
    stage = test_bundle.steps("bundle.yml", "payload")["Stage the plug-ins in the private draft"]
    line, = [line.strip() for line in stage.splitlines() if "web/scripts/manual.ts" in line and "release.py" in line]
    (Path(runner_temp) / "payload" / slug).mkdir(parents=True, exist_ok=True)
    subprocess.run(["bash", "-euo", "pipefail", "-c", line], cwd=checkout, check=True,
                   env=dict(env, PY=sys.executable, PRODUCT=slug, RUNNER_TEMP=str(runner_temp)))


def tag_checkout(work, has_script):
    """A release's tag as the payload job checks it out: with web/scripts/manual.ts or from before it."""
    checkout = work / ("tag-with-manual" if has_script else "tag-before-manual")
    if not checkout.exists():
        checkout.mkdir()
        for name in ("factory", "products", "studio.json"):
            (checkout / name).symlink_to(ROOT / name)
        if has_script:
            (checkout / "web/scripts").mkdir(parents=True)
            (checkout / "web/scripts/manual.ts").write_text("// stand-in\n")
    return checkout


@unittest.skipIf(sys.platform == "win32", "the packaging scripts run under bash on macOS and Ubuntu")
class LinuxArchiveTests(test_bundle.Planned):
    def test_a_products_archive_holds_its_manual_licence_and_install_notes(self):
        item = release.product("ligature")
        work = Path(self.tmp.name)
        env = stub_tools(work / "bin", {"node": STUB_NODE})
        payload = work / "payload"
        for plugin in release.plugins(item):
            (payload / "VST3" / f"{plugin['name']}.vst3" / "Contents").mkdir(parents=True)
            (payload / "CLAP").mkdir(exist_ok=True)
            (payload / "CLAP" / f"{plugin['name']}.clap").write_text("clap")
            if "Standalone" in plugin["formats"]:
                (payload / "Standalone").mkdir(exist_ok=True)
                (payload / "Standalone" / plugin["name"]).write_text("app")
        # linux.sh runs from the checkout's root, as release.yml runs it, and writes dist/ there.
        checkout = work / "checkout"
        checkout.mkdir()
        for name in ("factory", "products"):
            (checkout / name).symlink_to(ROOT / name)
        env.update(PRODUCT=item["slug"], NAME=item["name"], VERSION="9.8.7", PUBLISHER="Human Being Audio",
                   WEBSITE="https://humanbeingaudio.com", GITHUB_REPOSITORY="human-being-audio/human-being-audio",
                   GITHUB_SHA="c" * 40, LINUX_FILE="ligature.tar.gz", PAYLOAD=str(payload))
        subprocess.run(["bash", str(HERE / "linux.sh")], cwd=checkout, env=env, check=True)
        archive = checkout / "dist/ligature.tar.gz"
        found = members(archive)
        manual = f"{item['name']}/{release.manual_name(item['name'])}"
        self.assertIn(manual, found)
        self.assertEqual(read_member(archive, manual), "manual of ligature 9.8.7\n")
        self.assertIn(f"{item['name']}/LICENSE", found)
        self.assertNotIn(f"{item['name']}/README.md", found, README.format(where="linux.sh", what="packs it"))
        install = read_member(archive, f"{item['name']}/INSTALL.txt")
        self.assertIn(release.manual_name(item["name"]), install)
        for plugin in release.plugins(item):
            self.assertIn(f"{item['name']}/CLAP/{plugin['name']}.clap", found)
        self.assertIn("run ./install.sh", install)
        self.assertIn("  CLAP/Ligature.clap and CLAP/Ligature Link.clap into ~/.clap/\n", install)
        self.assertIn("  Standalone/Ligature, the app, into ~/.local/bin/ligature\n", install)
        self.assertEqual(read_member(archive, f"{item['name']}/install.list"), f".\t{item['name']}\t9.8.7\n")
        installed, left = installed_from(archive, item["name"], work)
        self.assertLessEqual({".vst3/Ligature.vst3", ".vst3/Ligature Link.vst3", ".clap/Ligature.clap",
                              ".clap/Ligature Link.clap", ".local/bin/ligature"}, installed)
        self.assertEqual(left, set(), "install.sh --uninstall removes everything install.sh installed")

    def test_the_all_plugins_archive_packs_each_releases_own_manual_or_one_that_says_it_is_newer(self):
        work = Path(self.tmp.name)
        env = stub_tools(work / "bin", {"node": STUB_NODE})
        runner_temp = work / "runner"
        payloads = runner_temp / "payload"
        staged = {}
        # bundle.yml's payload job stages each release's plug-ins and LICENSE from its tag, and the manual when the
        # tag has the script that writes it: here every other release does.
        for index, item in enumerate(self.manifest["products"]):
            slug = item["slug"]
            manual_staging(env, tag_checkout(work, index % 2 == 0), runner_temp, slug)
            folder = payloads / slug
            for plugin in item["plugins"]:
                (folder / "VST3" / f"{plugin['name']}.vst3" / "Contents").mkdir(parents=True)
                if "CLAP" in plugin["formats"]:
                    (folder / "CLAP").mkdir(exist_ok=True)
                    (folder / "CLAP" / f"{plugin['name']}.clap").write_text("clap")
                if "Standalone" in plugin["formats"]:
                    (folder / "Standalone").mkdir(exist_ok=True)
                    (folder / "Standalone" / plugin["name"]).write_text("app")
            (folder / "LICENSE").write_text("licence")
            written = folder / release.manual_name(item["name"])
            if index % 2 == 0:
                self.assertTrue(written.is_file(), f"bundle.yml's payload job did not stage {slug}'s manual")
                staged[slug] = written.read_text()
            else:
                self.assertFalse(written.exists())
        self.assertTrue(staged)
        manifest = work / "bundle.json"
        manifest.write_text(json.dumps(self.manifest))
        subprocess.run(["bash", str(HERE / "linux-bundle.sh"), str(payloads), str(manifest), str(work / "dist")],
                       env=env, check=True, capture_output=True)
        archive = work / "dist" / self.manifest["files"]["linux"]
        found = members(archive)
        for item in self.manifest["products"]:
            with self.subTest(product=item["slug"]):
                folder = f"{self.manifest['folder']}/{item['name']}"
                packed = read_member(archive, f"{folder}/{release.manual_name(item['name'])}")
                expected = staged.get(item["slug"], f"manual of {item['slug']} {item['version']} newest\n")
                self.assertEqual(packed, expected, "a release's own manual must be packed as its tag wrote it, and "
                                 "one from before manuals must be the newest, which says so (bundle.py manuals)")
                self.assertIn(f"{folder}/LICENSE", found)
                self.assertNotIn(f"{folder}/README.md", found)
                for plugin in item["plugins"]:
                    self.assertEqual(f"{folder}/CLAP/{plugin['name']}.clap" in found, "CLAP" in plugin["formats"])
        installed, left = installed_from(archive, self.manifest["folder"], work)
        for item in self.manifest["products"]:
            for plugin in item["plugins"]:
                self.assertIn(f".vst3/{plugin['name']}.vst3", installed)
                self.assertEqual(f".clap/{plugin['name']}.clap" in installed, "CLAP" in plugin["formats"])
        self.assertEqual(left, set(), "install.sh --uninstall removes everything install.sh installed")
        self.assertNotIn("README", bundle.install_txt(self.manifest),
                         README.format(where="bundle.py install-txt", what="names it"))
        self.assertIn("manual", bundle.install_txt(self.manifest))


@unittest.skipIf(sys.platform == "win32", "the packaging scripts run under bash on macOS and Ubuntu")
class MacPackageTests(unittest.TestCase):
    def test_the_always_installed_notices_package_holds_the_manual_and_licence(self):
        item = release.product("ligature")
        name = release.manual_name(item["name"])
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            env = stub_tools(work / "bin", {"node": STUB_NODE, **MAC_STUBS})
            artefacts = work / "artefacts"
            for plugin in release.plugins(item):
                for folder, suffix in (("VST3", "vst3"), ("AU", "component"), ("CLAP", "clap"), ("Standalone", "app")):
                    if folder == "Standalone" and "Standalone" not in plugin["formats"]:
                        continue
                    binary = artefacts / folder / f"{plugin['name']}.{suffix}" / "Contents/MacOS" / plugin["name"]
                    binary.parent.mkdir(parents=True)
                    binary.write_text("binary")
            # The product's own release reads products/<slug> and writes its manual; the bundle reads the payload,
            # which holds the manual bundle.py manuals chose.
            staged = work / "staged"
            staged.mkdir()
            (staged / "LICENSE").write_text("licence")
            (staged / name).write_text("the release's own manual\n")
            for notices, expected in ((None, "manual of ligature 9.8.7\n"), (staged, "the release's own manual\n")):
                with self.subTest(notices=notices):
                    packages = work / ("bundle" if notices else "product")
                    run_env = dict(env, PRODUCT=item["slug"], NAME=item["name"], BUNDLE=item["bundle"])
                    if notices:
                        run_env["NOTICES"] = str(notices)
                    subprocess.run(["bash", str(HERE / "macos-components.sh"), str(artefacts), "9.8.7", str(packages),
                                    "--unsigned"], env=run_env, check=True, capture_output=True)
                    location, *files = (packages / f"{item['slug']}-notices.pkg").read_text().splitlines()
                    self.assertEqual(location, f"/Library/Application Support/Human Being Audio/{item['name']}")
                    self.assertEqual(files, ["LICENSE", name],
                                     README.format(where="macos-components.sh", what="packs something else"))
                    self.assertEqual((packages / f"{item['slug']}-notices.pkg.root" / name).read_text(), expected)

    def test_a_clap_goes_into_the_clap_folder_where_its_release_built_one(self):
        item = release.product("ligature")
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            env = stub_tools(work / "bin", {"node": STUB_NODE, **MAC_STUBS})
            artefacts = work / "artefacts"
            for plugin in release.plugins(item):
                for folder, suffix in (("VST3", "vst3"), ("AU", "component"), ("CLAP", "clap"), ("Standalone", "app")):
                    binary = artefacts / folder / f"{plugin['name']}.{suffix}" / "Contents/MacOS" / plugin["name"]
                    binary.parent.mkdir(parents=True, exist_ok=True)
                    binary.write_text("binary")
            older = work / "older.tsv"
            older.write_text("".join(f"{p['key']}\t{p['name']}\t{p['bundle']}\t{','.join(p['formats'])}\n"
                                     for p in release.plugins(dict(item, formats=release.UNRECORDED_FORMATS))))
            for plugin_list, claps in ((None, True), (older, False)):
                with self.subTest(plugin_list=plugin_list):
                    packages = work / ("older" if plugin_list else "current")
                    run_env = dict(env, PRODUCT=item["slug"], NAME=item["name"], BUNDLE=item["bundle"])
                    if plugin_list:
                        run_env["PLUGIN_LIST"] = str(plugin_list)
                    subprocess.run(["bash", str(HERE / "macos-components.sh"), str(artefacts), "9.8.7", str(packages),
                                    "--unsigned"], env=run_env, check=True, capture_output=True)
                    for key, name in (("ligature", "Ligature"), ("ligature-link", "Ligature Link")):
                        package = packages / f"{key}-clap.pkg"
                        self.assertEqual(package.exists(), claps)
                        if claps:
                            location, *files = package.read_text().splitlines()
                            self.assertEqual((location, files),
                                             ("/Library/Audio/Plug-Ins/CLAP", [f"{name}.clap/Contents/MacOS/{name}"]))

    def test_the_manual_is_written_before_any_bundle_is_signed(self):
        script = (HERE / "macos-components.sh").read_text()
        self.assertLess(script.index('release.py" manual'), script.index('package "$artefacts/'),
                        "macos-components.sh must write the manual before signing, so a manual that fails to render "
                        "stops the job before the signing time is spent")

    def test_the_bundle_gives_every_payload_its_manual_before_packaging(self):
        script = (HERE / "macos-bundle.sh").read_text()
        self.assertIn('bundle.py" manuals "$manifest" "$payloads"', script)
        self.assertLess(script.index('bundle.py" manuals'), script.index("macos-components.sh\""),
                        "macos-bundle.sh must run bundle.py manuals before macos-components.sh packs each payload")


class BundleManualTests(test_bundle.Planned):
    @unittest.skipIf(sys.platform == "win32", "the stand-in node is a bash script")
    def test_a_release_without_its_own_manual_gets_the_newest_one_which_says_so(self):
        work = Path(self.tmp.name)
        env = stub_tools(work / "bin", {"node": STUB_NODE})
        payloads = work / "payloads"
        first, *rest = self.manifest["products"]
        for item in self.manifest["products"]:
            (payloads / item["slug"]).mkdir(parents=True)
        own = payloads / first["slug"] / release.manual_name(first["name"])
        own.write_text("the release's own manual\n")
        manifest = work / "bundle.json"
        manifest.write_text(json.dumps(self.manifest))
        run = subprocess.run([sys.executable, str(HERE / "bundle.py"), "manuals", str(manifest), str(payloads)],
                             env=env, check=True, capture_output=True, text=True)
        self.assertEqual(own.read_text(), "the release's own manual\n")
        for item in rest:
            with self.subTest(product=item["slug"]):
                written = payloads / item["slug"] / release.manual_name(item["name"])
                self.assertEqual(written.read_text(), f"manual of {item['slug']} {item['version']} newest\n")
                self.assertIn(f"{item['slug']}: its release has no manual of its own", run.stderr)
        self.assertNotIn(first["slug"] + ":", run.stderr)


class WindowsInstallerTests(test_bundle.Planned):
    def test_a_products_installer_installs_its_manual_and_removes_any_old_readme(self):
        manual = r"C:\a\_temp\Ligature manual.html"
        include = release.nsis(release.plugins(release.product("ligature")), manual)
        self.assertIn(r'!define MANUAL "C:\a\_temp\Ligature manual.html"', include)
        nsi = (HERE / "windows.nsi").read_text(encoding="utf-8-sig")
        install, uninstall = nsi.split('Section "Uninstall"')
        self.assertLess(nsi.index('!include "$%PLUGIN_COMPANIONS%"'), nsi.index('File "${MANUAL}"'))
        self.assertIn('File "${MANUAL}"', install)
        self.assertNotRegex(nsi, r"(?m)^\s*File .*README", README.format(where="windows.nsi", what="installs it"))
        # An update over a release that shipped README.md removes it, and so does the uninstaller.
        self.assertIn(r'Delete "$INSTDIR\README.md"', install)
        self.assertIn(r'Delete "$INSTDIR\${NAME} manual.html"', uninstall)
        self.assertIn(r'Delete "$INSTDIR\README.md"', uninstall)

    def test_the_all_plugins_installer_installs_each_payloads_manual_and_removes_any_old_readme(self):
        nsi = (HERE / "windows-bundle.nsi").read_text(encoding="utf-8-sig")
        install = nsi[nsi.index("!macro InstallProduct _SLUG _NAME _VERSION"):]
        install = install[:install.index("!macroend")]
        remove = nsi[nsi.index("!macro RemoveProduct _SLUG _NAME"):]
        remove = remove[:remove.index("!macroend")]
        self.assertIn(r'File "$%PAYLOADS%\${_SLUG}\${_NAME} manual.html"', install,
                      "windows-bundle.nsi packs each product's manual from its payload, as bundle.py manuals left it")
        self.assertNotRegex(nsi, r"(?m)^\s*File .*README", README.format(where="windows-bundle.nsi", what="installs it"))
        self.assertIn(r'Delete "$INSTDIR\${_NAME}\README.md"', install)
        self.assertIn(r'Delete "$INSTDIR\${_NAME} manual.html"', remove)
        self.assertIn(r'Delete "$INSTDIR\README.md"', remove)

    @unittest.skipIf(sys.platform == "win32", "the stand-in node is a bash script")
    def test_a_products_nsis_include_writes_its_manual_beside_it(self):
        work = Path(self.tmp.name)
        env = stub_tools(work / "bin", {"node": STUB_NODE})
        include = work / "companions.nsh"
        subprocess.run([sys.executable, str(HERE / "release.py"), "nsis", "ligature", str(include)], env=env, check=True)
        manual = work / release.manual_name("Ligature")
        self.assertEqual(manual.read_text(), f"manual of ligature {release.product('ligature')['version']}\n")
        self.assertIn(f'!define MANUAL "{manual}"', include.read_text(encoding="utf-8-sig"))


class NodeTests(unittest.TestCase):
    def test_node_must_run_typescript_as_written(self):
        for version, runs in (("v26.0.0", True), ("v22.18.0", True), ("v22.17.1", False), ("v23.5.0", False),
                              ("v23.6.0", True), ("v20.19.0", False), ("", False)):
            with self.subTest(version=version):
                self.assertEqual(release.runs_typescript(version), runs)

    def test_a_missing_or_old_node_says_what_the_workflow_needs(self):
        with mock.patch.object(release.shutil, "which", return_value=None), \
                self.assertRaisesRegex(SystemExit, r"Node 22\.18 or newer.*actions/setup-node"):
            release.manual("ligature", ".", "1.0.0")
        old = subprocess.CompletedProcess([], 0, stdout="v20.19.0\n")
        with mock.patch.object(release.shutil, "which", return_value="/usr/bin/node"), \
                mock.patch.object(release.subprocess, "run", return_value=old), \
                self.assertRaisesRegex(SystemExit, r"found v20\.19\.0"):
            release.manual("ligature", ".", "1.0.0")

    def test_every_product_writes_a_self_contained_manual_naming_its_version(self):
        if not (usable_node() and (ROOT / "web/scripts/manual.ts").exists()):
            self.skipTest("needs Node 22.18 or newer and web/, which the factory job's checkout leaves out; the "
                          "website job's npm test renders every manual, and release.yml's prepare job this one")
        with tempfile.TemporaryDirectory() as tmp:
            for slug, settings in release.PRODUCTS.items():
                with self.subTest(product=slug):
                    path = release.manual(slug, tmp, "9.8.7")
                    self.assertEqual(path.name, release.manual_name(settings["name"]))
                    html = path.read_text(encoding="utf-8")
                    self.assertIn(f"<title>{settings['name']} 9.8.7 manual", html)
                    self.assertIn(f"{release.STUDIO['website']}/plugins/{slug}/manual", html)
                    self.assertNotRegex(html, r"\ssrc=|<link\b|@import|url\(")
                    reference = json.loads((ROOT / "products" / slug / "docs/parameters.json").read_text())
                    for parameter in reference["parameters"]:
                        self.assertIn(f'id="param-{parameter["id"]}"', html)
                    newest = release.manual(slug, tmp, "0.0.1", newest=True).read_text(encoding="utf-8")
                    self.assertIn(f"<title>{settings['name']} manual · ", newest)
                    self.assertNotIn("0.0.1 manual", newest)


class WorkflowTests(unittest.TestCase):
    def test_a_job_that_is_not_there_says_so(self):
        with self.assertRaisesRegex(AssertionError, "release.yml has no `nonesuch` job"):
            job("release.yml", "nonesuch")

    def test_every_job_that_writes_the_manual_sets_up_a_node_that_can(self):
        todo = ("{workflow}'s {job} job writes or packs the manual with release.py manual: give it "
                "`- uses: actions/setup-node@<sha> # v7.x.y` (pinned like every release action) with a node-version "
                "of 22.18 or newer before `{before}`")
        for workflow, name, before in (("release.yml", "prepare", "release.py manual"),
                                       ("release.yml", "package", "notarize.sh"),
                                       ("release.yml", "package", "release.py nsis"),
                                       ("release.yml", "package", "linux.sh"),
                                       ("bundle.yml", "payload", "release.py manual"),
                                       ("bundle.yml", "macos", "notarize.sh --bundle"),
                                       ("bundle.yml", "windows", "bundle.py manuals"),
                                       ("bundle.yml", "linux", "linux-bundle.sh")):
            with self.subTest(workflow=workflow, job=name, step=before):
                text = job(workflow, name)
                message = todo.format(workflow=workflow, job=name, before=before)
                self.assertIn("actions/setup-node@", text, message)
                self.assertIn(before, text, message)
                self.assertLess(text.index("actions/setup-node@"), text.index(before), message)
                setup = text[text.index("actions/setup-node@"):]
                version = re.search(r"node-version: '?(\d+(?:\.\d+)?)", setup)
                self.assertIsNotNone(version, message)
                self.assertTrue(release.runs_typescript(f"v{version[1]}.0" if "." not in version[1]
                                                        else f"v{version[1]}"), message)
                self.assertNotRegex(setup[:setup.index("\n      - ")], r"(?m)^\s+if:", message)

    def test_node_is_ready_before_the_long_build_and_a_broken_manual_stops_the_release_first(self):
        for workflow, name in (("release.yml", "package"), ("bundle.yml", "payload")):
            keys = list(test_bundle.steps(workflow, name))
            with self.subTest(workflow=workflow, job=name):
                self.assertTrue(keys[1].startswith("uses: actions/setup-node@"),
                                 f"{workflow}'s {name} job must set up Node directly after checkout, so a failure "
                                 "there costs nothing and the build steps stay identical to the bundle's")
        check = test_bundle.steps("release.yml", "prepare")["Check source and version"]
        render = 'python3 factory/release/release.py manual "$PRODUCT" "$RUNNER_TEMP"'
        self.assertIn(render, check, "release.yml's prepare job must render the product's manual, so a broken one "
                      "stops the release before any build")
        self.assertLess(check.index(render), check.index("gh release create"))

    def test_a_bundled_release_packs_the_manual_its_own_tag_wrote_when_it_has_one(self):
        todo = ("bundle.yml's payload job checks out each release's tag: it must write the manual there, beside "
                "LICENSE, when the tag has web/scripts/manual.ts, so the bundle never packs main's manual under "
                "that release's version")
        stage = test_bundle.steps("bundle.yml", "payload")["Stage the plug-ins in the private draft"]
        self.assertRegex(stage, r'if \[\[ -f web/scripts/manual\.ts \]\]; then "\$PY" factory/release/release\.py '
                         r'manual "\$PRODUCT" "\$RUNNER_TEMP/payload/\$PRODUCT"; fi', todo)
        self.assertLess(stage.index('cp "products/$PRODUCT/LICENSE"'), stage.index("release.py manual"), todo)
        self.assertLess(stage.index("release.py manual"), stage.index("tar -C"), todo)
        windows = job("bundle.yml", "windows")
        self.assertLess(windows.index("bundle.py manuals"), windows.index("bundle.py nsis"),
                        "bundle.yml's windows job must give every payload its manual (bundle.py manuals) before NSIS")
        self.assertIn('bundle.py" manuals "$manifest" "$payloads"', (HERE / "linux-bundle.sh").read_text())

    def test_no_package_stages_the_developer_readme(self):
        for name in ("linux.sh", "linux-bundle.sh", "macos-components.sh", "macos-bundle.sh", "macos.sh",
                     "windows.nsi", "windows-bundle.nsi"):
            text = (HERE / name).read_text(encoding="utf-8-sig")
            with self.subTest(file=name):
                staged = [line for line in text.splitlines() if "README" in line and "Delete" not in line
                          and not line.lstrip().startswith((";", "#"))]
                self.assertEqual(staged, [], README.format(where=name, what="names it"))
        payload = job("bundle.yml", "payload")
        self.assertNotIn("README.md", payload, README.format(where="bundle.yml's payload job", what="stages it"))


if __name__ == "__main__":
    unittest.main()
