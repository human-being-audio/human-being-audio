import functools
import tempfile
import unittest
from pathlib import Path

import repo_rules

MUST_FAIL = {
    repo_rules.history_number: [
        "Six unified modulators (PR #135 musical time)", "(PR #28, 5833dfc)", "HBA-17: rules",
        "fixed in audit item 4", "Audit 93 moved this", "see (#170)", "from pull request #146",
        "Tempo-synced rates (#135: musical time)"],
    repo_rules.sync_promise: [
        "Keep in step with FORMATTED in factory/quality/native.py.",
        "Trees the format job checks (keep in step with its git-clang-format pathspec in native.yml).",
        "Kept in sync with web/lib/catalog.mjs.",
        "Keep in sync with modules/dsp/adaa.h", "Keep in step with cmake/StudioHelpers.cmake"],
    repo_rules.work_marker: ["TODO: remove", "FIXME later", "XXX", "HACK around JUCE"],
}
MUST_PASS = {
    repo_rules.history_number: [
        "at commit 722d960", "MIDI note 36 (A Main)", "a pre-PR check", "step #3 of the pattern",
        "Lydian (#11) colour", "Cmaj7(#11) voicing", "renders the macro audit 0.5 and 1.0 travel"],
    repo_rules.sync_promise: [
        "moves a procedure's settings in step with the host's timeline",
        "Keep the single-slot active/corner fields and slot 0 in sync so both kinds of caller see the same imprint",
        "keeps linked instances in step.",
        "Sync mode keeps the LFO in sync with the host's tempo.",
        "Keep the phase in step with the transport.",
        "Keeps the gate in step with the 1/16 grid.",
        "Keeps the menu in step with the A/B slot",
        "keep the LFO phase in sync with the host's bars/beats position"],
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

    def test_cmake_comments_skip_multiline_strings(self):
        text = ('check_cxx_source_compiles("\n  #error TODO\n  int \\"x\\" = 1; # inner\n" OK)\n'
                'set(A \'it\')  # real HBA-3\n')
        self.assertEqual(repo_rules.cmake_comments(text), [(5, " real HBA-3")])
        self.assertEqual(repo_rules.hash_comments(text)[0], (2, "error TODO"))

    def test_comment_scanner_dispatches_by_path(self):
        expected = {
            repo_rules.c_comments: ["a/b.h", "a/b.hpp", "a/b.c", "a/b.cpp", "a/b.mm"],
            repo_rules.python_comments: ["a/b.py"],
            repo_rules.cmake_comments: ["cmake/X.cmake", "products/p/CMakeLists.txt"],
            repo_rules.hash_comments: [
                ".github/workflows/native.yml", "a/b.yaml",
                "a/b.sh", "a/b.ps1", "products/lineage/tests/ui/scripts/motion.txt"],
            None: ["products/p/notes.txt", "a/b.md", "a/b.json"],
        }
        for scanner, paths in expected.items():
            for path in paths:
                with self.subTest(path=path):
                    self.assertIs(repo_rules.comment_scanner(path), scanner)

    def test_prose_allowlist(self):
        allowed = [
            "README.md", "products/cutline/README.md", "AGENTS.md", "products/tract-form/CLAUDE.md",
            ".claude/skills/hba-plugin-editor/references/controls.md",
            "products/livecut-redux/docs/releases/1.0.0-beta.1.md", "products/pole-field/docs/releases/2.0.0.md",
            "products/tract-form/press/copy.md", "docs/ci-audit-2026-11-30.md", "TRADEMARKS.md"]
        refused = [
            "products/cutline/docs/plans/x.md", "products/livecut-redux/docs/skin.md",
            "products/livecut-redux/docs/releases/0.5.0-validation.md",
            "products/livecut-redux/docs/releases/0.5.0-memory.md", "docs/superpowers/specs/x.md",
            "modules/dsp/NOTES.md"]
        for path in allowed:
            with self.subTest(allowed=path):
                self.assertTrue(repo_rules.prose_allowed(path))
        for path in refused:
            with self.subTest(refused=path):
                self.assertFalse(repo_rules.prose_allowed(path))

    def test_cited_paths(self):
        text = ("see `modules/dsp` `cmake --preset dev` `products/<product>/x` `~/.cache/x/gen_sets.py` "
                "`adaa.h` `hba::kit`\n`products/*/presets` `factory/quality/`")
        expected = [(1, "modules/dsp"), (1, "adaa.h"), (2, "factory/quality/")]
        self.assertEqual(repo_rules.cited_paths(text, bare_names=True), expected)
        self.assertEqual(repo_rules.cited_paths(text, bare_names=False),
                         [hit for hit in expected if hit[1] != "adaa.h"])

    def test_citation_resolves(self):
        files = {"modules/dsp/include/hba/dsp/adaa.h", "products/tract-form/docs/x.md"}
        for token, guide in (("modules/dsp", "AGENTS.md"), ("modules/dsp/", "AGENTS.md"),
                             ("adaa.h", "AGENTS.md"), ("docs/x.md", "products/tract-form/AGENTS.md")):
            with self.subTest(resolves=token):
                self.assertTrue(repo_rules.citation_resolves(token, guide, files))
        for token, guide in (("modules/gone.h", "AGENTS.md"), ("missing.h", "AGENTS.md"),
                             ("docs/x.md", "AGENTS.md")):
            with self.subTest(dangling=token):
                self.assertFalse(repo_rules.citation_resolves(token, guide, files))

    def test_citations_resolve_against_vendored_files_too(self):
        files = ["AGENTS.md", "modules/dsp/third_party/hiir/x.h"]
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / "AGENTS.md").write_text("`modules/dsp/third_party/hiir`\n")
            self.assertEqual(repo_rules.dangling_citations(files, Path(tmp)), [])

    def test_tracked_files_can_include_vendored_paths(self):
        self.assertFalse([f for f in repo_rules.tracked_files() if "third_party" in f.split("/")])
        self.assertTrue([f for f in repo_rules.tracked_files(vendored=True) if "third_party" in f.split("/")])

    def test_agent_guides(self):
        files = ["AGENTS.md", "README.md", "web/AGENTS.md", "web/CLAUDE.md", "products/tract-form/AGENTS.md", "products/tract-form/CLAUDE.md",
                 ".claude/skills/a/SKILL.md", ".claude/skills/a/run.py"]
        self.assertEqual(repo_rules.agent_guides(files),
                         ["AGENTS.md", "products/tract-form/AGENTS.md", "products/tract-form/CLAUDE.md",
                          ".claude/skills/a/SKILL.md"])


MISFIRE = (" If the comment is correct, the rule misfired: fix its matcher in factory/quality/repo_rules.py "
           "and add the line to MUST_PASS in factory/quality/test_repo_rules.py.")


@functools.cache
def _tree_comments() -> list[tuple[str, int, str]]:
    return repo_rules.scan_comments(repo_rules.tracked_files())


def offenders(matcher) -> list[str]:
    return [f"{path}:{line}: {text.strip()}" for path, line, text in _tree_comments() if matcher(text)]


class TreeTests(unittest.TestCase):
    def test_scan_skips_missing_and_out_of_scope_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for name, text in (("products/a/ok.cpp", "// HBA-1\n"), ("web/x.cpp", "// HBA-2\n")):
                (root / name).parent.mkdir(parents=True, exist_ok=True)
                (root / name).write_text(text)
            found = repo_rules.scan_comments(["products/a/ok.cpp", "products/a/missing.cpp", "web/x.cpp"], root)
        self.assertEqual(found, [("products/a/ok.cpp", 1, " HBA-1")])

    def test_scan_reads_invalid_utf8(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "products/a").mkdir(parents=True)
            (root / "products/a/bad.cpp").write_bytes(b"\xff\xfe // TODO\n")
            found = repo_rules.scan_comments(["products/a/bad.cpp"], root)
        self.assertEqual(found, [("products/a/bad.cpp", 1, " TODO")])

    def test_scan_names_the_path_when_a_file_cannot_be_read(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "products/a").mkdir(parents=True)
            (root / "products/a/broken.py").write_text("x = (\n")
            with self.assertRaisesRegex(ValueError, "products/a/broken.py: cannot read comments"):
                repo_rules.scan_comments(["products/a/broken.py"], root)

    def test_comments_carry_no_pr_ticket_or_audit_numbers(self):
        hits = offenders(repo_rules.history_number)
        if hits:
            self.fail("Comments don't carry PR, ticket or audit numbers; git history has them. "
                      "Say why the code is this way, or delete the comment." + MISFIRE + "\n" + "\n".join(hits))

    def test_comments_leave_no_work_markers(self):
        hits = offenders(repo_rules.work_marker)
        if hits:
            self.fail("Open an HBA ticket instead of leaving TODO, FIXME, XXX or HACK in a comment."
                      + MISFIRE + "\n" + "\n".join(hits))

    def test_comments_promise_no_sync(self):
        hits = offenders(repo_rules.sync_promise)
        if hits:
            self.fail("A comment promising two files stay in step is not a check. "
                      "Write a test that compares them, then delete the comment." + MISFIRE + "\n" + "\n".join(hits))

    def test_prose_files_live_where_shipped_or_agent_facing(self):
        hits = [f for f in repo_rules.tracked_files()
                if f.endswith(".md") and not f.startswith("web/")
                and not repo_rules.prose_allowed(f)]
        if hits:
            self.fail("Plans, specs, audits and design notes go on the HBA ticket and in the PR description, "
                      "not in the repo. If the file ships or agents read it, add its pattern to _PROSE_ALLOWED "
                      "in factory/quality/repo_rules.py:\n" + "\n".join(hits))

    def test_agent_guides_cite_paths_that_exist(self):
        hits = repo_rules.dangling_citations(repo_rules.tracked_files(vendored=True))
        if hits:
            self.fail("Agent guides cite paths that aren't tracked; fix or remove the reference (git add a new "
                      "file, drop :line suffixes and #anchors, write <windows.h> for a header outside the repo):\n"
                      + "\n".join(hits))

    def test_dangling_citations_read_invalid_utf8(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / "AGENTS.md").write_bytes(b"\xff `factory/nope.py`\n")
            self.assertEqual(repo_rules.dangling_citations(["AGENTS.md"], Path(tmp)), ["AGENTS.md:1: factory/nope.py"])

    def test_dangling_citations_skip_a_guide_missing_from_the_checkout(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "AGENTS.md").write_text("ok\n`factory/nope.py`\n")
            found = repo_rules.dangling_citations(["AGENTS.md", "web/AGENTS.md"], root)
        self.assertEqual(found, ["AGENTS.md:2: factory/nope.py"])


class ManualTests(unittest.TestCase):
    def test_every_product_checks_the_parameter_reference_its_manual_lists(self):
        hits = repo_rules.parameter_reference_gaps(repo_rules.studio_products(), set(repo_rules.tracked_files()))
        if hits:
            self.fail("Every product's web manual lists products/<slug>/docs/parameters.json, generated from its "
                      "parameter table by a core test like products/tract-form/tests/core/"
                      "ParameterReferenceTests.cpp. Add the test, then write the file with "
                      "`python3 factory/manuals/parameters.py <slug>` and git add it:\n" + "\n".join(hits))

    def test_parameter_reference_gaps_name_each_missing_piece(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = {
                "products/a/docs/parameters.json": '{"product": "a", "parameters": [{"id": "x"}]}',
                "products/a/tests/core/Ref.cpp": "hba::core::checkParameterReference(path, json);",
                "products/a/tests/CMakeLists.txt": "add_executable(a_tests core/Ref.cpp)",
                "products/b/docs/parameters.json": '{"product": "a", "parameters": []}',
                "products/b/tests/core/Ref.cpp": "hba::core::checkParameterReference(path, json);",
                "products/b/tests/CMakeLists.txt": "add_executable(b_tests core/Other.cpp)",
                "products/c/tests/CMakeLists.txt": "",
            }
            for name, text in files.items():
                (root / name).parent.mkdir(parents=True, exist_ok=True)
                (root / name).write_text(text)
            gaps = repo_rules.parameter_reference_gaps(["a", "b", "c"], set(files), root)
        self.assertEqual(gaps, [
            "b: products/b/docs/parameters.json names another product or lists no parameters",
            "b: no CMakeLists.txt builds products/b/tests/core/Ref.cpp",
            "c: no products/c/docs/parameters.json",
            "c: no test under products/c/tests compares products/c/docs/parameters.json with the table",
        ])


PIN = "a" * 64
PREDECLARED = 'FetchContent_Declare(glslang SOURCE_DIR "${glslang_source_SOURCE_DIR}" EXCLUDE_FROM_ALL)\n'
DOWNLOAD = """CPMAddPackage(
    NAME glslang_source
    URL "https://github.com/KhronosGroup/glslang/archive/refs/tags/v1.tar.gz"
    URL_HASH SHA256=00
    DOWNLOAD_ONLY YES
)
"""
VISAGE = f"""set(visage_sha256 {PIN})
CPMAddPackage(
    NAME visage
    URL "https://github.com/VitalAudio/visage/archive/refs/tags/v1.0.0.tar.gz"
    URL_HASH SHA256=${{visage_sha256}}
)
"""


class DependencyTests(unittest.TestCase):
    def test_visage_clones_nothing_from_git(self):
        hits = repo_rules.visage_clones((repo_rules.ROOT / repo_rules.STUDIO_DEPENDENCIES).read_text())
        if hits:
            self.fail("Visage clones these with git at every configure, and one failed clone fails the CI job. In "
                      "hba_add_visage (cmake/StudioDependencies.cmake), download each tag or commit with "
                      "CPMAddPackage(NAME <name>_source URL <tarball> URL_HASH SHA256=<digest> DOWNLOAD_ONLY YES), "
                      "then FetchContent_Declare(<name> SOURCE_DIR \"${<name>_source_SOURCE_DIR}\" EXCLUDE_FROM_ALL), "
                      "both before CPMAddPackage(NAME visage). After a Visage update, list every FetchContent_Declare "
                      "with GIT_REPOSITORY in its sources and record them under its new digest in VISAGE_GIT_FETCHES "
                      "(factory/quality/repo_rules.py):\n" + "\n".join(hits))

    def test_visage_clones_names_each_dependency_left_to_git(self):
        fetches = {PIN: {"glslang": "v1"}}
        self.assertEqual(repo_rules.visage_clones(DOWNLOAD + PREDECLARED + VISAGE, fetches), [])
        cases = {
            "no declaration": DOWNLOAD + VISAGE,
            "declared after Visage": DOWNLOAD + VISAGE + PREDECLARED,
            "declared before its download": PREDECLARED + DOWNLOAD + VISAGE,
            "another tag": DOWNLOAD.replace("v1.tar.gz", "v2.tar.gz") + PREDECLARED + VISAGE,
            "a full fetch": DOWNLOAD.replace("    DOWNLOAD_ONLY YES\n", "") + PREDECLARED + VISAGE,
            "no digest": DOWNLOAD.replace("SHA256=00", "MD5=00") + PREDECLARED + VISAGE,
            "another Visage": DOWNLOAD + PREDECLARED + VISAGE.replace(PIN, "b" * 64),
        }
        for case, text in cases.items():
            with self.subTest(case):
                self.assertEqual(len(repo_rules.visage_clones(text, fetches)), 1)


if __name__ == "__main__":
    unittest.main()
