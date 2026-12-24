import json
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

import aax_payload

import release


class AaxPayloadTests(unittest.TestCase):
    def test_staging_preserves_the_exact_payload_and_executable_mode(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            bundle = root / "Nitride.aaxplugin"
            binary = bundle / "Contents" / "MacOS" / "Nitride"
            binary.parent.mkdir(parents=True)
            binary.write_bytes(b"test Mach-O")
            binary.chmod(0o755)
            record = aax_payload.identity("nitride", "1.2.3", "a" * 40, "macos")
            archive = root / "aax-macos.zip"
            aax_payload.write_bundle(bundle, record, archive)
            sha = aax_payload.digest(archive)
            dest = root / "signed"
            with self.assertRaisesRegex(ValueError, "archive digest changed"):
                aax_payload.unpack(archive, record, "b" * 64, dest)
            with self.assertRaisesRegex(ValueError, "does not match"):
                aax_payload.unpack(archive, {**record, "source": "b" * 40}, sha, dest)
            staged = aax_payload.unpack(archive, record, sha, dest)
            aax_payload.compare(bundle, staged)
            if not sys.platform.startswith("win"):
                self.assertEqual((staged / binary.relative_to(bundle)).stat().st_mode & 0o777, 0o755)
            with self.assertRaises(FileExistsError):
                aax_payload.unpack(archive, record, sha, dest)
            (staged / binary.relative_to(bundle)).write_bytes(b"mutated")
            with self.assertRaisesRegex(ValueError, "differs"):
                aax_payload.compare(bundle, staged)

    def test_staging_refuses_paths_outside_the_bundle(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            record = aax_payload.identity("nitride", "1.2.3", "a" * 40, "windows")
            archive = root / "aax-windows.zip"
            with zipfile.ZipFile(archive, "w") as zf:
                zf.writestr(aax_payload.RECORD, json.dumps(record))
                zf.writestr("Nitride.aaxplugin/Contents/../../unrelated", b"fixture")
            with self.assertRaisesRegex(ValueError, "Unexpected AAX archive entry"):
                aax_payload.unpack(archive, record, aax_payload.digest(archive), root / "signed")
            self.assertFalse((root / "unrelated").exists())

    def test_release_records_formats_without_advertising_linux_aax(self):
        item = release.product("nitride")
        shas = {"macos": "a" * 64, "windows": "b" * 64}
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            for name in item["assets"].values():
                (root / name).write_bytes(b"package fixture")
            legacy, _ = release.manifest(item, root, "c" * 40)
            record, _ = release.manifest(
                {**item, "formats": (*release.FORMATS, "AAX"), "aaxPayloads": shas},
                root,
                "c" * 40,
            )
            self.assertNotIn("aaxPayloads", legacy)
            new = release.from_record(item, record)
            self.assertEqual(new["aaxPayloads"], shas)
            (plugin,) = release.plugins(new)
            for platform in ("macos", "windows"):
                self.assertEqual(release.bundle_files(plugin, platform)["AAX"], "Nitride.aaxplugin")
            self.assertNotIn("AAX", release.bundle_files(plugin, "linux"))
            self.assertNotIn("Nitride.aaxplugin", "\n".join(release.sign_list([plugin], "payload")))
            with self.assertRaisesRegex(ValueError, "Mac and Windows"):
                release.from_record(item, {**record, "aaxPayloads": {"macos": shas["macos"]}})
