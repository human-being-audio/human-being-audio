"""Exercise the same checkout gate used before release credentials become available."""

import subprocess
import tempfile
import unittest
from pathlib import Path

import release


class ReleaseSourceTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.git("init", "-q", "-b", "main")
        self.workflow = self.root / ".github/workflows/release.yml"
        self.workflow.parent.mkdir(parents=True)
        self.workflow.write_text("workflow")
        self.product = self.root / "product"
        self.product.write_text("approved")
        self.pin = self.commit()
        self.git("checkout", "-qb", "topic")
        (self.root / "other").write_text("intermediate")
        self.topic = self.commit()
        self.git("checkout", "-q", "main")
        self.product.write_text("next release")
        self.commit()
        self.git("merge", "-q", "--no-edit", "topic")

    def git(self, *args):
        return subprocess.check_output(
            ["git", "-c", "user.name=test", "-c", "user.email=test@example.org", "-c", "commit.gpgSign=false", *args],
            cwd=self.root,
            text=True,
        ).strip()

    def commit(self):
        self.git("add", ".")
        self.git("commit", "-qm", "test")
        return self.git("rev-parse", "HEAD")

    def select(self, sha):
        return subprocess.run(
            ["bash", str(release.ROOT / "factory/release/select-source.sh"), sha, self.git("rev-parse", "HEAD")],
            cwd=self.root,
            capture_output=True,
            check=False,
            text=True,
        )

    def test_later_product_edits_do_not_change_the_approved_checkout(self):
        result = self.select(self.pin)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(self.git("rev-parse", "HEAD"), self.pin)
        self.assertEqual(self.product.read_text(), "approved")
        self.assertFalse((self.root / "other").exists())

    def test_rejects_non_main_and_incompatible_workflows_before_checkout(self):
        for value in ("main", self.pin[:8], self.topic, "0" * 40):
            with self.subTest(value=value):
                self.assertNotEqual(self.select(value).returncode, 0)
        self.workflow.write_text("new workflow")
        head = self.commit()
        self.assertNotEqual(self.select(self.pin).returncode, 0)
        self.assertEqual(self.git("rev-parse", "HEAD"), head)
