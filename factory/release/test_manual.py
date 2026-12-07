"""Every installer carries the plug-in's user manual (release.py manual), never the developer README.md."""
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

# Node for the packaging tests: checks it was asked for web/scripts/manual.ts SLUG VERSION OUT and writes a stand-in.
STUB_NODE = r"""#!/usr/bin/env bash
set -eu
if [[ $1 == --version ]]; then echo v26.0.0; exit; fi
[[ $1 == */web/scripts/manual.ts && $# -eq 4 ]] || { echo "unexpected node $*" >&2; exit 9; }
printf 'manual of %s %s\n' "$2" "$3" > "$4"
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


@unittest.skipIf(sys.platform == "win32", "the packaging scripts run under bash on macOS and Ubuntu")
class LinuxArchiveTests(test_bundle.Planned):
    def test_a_products_archive_holds_its_manual_licence_and_install_notes(self):
        item = release.product("ligature")
        work = Path(self.tmp.name)
        env = stub_tools(work / "bin", {"node": STUB_NODE})
        payload = work / "payload"
        for plugin in release.plugins(item):
            (payload / "VST3" / f"{plugin['name']}.vst3" / "Contents").mkdir(parents=True)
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
        self.assertIn(release.manual_name(item["name"]), read_member(archive, f"{item['name']}/INSTALL.txt"))

    def test_the_all_plugins_archive_holds_each_products_manual_at_its_bundled_version(self):
        work = Path(self.tmp.name)
        env = stub_tools(work / "bin", {"node": STUB_NODE})
        payloads = work / "payloads"
        # bundle.yml's payload job stages the plug-ins and LICENSE; the manual is written at packaging.
        for item in self.manifest["products"]:
            folder = payloads / item["slug"]
            for plugin in item["plugins"]:
                (folder / "VST3" / f"{plugin['name']}.vst3" / "Contents").mkdir(parents=True)
                if "Standalone" in plugin["formats"]:
                    (folder / "Standalone").mkdir(exist_ok=True)
                    (folder / "Standalone" / plugin["name"]).write_text("app")
            (folder / "LICENSE").write_text("licence")
        manifest = work / "bundle.json"
        manifest.write_text(json.dumps(self.manifest))
        subprocess.run(["bash", str(HERE / "linux-bundle.sh"), str(payloads), str(manifest), str(work / "dist")],
                       env=env, check=True, capture_output=True)
        archive = work / "dist" / self.manifest["files"]["linux"]
        found = members(archive)
        for item in self.manifest["products"]:
            with self.subTest(product=item["slug"]):
                folder = f"{self.manifest['folder']}/{item['name']}"
                manual = f"{folder}/{release.manual_name(item['name'])}"
                self.assertEqual(read_member(archive, manual), f"manual of {item['slug']} {item['version']}\n")
                self.assertIn(f"{folder}/LICENSE", found)
                self.assertNotIn(f"{folder}/README.md", found)
        self.assertNotIn("README", bundle.install_txt(self.manifest),
                         README.format(where="bundle.py install-txt", what="names it"))
        self.assertIn("manual", bundle.install_txt(self.manifest))


@unittest.skipIf(sys.platform == "win32", "the packaging scripts run under bash on macOS and Ubuntu")
class MacPackageTests(unittest.TestCase):
    def test_the_always_installed_notices_package_holds_the_manual_and_licence(self):
        item = release.product("ligature")
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            env = stub_tools(work / "bin", {"node": STUB_NODE, **MAC_STUBS})
            artefacts = work / "artefacts"
            for plugin in release.plugins(item):
                for folder, suffix in (("VST3", "vst3"), ("AU", "component"), ("Standalone", "app")):
                    if folder == "Standalone" and "Standalone" not in plugin["formats"]:
                        continue
                    binary = artefacts / folder / f"{plugin['name']}.{suffix}" / "Contents/MacOS" / plugin["name"]
                    binary.parent.mkdir(parents=True)
                    binary.write_text("binary")
            # The product's own release reads products/<slug>; the bundle reads the payload bundle.yml staged.
            staged = work / "staged"
            staged.mkdir()
            (staged / "LICENSE").write_text("licence")
            for notices in (None, staged):
                with self.subTest(notices=notices):
                    packages = work / ("bundle" if notices else "product")
                    run_env = dict(env, PRODUCT=item["slug"], NAME=item["name"], BUNDLE=item["bundle"])
                    if notices:
                        run_env["NOTICES"] = str(notices)
                    subprocess.run(["bash", str(HERE / "macos-components.sh"), str(artefacts), "9.8.7", str(packages),
                                    "--unsigned"], env=run_env, check=True, capture_output=True)
                    location, *files = (packages / f"{item['slug']}-notices.pkg").read_text().splitlines()
                    self.assertEqual(location, f"/Library/Application Support/Human Being Audio/{item['name']}")
                    self.assertEqual(files, ["LICENSE", release.manual_name(item["name"])],
                                     README.format(where="macos-components.sh", what="packs something else"))
                    manual = packages / f"{item['slug']}-notices.pkg.root" / release.manual_name(item["name"])
                    self.assertEqual(manual.read_text(), "manual of ligature 9.8.7\n")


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

    def test_the_all_plugins_installer_installs_each_manual_and_removes_any_old_readme(self):
        manuals = Path(self.tmp.name) / "manuals"
        script = bundle.nsis(self.manifest, manuals)
        for item in self.manifest["products"]:
            manual = manuals / item["slug"] / release.manual_name(item["name"])
            self.assertIn(f'!insertmacro InstallProduct "{item["slug"]}" "{item["name"]}" "{item["version"]}" '
                          f'"{manual}"', script)
        nsi = (HERE / "windows-bundle.nsi").read_text(encoding="utf-8-sig")
        install = nsi[nsi.index("!macro InstallProduct _SLUG _NAME _VERSION _MANUAL"):]
        install = install[:install.index("!macroend")]
        remove = nsi[nsi.index("!macro RemoveProduct _SLUG _NAME"):]
        remove = remove[:remove.index("!macroend")]
        self.assertIn('File "${_MANUAL}"', install)
        self.assertNotRegex(nsi, r"(?m)^\s*File .*README", README.format(where="windows-bundle.nsi", what="installs it"))
        self.assertIn(r'Delete "$INSTDIR\${_NAME}\README.md"', install)
        self.assertIn(r'Delete "$INSTDIR\${_NAME} manual.html"', remove)
        self.assertIn(r'Delete "$INSTDIR\README.md"', remove)

    @unittest.skipIf(sys.platform == "win32", "the stand-in node is a bash script")
    def test_nsis_commands_write_each_manual_beside_the_include(self):
        work = Path(self.tmp.name)
        env = stub_tools(work / "bin", {"node": STUB_NODE})
        include = work / "companions.nsh"
        subprocess.run([sys.executable, str(HERE / "release.py"), "nsis", "ligature", str(include)], env=env, check=True)
        manual = work / release.manual_name("Ligature")
        self.assertEqual(manual.read_text(), f"manual of ligature {release.product('ligature')['version']}\n")
        self.assertIn(f'!define MANUAL "{manual}"', include.read_text(encoding="utf-8-sig"))
        manifest = work / "bundle.json"
        manifest.write_text(json.dumps(self.manifest))
        sections = work / "sections.nsh"
        subprocess.run([sys.executable, str(HERE / "bundle.py"), "nsis", str(manifest), str(sections)], env=env,
                       check=True)
        for item in self.manifest["products"]:
            written = work / "manuals" / item["slug"] / release.manual_name(item["name"])
            self.assertEqual(written.read_text(), f"manual of {item['slug']} {item['version']}\n")
            self.assertIn(f'"{written}"', sections.read_text(encoding="utf-8-sig"))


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
                          "website job's npm test renders every manual")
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


class WorkflowTests(unittest.TestCase):
    def job(self, workflow, name):
        text = (ROOT / ".github/workflows" / workflow).read_text()
        return re.search(rf"(?ms)^  {name}:\n(.*?)(?=^  [\w-]+:\n|\Z)", text)[1]

    def test_every_packaging_job_sets_up_a_node_that_writes_the_manual(self):
        todo = ("{workflow}'s {job} job packages installers, which run release.py manual: give it "
                "`- uses: actions/setup-node@v7` with a node-version of 22.18 or newer before `{before}`")
        for workflow, job, before in (("release.yml", "package", "notarize.sh"),
                                      ("release.yml", "package", "release.py nsis"),
                                      ("release.yml", "package", "linux.sh"),
                                      ("bundle.yml", "macos", "notarize.sh --bundle"),
                                      ("bundle.yml", "windows", "bundle.py nsis"),
                                      ("bundle.yml", "linux", "linux-bundle.sh")):
            with self.subTest(workflow=workflow, job=job, step=before):
                text = self.job(workflow, job)
                message = todo.format(workflow=workflow, job=job, before=before)
                self.assertIn("actions/setup-node@", text, message)
                self.assertLess(text.index("actions/setup-node@"), text.index(before), message)
                setup = text[text.index("actions/setup-node@"):]
                version = re.search(r"node-version: '?(\d+(?:\.\d+)?)", setup)
                self.assertIsNotNone(version, message)
                self.assertTrue(release.runs_typescript(f"v{version[1]}.0" if "." not in version[1]
                                                        else f"v{version[1]}"), message)
                self.assertNotRegex(setup[:setup.index("\n      - ")], r"(?m)^\s+if:", message)

    def test_no_package_stages_the_developer_readme(self):
        for name in ("linux.sh", "linux-bundle.sh", "macos-components.sh", "macos-bundle.sh", "macos.sh",
                     "windows.nsi", "windows-bundle.nsi"):
            text = (HERE / name).read_text(encoding="utf-8-sig")
            with self.subTest(file=name):
                staged = [line for line in text.splitlines() if "README" in line and "Delete" not in line]
                self.assertEqual(staged, [], README.format(where=name, what="names it"))
        payload = self.job("bundle.yml", "payload")
        self.assertNotIn("README.md", payload, README.format(where="bundle.yml's payload job", what="stages it"))


if __name__ == "__main__":
    unittest.main()
