import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
SCRIPT = HERE / "linux-install.sh"


def stage_plugin(folder, name, plugins, app=True, clap=True):
    """One plug-in's directory as linux.sh lays it out: VST3/, CLAP/ and Standalone/."""
    for plugin in plugins:
        (folder / "VST3" / f"{plugin}.vst3" / "Contents" / "x86_64-linux").mkdir(parents=True)
        (folder / "VST3" / f"{plugin}.vst3" / "Contents" / "x86_64-linux" / f"{plugin}.so").write_text(plugin)
        if clap:
            (folder / "CLAP").mkdir(exist_ok=True)
            (folder / "CLAP" / f"{plugin}.clap").write_text(plugin)
    (folder / "Standalone").mkdir(exist_ok=True)
    if app:
        (folder / "Standalone" / name).write_text("#!/bin/sh\n")


def archive(root, rows):
    """An extracted archive: install.sh and install.list beside the plug-ins' directories."""
    root.mkdir(parents=True)
    shutil.copy(SCRIPT, root / "install.sh")
    (root / "install.sh").chmod(0o755)
    (root / "install.list").write_text("".join("\t".join(row) + "\n" for row in rows))
    return root


@unittest.skipIf(sys.platform == "win32", "install.sh runs under bash on Linux")
class LinuxInstallTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.work = Path(self.tmp.name)
        self.home = self.work / "home with space"
        self.home.mkdir()
        self.env = {"HOME": str(self.home), "PATH": os.environ["PATH"], "LANG": "C"}
        self.product = archive(self.work / "Tract Form 1.2.0", [(".", "Tract Form", "1.2.0")])
        stage_plugin(self.product, "Tract Form", ["Tract Form"])

    def tearDown(self):
        self.tmp.cleanup()

    def run_script(self, root, *args, ok=True):
        done = subprocess.run(
            [str(root / "install.sh"), *args], env=self.env, check=False, capture_output=True, text=True
        )
        if ok:
            self.assertEqual(done.returncode, 0, done.stderr)
        return done

    def installed(self):
        return sorted(
            str(p.relative_to(self.home)) for p in self.home.rglob("*") if not p.is_dir() or p.suffix in (".vst3",)
        )

    def test_it_installs_each_format_for_the_user_and_writes_what_went_where(self):
        out = self.run_script(self.product).stdout
        self.assertTrue((self.home / ".vst3/Tract Form.vst3/Contents/x86_64-linux/Tract Form.so").is_file())
        self.assertTrue((self.home / ".clap/Tract Form.clap").is_file())
        app = self.home / ".local/bin/tract-form"
        self.assertTrue(app.is_file())
        self.assertTrue(os.access(app, os.X_OK), "the app must be runnable from ~/.local/bin")
        receipt = self.home / ".local/share/Human Being Audio/installed/Tract Form.txt"
        self.assertEqual(
            receipt.read_text().splitlines(),
            [
                "version 1.2.0",
                f"{self.home}/.vst3/Tract Form.vst3",
                f"{self.home}/.clap/Tract Form.clap",
                f"{self.home}/.local/bin/tract-form",
            ],
        )
        self.assertIn("Installed Tract Form 1.2.0:", out)
        self.assertIn("Rescan plug-ins in your host.", out)
        self.assertIn("~/.local/bin is not on your PATH yet", out)
        self.assertFalse(list(self.home.rglob("*.installing")), "a finished install leaves no temporary copy")

    def test_it_runs_as_sh_install_sh_too(self):
        # Ubuntu's sh is dash, which can't read the bash the rest of the script is written in.
        done = subprocess.run(
            ["sh", str(self.product / "install.sh")], env=self.env, check=False, capture_output=True, text=True
        )
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertTrue((self.home / ".vst3/Tract Form.vst3").is_dir())

    def test_it_installs_only_the_formats_the_archive_holds(self):
        vst3_only = archive(self.work / "Kick Stencil", [(".", "Kick Stencil", "2.0.0")])
        stage_plugin(vst3_only, "Kick Stencil", ["Kick Stencil"], app=False, clap=False)
        self.run_script(vst3_only)
        self.assertTrue((self.home / ".vst3/Kick Stencil.vst3").is_dir())
        self.assertFalse((self.home / ".clap").exists())
        self.assertFalse((self.home / ".local/bin").exists())

    def test_it_says_what_it_replaces(self):
        self.run_script(self.product)
        self.assertIn("Reinstalling Tract Form 1.2.0.", self.run_script(self.product).stdout)
        later = archive(self.work / "later", [(".", "Tract Form", "1.10.0-beta")])
        stage_plugin(later, "Tract Form", ["Tract Form"])
        self.assertIn(
            "Replacing Tract Form 1.2.0 with 1.10.0-beta.",
            self.run_script(later).stdout,
            "versions compare part by part as numbers, so 1.10 is newer than 1.2",
        )
        self.assertIn(
            "Replacing Tract Form 1.10.0-beta with 1.2.0, which is older.", self.run_script(self.product).stdout
        )

    def test_it_names_a_file_it_did_not_install_before_replacing_it(self):
        (self.home / ".clap").mkdir()
        (self.home / ".clap/Tract Form.clap").write_text("copied by hand")
        out = self.run_script(self.product).stdout
        self.assertIn(f"Replacing {self.home}/.clap/Tract Form.clap, which install.sh did not install.", out)
        self.assertEqual((self.home / ".clap/Tract Form.clap").read_text(), "Tract Form")

    def test_uninstall_removes_what_it_installed_and_nothing_else(self):
        (self.home / ".vst3/Other.vst3").mkdir(parents=True)
        (self.home / ".local/bin").mkdir(parents=True)
        (self.home / ".local/bin/tool").write_text("mine")
        before = self.installed()
        self.run_script(self.product)
        out = self.run_script(self.product, "--uninstall").stdout
        self.assertIn("Removed Tract Form 1.2.0.", out)
        self.assertEqual(self.installed(), before)
        self.assertIn("nothing to remove", self.run_script(self.product, "--uninstall").stdout)

    def test_uninstall_never_removes_a_path_outside_the_plug_in_folders(self):
        self.run_script(self.product)
        outside = self.work / "keep me"
        outside.write_text("keep")
        receipt = self.home / ".local/share/Human Being Audio/installed/Tract Form.txt"
        with receipt.open("a") as out:
            out.write(
                f"{outside}\n{self.home}/.vst3/../keep\n{self.home}/.vst3\n{self.home}/.clap/..\n"
                f"{self.home}/.local/bin/.\n{self.home}/.vst3//\n{self.home}/.clap/a/b\n"
            )
        (self.home / ".vst3/Other.vst3").mkdir()
        (self.home / "keep").write_text("keep")
        self.run_script(self.product, "--uninstall")
        self.assertTrue(outside.exists())
        self.assertTrue((self.home / "keep").exists())
        self.assertTrue((self.home / ".vst3/Other.vst3").is_dir())
        self.assertTrue((self.home / ".local/bin").is_dir())

    def test_an_install_that_stops_partway_can_be_uninstalled(self):
        (self.home / ".local").mkdir()
        (self.home / ".local/bin").write_text("a file where the folder should be")
        failed = self.run_script(self.product, ok=False)
        self.assertEqual(failed.returncode, 1)
        self.assertTrue((self.home / ".vst3/Tract Form.vst3").is_dir())
        self.assertIn("Removed Tract Form 1.2.0", self.run_script(self.product, "--uninstall").stdout)
        self.assertFalse((self.home / ".vst3/Tract Form.vst3").exists())
        self.assertFalse((self.home / ".clap/Tract Form.clap").exists())
        self.assertEqual(list(self.home.rglob("*.installing")), [])

    def test_a_failed_upgrade_does_not_delete_the_working_installation_first(self):
        self.run_script(self.product)
        broken = archive(self.work / "broken", [(".", "Tract Form", "1.3.0")])
        stage_plugin(broken, "Tract Form", ["Tract Form"])
        # Make the source VST3 unreadable so the very first copy fails before anything is moved into place.
        bad = broken / "VST3/Tract Form.vst3/Contents/x86_64-linux/Tract Form.so"
        bad.chmod(0o000)
        try:
            failed = self.run_script(broken, ok=False)
            self.assertEqual(failed.returncode, 1)
            self.assertEqual(
                (self.home / ".vst3/Tract Form.vst3/Contents/x86_64-linux/Tract Form.so").read_text(), "Tract Form"
            )
            self.assertTrue((self.home / ".clap/Tract Form.clap").is_file())
            self.assertTrue((self.home / ".local/bin/tract-form").is_file())
        finally:
            bad.chmod(0o644)

    def test_an_upgrade_removes_obsolete_files_after_placing_the_new_ones(self):
        with_old = archive(self.work / "with-old", [(".", "Tract Form", "1.1.0")])
        stage_plugin(with_old, "Tract Form", ["Tract Form", "Tract Form Old"])
        self.run_script(with_old)
        self.assertTrue((self.home / ".vst3/Tract Form Old.vst3").is_dir())
        out = self.run_script(self.product).stdout
        self.assertNotIn("which install.sh did not install", out)
        self.assertFalse((self.home / ".vst3/Tract Form Old.vst3").exists())
        self.assertTrue((self.home / ".vst3/Tract Form.vst3").is_dir())
        receipt = self.home / ".local/share/Human Being Audio/installed/Tract Form.txt"
        self.assertNotIn("Tract Form Old", receipt.read_text())

    def test_a_release_is_newer_than_its_pre_release(self):
        beta = archive(self.work / "beta", [(".", "Tract Form", "1.2.0-beta")])
        stage_plugin(beta, "Tract Form", ["Tract Form"])
        self.run_script(beta)
        self.assertIn("Replacing Tract Form 1.2.0-beta with 1.2.0.\n", self.run_script(self.product).stdout)
        self.assertIn("Replacing Tract Form 1.2.0 with 1.2.0-beta, which is older.", self.run_script(beta).stdout)

    def test_the_bundle_installs_and_removes_the_plug_ins_named(self):
        bundle = archive(
            self.work / "All Plugins", [("Tract Form", "Tract Form", "1.2.0"), ("Pole Field", "Pole Field", "3.0.0")]
        )
        stage_plugin(bundle / "Tract Form", "Tract Form", ["Tract Form"])
        stage_plugin(bundle / "Pole Field", "Pole Field", ["Pole Field"])
        self.run_script(bundle, "Pole Field")
        self.assertTrue((self.home / ".vst3/Pole Field.vst3").is_dir())
        self.assertTrue((self.home / ".clap/Pole Field.clap").is_file())
        self.assertFalse((self.home / ".vst3/Tract Form.vst3").exists())
        self.run_script(bundle)
        self.assertTrue((self.home / ".vst3/Tract Form.vst3").is_dir())
        self.run_script(bundle, "--uninstall", "Pole Field")
        self.assertFalse((self.home / ".vst3/Pole Field.vst3").exists())
        self.assertFalse((self.home / ".clap/Pole Field.clap").exists())
        self.assertTrue((self.home / ".vst3/Tract Form.vst3").is_dir())
        self.run_script(bundle, "--uninstall")
        self.assertFalse((self.home / ".vst3/Tract Form.vst3").exists())

    def test_it_fails_with_a_sentence(self):
        failed = self.run_script(self.product, "Nope", ok=False)
        self.assertEqual(failed.returncode, 1)
        self.assertEqual(
            failed.stderr, 'install.sh: this archive holds no plug-in called "Nope". It holds "Tract Form".\n'
        )
        self.assertEqual(self.run_script(self.product, "--system", ok=False).returncode, 1)
        (self.product / "install.list").unlink()
        failed = self.run_script(self.product, ok=False)
        self.assertEqual(failed.returncode, 1)
        self.assertIn("install.list is missing", failed.stderr)
        self.assertFalse((self.home / ".vst3").exists())


if __name__ == "__main__":
    unittest.main()
