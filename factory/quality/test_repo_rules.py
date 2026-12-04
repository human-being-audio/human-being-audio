import unittest

import repo_rules

MUST_FAIL = {
    repo_rules.history_number: [
        "Six unified modulators (PR #135 musical time)", "(PR #28, 5833dfc)", "HBA-17: rules",
        "fixed in audit item 4", "Audit 93 moved this", "see (#170)", "from pull request #146"],
    repo_rules.sync_promise: [
        "Keep in step with FORMATTED in factory/quality/native.py.",
        "Trees the format job checks (keep in step with its git-clang-format pathspec in native.yml).",
        "Kept in sync with web/lib/catalog.mjs."],
    repo_rules.work_marker: ["TODO: remove", "FIXME later", "XXX", "HACK around JUCE"],
}
MUST_PASS = {
    repo_rules.history_number: [
        "at commit 722d960", "MIDI note 36 (A Main)", "a pre-PR check", "step #3 of the pattern"],
    repo_rules.sync_promise: [
        "moves a procedure's settings in step with the host's timeline",
        "Keep the single-slot active/corner fields and slot 0 in sync so both kinds of caller see the same imprint",
        "keeps linked instances in step.",
        "Sync mode keeps the LFO in sync with the host's tempo.",
        "Keep the phase in step with the transport."],
    repo_rules.work_marker: ["a hacky workaround", "todo list", "the XXL preset"],
}

C_SOURCE = r"""auto u = "http://x // y"; // real PR #1
auto r = R"(// raw HBA-2)"; auto c = '/'; int k = 1'000'000; // TODO tail
/* block
   audit 93 here */
char q = '\''; // after escaped char
"""


class PrecisionTests(unittest.TestCase):
    def test_matchers_flag_every_must_fail_line(self):
        for matcher, lines in MUST_FAIL.items():
            for line in lines:
                with self.subTest(matcher=matcher.__name__, line=line):
                    self.assertTrue(matcher(line))

    def test_matchers_pass_every_must_pass_line(self):
        for matcher, lines in MUST_PASS.items():
            for line in lines:
                with self.subTest(matcher=matcher.__name__, line=line):
                    self.assertFalse(matcher(line))

    def test_c_comments_skip_literals(self):
        self.assertEqual(
            repo_rules.c_comments(C_SOURCE),
            [(1, " real PR #1"), (2, " TODO tail"), (3, " block"), (4, "   audit 93 here "),
             (5, " after escaped char")])

    def test_python_comments_use_the_tokenizer(self):
        self.assertEqual(repo_rules.python_comments("x = '# not'  # real HBA-1\n"), [(1, " real HBA-1")])

    def test_hash_comments_ignore_non_comment_hashes(self):
        text = '#!/usr/bin/env bash\necho ${#arr[@]} $# "a # b" https://x#y\nfoo  # real TODO\n'
        self.assertEqual(repo_rules.hash_comments(text), [(3, " real TODO")])

    def test_comment_scanner_dispatches_by_path(self):
        expected = {
            repo_rules.c_comments: ["a/b.h", "a/b.hpp", "a/b.c", "a/b.cpp", "a/b.mm"],
            repo_rules.python_comments: ["a/b.py"],
            repo_rules.hash_comments: [
                "cmake/X.cmake", "products/p/CMakeLists.txt", ".github/workflows/native.yml", "a/b.yaml",
                "a/b.sh", "a/b.ps1", "products/lineage/tests/ui/scripts/motion.txt"],
            None: ["products/p/notes.txt", "a/b.md", "a/b.json"],
        }
        for scanner, paths in expected.items():
            for path in paths:
                with self.subTest(path=path):
                    self.assertIs(repo_rules.comment_scanner(path), scanner)


if __name__ == "__main__":
    unittest.main()
