import functools
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
import unittest.mock
from pathlib import Path

import feature_probes

import repo_rules

# Every job of every CI run waits for these tests, and so does every commit: no one test may use this much processor
# time, its git processes' included. The slowest is about 2 seconds. A clock on the wall would fail a cheap test on a
# machine that is building other things.
RULE_SECONDS = 10.0
_run = unittest.TestCase.run


def _processor_seconds() -> float:
    return sum(os.times()[:4])


def _timed_run(self, result=None):
    began = _processor_seconds()
    outcome = _run(self, result)
    took = _processor_seconds() - began
    if result is not None and took > RULE_SECONDS:
        try:
            raise self.failureException(
                f"{self.id()} took {took:.1f} s of processor time; a test of factory/quality has "
                f"{RULE_SECONDS:.0f} s. Every CI job "
                "waits for these tests. Make the check cheaper: read each file once, search each file once for "
                "everything the rule looks for, and go line by line only where that finds something."
            )
        except self.failureException:
            result.addFailure(self, sys.exc_info())
    return outcome


# Discovery imports every test module before it runs a test, so this times the other modules' tests too.
unittest.TestCase.run = _timed_run

MUST_FAIL = {
    repo_rules.history_number: [
        "Six unified modulators (PR #135 musical time)",
        "(PR #28, 5833dfc)",
        "HBA-17: rules",
        "fixed in audit item 4",
        "Audit 93 moved this",
        "see (#170)",
        "from pull request #146",
        "Tempo-synced rates (#135: musical time)",
    ],
    repo_rules.sync_promise: [
        "Keep in step with FORMATTED in factory/quality/native.py.",
        "Trees the format job checks (keep in step with its git-clang-format pathspec in native.yml).",
        "Kept in sync with web/lib/catalog.mjs.",
        "Keep in sync with modules/dsp/adaa.h",
        "Keep in step with cmake/StudioHelpers.cmake",
    ],
    repo_rules.work_marker: ["TODO: remove", "FIXME later", "XXX", "HACK around JUCE"],
}
MUST_PASS = {
    repo_rules.history_number: [
        "at commit 722d960",
        "MIDI note 36 (A Main)",
        "a pre-PR check",
        "step #3 of the pattern",
        "Lydian (#11) colour",
        "Cmaj7(#11) voicing",
        "renders the macro audit 0.5 and 1.0 travel",
    ],
    repo_rules.sync_promise: [
        "moves a procedure's settings in step with the host's timeline",
        "Keep the single-slot active/corner fields and slot 0 in sync so both kinds of caller see the same imprint",
        "keeps linked instances in step.",
        "Sync mode keeps the LFO in sync with the host's tempo.",
        "Keep the phase in step with the transport.",
        "Keeps the gate in step with the 1/16 grid.",
        "Keeps the menu in step with the A/B slot",
        "keep the LFO phase in sync with the host's bars/beats position",
    ],
    repo_rules.work_marker: ["a hacky workaround", "todo list", "the XXL preset"],
}

C_SOURCE = r"""auto u = "http://x // y"; // real PR #1
auto r = R"(// raw HBA-2)"; auto c = '/'; int k = 1'000'000; // TODO tail
/* block
   audit 93 here */
char q = '\''; // after escaped char
"""


class RuleTimeTests(unittest.TestCase):
    def test_a_test_over_its_time_fails_and_says_what_to_do(self):
        class Scan(unittest.TestCase):
            def test_tree(self):
                until = time.process_time() + 0.1
                while time.process_time() < until:
                    pass

            def test_waiting_for_a_busy_machine(self):
                time.sleep(0.1)

        slow, waiting = unittest.TestResult(), unittest.TestResult()
        with unittest.mock.patch.dict(globals(), {"RULE_SECONDS": 0.05}):
            Scan("test_tree").run(slow)
            Scan("test_waiting_for_a_busy_machine").run(waiting)
        self.assertEqual(waiting.failures, [])
        self.assertEqual(len(slow.failures), 1)
        self.assertIn("test_tree took", slow.failures[0][1])
        self.assertIn("search each file once", slow.failures[0][1])
        quick = unittest.TestResult()
        Scan("test_tree").run(quick)
        self.assertEqual((quick.testsRun, quick.failures, quick.errors), (1, [], []))


class ReadTests(unittest.TestCase):
    def test_the_checkout_is_read_once_and_a_tests_own_tree_every_time(self):
        rules = Path(repo_rules.__file__)
        repo_rules.read(rules)
        with unittest.mock.patch.object(Path, "read_text", side_effect=AssertionError("read again")):
            self.assertIn("def read(", repo_rules.read(rules))
        with tempfile.TemporaryDirectory() as tmp:
            note = Path(tmp) / "note.txt"
            for text in ("one", "two"):
                note.write_text(text, encoding="utf-8")
                self.assertEqual(repo_rules.read(note), text)

    def test_a_rule_cannot_change_the_listing_the_next_rule_reads(self):
        repo_rules.tracked_files().clear()
        self.assertIn("AGENTS.md", repo_rules.tracked_files())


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
            [
                (1, " real PR #1"),
                (2, " TODO tail"),
                (3, " block"),
                (4, "   audit 93 here "),
                (5, " after escaped char"),
            ],
        )

    def test_python_comments_use_the_tokenizer(self):
        self.assertEqual(repo_rules.python_comments("x = '# not'  # real HBA-1\n"), [(1, " real HBA-1")])

    def test_hash_comments_ignore_non_comment_hashes(self):
        text = '#!/usr/bin/env bash\necho ${#arr[@]} $# "a # b" https://x#y\nfoo  # real TODO\n'
        self.assertEqual(repo_rules.hash_comments(text), [(3, " real TODO")])

    def test_cmake_comments_skip_multiline_strings(self):
        text = (
            'check_cxx_source_compiles("\n  #error TODO\n  int \\"x\\" = 1; # inner\n" OK)\n'
            "set(A 'it')  # real HBA-3\n"
        )
        self.assertEqual(repo_rules.cmake_comments(text), [(5, " real HBA-3")])
        self.assertEqual(repo_rules.hash_comments(text)[0], (2, "error TODO"))

    def test_comment_scanner_dispatches_by_path(self):
        expected = {
            repo_rules.c_comments: ["a/b.h", "a/b.hpp", "a/b.c", "a/b.cpp", "a/b.mm"],
            repo_rules.python_comments: ["a/b.py"],
            repo_rules.cmake_comments: ["cmake/X.cmake", "products/p/CMakeLists.txt"],
            repo_rules.hash_comments: [
                ".github/workflows/native.yml",
                "a/b.yaml",
                "a/b.sh",
                "a/b.ps1",
                "products/subprint/tests/ui/scripts/motion.txt",
            ],
            None: ["products/p/notes.txt", "a/b.md", "a/b.json"],
        }
        for scanner, paths in expected.items():
            for path in paths:
                with self.subTest(path=path):
                    self.assertIs(repo_rules.comment_scanner(path), scanner)

    def test_prose_allowlist(self):
        allowed = [
            "README.md",
            "products/cutline/README.md",
            "AGENTS.md",
            "products/tract-form/CLAUDE.md",
            ".claude/skills/hba-plugin-editor/references/controls.md",
            "products/livecut-redux/docs/releases/1.0.0-beta.1.md",
            "products/pole-field/docs/releases/2.0.0.md",
            "products/tract-form/press/copy.md",
            "docs/ci-audit-2026-11-30.md",
            "TRADEMARKS.md",
        ]
        refused = [
            "products/cutline/docs/plans/x.md",
            "products/livecut-redux/docs/skin.md",
            "products/livecut-redux/docs/releases/0.5.0-validation.md",
            "products/livecut-redux/docs/releases/0.5.0-memory.md",
            "docs/superpowers/specs/x.md",
            "modules/dsp/NOTES.md",
        ]
        for path in allowed:
            with self.subTest(allowed=path):
                self.assertTrue(repo_rules.prose_allowed(path))
        for path in refused:
            with self.subTest(refused=path):
                self.assertFalse(repo_rules.prose_allowed(path))

    def test_cited_paths(self):
        text = (
            "see `modules/dsp` `cmake --preset dev` `products/<product>/x` `~/.cache/x/gen_sets.py` "
            "`adaa.h` `hba::kit`\n`products/*/presets` `factory/quality/`"
        )
        expected = [(1, "modules/dsp"), (1, "adaa.h"), (2, "factory/quality/")]
        self.assertEqual(repo_rules.cited_paths(text, bare_names=True), expected)
        self.assertEqual(
            repo_rules.cited_paths(text, bare_names=False), [hit for hit in expected if hit[1] != "adaa.h"]
        )

    def test_citation_resolves(self):
        files = {"modules/dsp/include/hba/dsp/adaa.h", "products/tract-form/docs/x.md"}
        for token, guide in (
            ("modules/dsp", "AGENTS.md"),
            ("modules/dsp/", "AGENTS.md"),
            ("adaa.h", "AGENTS.md"),
            ("docs/x.md", "products/tract-form/AGENTS.md"),
        ):
            with self.subTest(resolves=token):
                self.assertTrue(repo_rules.citation_resolves(token, guide, files))
        for token, guide in (("modules/gone.h", "AGENTS.md"), ("missing.h", "AGENTS.md"), ("docs/x.md", "AGENTS.md")):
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
        files = [
            "AGENTS.md",
            "README.md",
            "web/AGENTS.md",
            "web/CLAUDE.md",
            "products/tract-form/AGENTS.md",
            "products/tract-form/CLAUDE.md",
            ".claude/skills/a/SKILL.md",
            ".claude/skills/a/run.py",
        ]
        self.assertEqual(
            repo_rules.agent_guides(files),
            [
                "AGENTS.md",
                "products/tract-form/AGENTS.md",
                "products/tract-form/CLAUDE.md",
                ".claude/skills/a/SKILL.md",
            ],
        )


MISFIRE = (
    " If the comment is correct, the rule misfired: fix its matcher in factory/quality/repo_rules.py "
    "and add the line to MUST_PASS in factory/quality/test_repo_rules.py."
)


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
            self.fail(
                "Comments don't carry PR, ticket or audit numbers; git history has them. "
                "Say why the code is this way, or delete the comment." + MISFIRE + "\n" + "\n".join(hits)
            )

    def test_comments_leave_no_work_markers(self):
        hits = offenders(repo_rules.work_marker)
        if hits:
            self.fail(
                "Open an HBA ticket instead of leaving TODO, FIXME, XXX or HACK in a comment."
                + MISFIRE
                + "\n"
                + "\n".join(hits)
            )

    def test_comments_promise_no_sync(self):
        hits = offenders(repo_rules.sync_promise)
        if hits:
            self.fail(
                "A comment promising two files stay in step is not a check. "
                "Write a test that compares them, then delete the comment." + MISFIRE + "\n" + "\n".join(hits)
            )

    def test_prose_files_live_where_shipped_or_agent_facing(self):
        hits = [
            f
            for f in repo_rules.tracked_files()
            if f.endswith(".md") and not f.startswith("web/") and not repo_rules.prose_allowed(f)
        ]
        if hits:
            self.fail(
                "Plans, specs, audits and design notes go on the HBA ticket and in the PR description, "
                "not in the repo. If the file ships or agents read it, add its pattern to _PROSE_ALLOWED "
                "in factory/quality/repo_rules.py:\n" + "\n".join(hits)
            )

    def test_no_file_is_named_like_a_command_line_option(self):
        named = [path for path in repo_rules.tracked_files(vendored=True) if Path(path).name.startswith("-")]
        self.assertEqual(
            named,
            [],
            "a tool wrote its output under an option's name (`<ns>-ui-snapshot --help` once drew a picture called --help): "
            "`git rm -- <path>`, and make the tool refuse an option it does not know",
        )

    def test_agent_guides_cite_paths_that_exist(self):
        hits = repo_rules.dangling_citations(repo_rules.tracked_files(vendored=True))
        if hits:
            self.fail(
                "Agent guides cite paths that aren't tracked; fix or remove the reference (git add a new "
                "file, drop :line suffixes and #anchors, write <windows.h> for a header outside the repo):\n"
                + "\n".join(hits)
            )

    def test_links_in_the_repos_markdown_lead_somewhere(self):
        hits = repo_rules.dangling_links(repo_rules.tracked_files(vendored=True))
        if hits:
            self.fail(
                "These links lead to nothing in the repo. Point each at the file's new path; for one that is gone, link "
                "to it on GitHub at a commit that has it (https://github.com/human-being-audio/human-being-audio/blob/"
                "<sha>/<path>), as a dated study or audit should for any file it measured:\n" + "\n".join(hits)
            )

    def test_dangling_links(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "docs" / "a b").mkdir(parents=True)
            (root / "docs" / "guide.md").write_text(
                "[here](../factory/x.py#L3) [folder](a%20b/) [gone](old.md#part) and [spaced](<a b/c.md>)\n"
                "[web](https://example.com/old.md) [mail](mailto:a@b.c) [top](#part) [route](/plugins) `[code](no.md)`\n"
                "```\n[fenced](no.md)\n```\n"
                '![shot](shot.png "A title") [ref][r]\n\n[r]: ./nope/\n'
                '<a href="https://example.com"><img src="gone.webp" width="9"></a> <a href="../factory/x.py">x</a>\n',
                encoding="utf-8",
            )
            files = ["docs/guide.md", "docs/a b/c.md", "factory/x.py"]
            self.assertEqual(
                repo_rules.dangling_links(files, root),
                [
                    "docs/guide.md:1: old.md#part",
                    "docs/guide.md:6: shot.png",
                    "docs/guide.md:8: ./nope/",
                    "docs/guide.md:9: gone.webp",
                ],
            )

    def test_agents_guide_links_to_the_studio_principles(self):
        guide = repo_rules.read(repo_rules.ROOT / repo_rules.AGENTS_GUIDE)
        links = {target.partition("#")[0] for target in re.findall(r"\]\(([^)\n]+)\)", guide)}
        for subject in ("PRODUCT", "DESIGN", "SECURITY", "ENGINEERING"):
            path = f"docs/{subject}.md"
            with self.subTest(path=path):
                self.assertIn(path, links, f"Link {path} from AGENTS.md and say when to read it.")
                self.assertTrue((repo_rules.ROOT / path).is_file(), f"Restore the studio principles in {path}.")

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
        hits = repo_rules.parameter_reference_gaps(repo_rules.preset_products(), set(repo_rules.tracked_files()))
        if hits:
            self.fail(
                "Every product's web manual lists products/<slug>/docs/parameters.json, generated from its "
                "parameter table by a core test like products/tract-form/tests/core/"
                "ParameterReferenceTests.cpp. Add the test, then write the file with "
                "`python3 factory/manuals/parameters.py <slug>` and git add it:\n" + "\n".join(hits)
            )

    def test_parameter_reference_gaps_name_each_missing_piece(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = {
                "products/a/docs/parameters.json": '{"product": "a", "parameters": [{"id": "x"}]}',
                "products/a/tests/core/Ref.cpp": "hba::core::test::checkParameterReference(path, json);",
                "products/a/tests/CMakeLists.txt": "add_executable(a_tests core/Ref.cpp)",
                "products/b/docs/parameters.json": '{"product": "a", "parameters": []}',
                "products/b/tests/core/Ref.cpp": "hba::core::test::checkParameterReference(path, json);",
                "products/b/tests/CMakeLists.txt": "add_executable(b_tests core/Other.cpp)",
                "products/c/tests/CMakeLists.txt": "",
                "products/d/docs/parameters.json": '{"product": "d", "parameters": [{"id": "x"}]}',
                "products/d/tests/core/Ref.cpp": "HBA_PARAMETER_REFERENCE_TESTS(kTable)\n",
                "products/d/tests/CMakeLists.txt": "add_executable(d_tests core/Ref.cpp)",
                "products/e/docs/parameters.json": '{"product": "e", "parameters": [{"id": "x"}]}',
                "products/e/tests/core/Ref.cpp": "// HBA_PARAMETER_REFERENCE_TESTS(kTable)\n",
                "products/e/tests/CMakeLists.txt": "add_executable(e_tests core/Ref.cpp)",
            }
            for name, text in files.items():
                (root / name).parent.mkdir(parents=True, exist_ok=True)
                (root / name).write_text(text)
            gaps = repo_rules.parameter_reference_gaps(["a", "b", "c", "d", "e"], set(files), root)
        self.assertEqual(
            gaps,
            [
                "b: products/b/docs/parameters.json names another product or lists no parameters",
                "b: no CMakeLists.txt builds products/b/tests/core/Ref.cpp",
                "c: no products/c/docs/parameters.json",
                "c: no test under products/c/tests compares products/c/docs/parameters.json with the table",
                "e: no test under products/e/tests compares products/e/docs/parameters.json with the table",
            ],
        )

    def test_described_products_keep_a_sentence_for_every_parameter(self):
        gaps = repo_rules.description_gaps(
            repo_rules.preset_products(), repo_rules.DESCRIBED_PRODUCTS, repo_rules.DESCRIPTIONS_TO_DO
        )
        if gaps:
            self.fail(
                "Every product is on DESCRIBED_PRODUCTS or DESCRIPTIONS_TO_DO (factory/quality/repo_rules.py). "
                "Each parameter of a described product has one sentence in the product's core param_help.h "
                "(like products/diptych/core/include/dp/param_help.h): what the control does to the sound, "
                f"checked against the DSP, at most {repo_rules.DESCRIPTION_MAX_CHARS} characters, not opening "
                "with its name. Write it, then regenerate the reference with "
                "`python3 factory/manuals/parameters.py <slug>`. Do not move a product to the described list "
                "with vague sentences:\n" + "\n".join(gaps)
            )

    def test_description_gaps_name_each_problem(self):
        def reference(*parameters):
            return json.dumps({"product": "x", "parameters": list(parameters)})

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = {
                "a": reference({"id": "gain", "name": "Gain", "description": "Sets the level."}, {"id": "mix"}),
                "b": reference({"id": "mix", "name": "Mix", "description": "Blends dry and wet."}),
                "c": reference(
                    {"id": "drive", "name": "Drive", "description": "Drive pushes it. Then more"},
                    {"id": "tone", "name": "Tone", "description": "Tilts it." + " so" * 40 + "."},
                ),
            }
            for slug, text in files.items():
                path = root / f"products/{slug}/docs/parameters.json"
                path.parent.mkdir(parents=True)
                path.write_text(text)
            gaps = repo_rules.description_gaps(["a", "b", "c", "d"], ["a", "d", "gone"], ["b", "c", "d"], root)
            unlisted = repo_rules.description_gaps(["a", "e"], ["a"], [], root)
        self.assertEqual(
            gaps,
            [
                "gone: listed in DESCRIBED_PRODUCTS but not a product",
                "a: no sentence for mix",
                "b: every parameter has its sentence; move it to DESCRIBED_PRODUCTS",
                "c: every parameter has its sentence; move it to DESCRIBED_PRODUCTS",
                "c: drive's sentence is not one sentence ending in a full stop",
                "c: drive's sentence begins with its name",
                "c: tone's sentence is not one sentence ending in a full stop",
                "c: tone's sentence is 130 characters, over 120",
                "d: on both DESCRIBED_PRODUCTS and DESCRIPTIONS_TO_DO",
                "d: no sentence for any parameter",
            ],
        )
        self.assertEqual(
            unlisted,
            [
                "a: no sentence for mix",
                (
                    "e: on neither list; describe every parameter and add it to DESCRIBED_PRODUCTS, or add it to "
                    "DESCRIPTIONS_TO_DO"
                ),
            ],
        )


class CatalogueNameTests(unittest.TestCase):
    def test_trademarks_claim_every_product_name(self):
        gaps = repo_rules.trademark_gaps()
        if gaps:
            self.fail(
                f"{repo_rules.TRADEMARKS} claims each product's name as a mark, so every product in "
                "studio.json, and every retired one in its archive with its companion plug-ins, must be named "
                "in its '## The marks' section. Add these names to the list of product names there, in "
                "studio.json's order:\n" + "\n".join(gaps)
            )

    def test_agents_guide_lists_every_product(self):
        gaps = repo_rules.product_list_gaps()
        if gaps:
            self.fail(
                f"{repo_rules.AGENTS_GUIDE}'s `products/` list names every product in studio.json, one "
                'bullet each: "  - `<slug>` — <what it is, from the product\'s README> (JUCE 9 + Visage 1.0)". '
                "Add a bullet for each missing product at the end of the list, and remove any for a product "
                "studio.json no longer has:\n" + "\n".join(gaps)
            )

    def test_product_list_gaps_name_each_product_left_out(self):
        studio = json.dumps({"products": {"ab": {"name": "Ab"}, "cd": {"name": "Cd"}, "ef": {"name": "Ef"}}})
        guide = (
            "# Guide\n- `modules/`: `ab` — not this list\n- `products/`:\n  - `ab` — An instrument\n"
            "  - `gone` — Left the catalogue\n  - `cd`: no dash, not a bullet\n- `factory/`: `ef` — elsewhere\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(root, {"studio.json": studio, repo_rules.AGENTS_GUIDE: guide})
            self.assertEqual(
                repo_rules.product_list_gaps(root), ["missing: cd", "missing: ef", "not in studio.json: gone"]
            )
            (root / repo_rules.AGENTS_GUIDE).write_text(guide.replace("`products/`", "`items/`"), encoding="utf-8")
            self.assertEqual(repo_rules.product_list_gaps(root), ["AGENTS.md: no '- `products/`:' list"])

    def test_the_guides_say_what_the_catalogue_says(self):
        gaps = repo_rules.catalogue_fact_gaps()
        if gaps:
            self.fail(
                f"{repo_rules.README} and {repo_rules.AGENTS_GUIDE} say which products are released, free or in "
                "development as studio.json does. Correct each of these:\n" + "\n".join(gaps)
            )

    def test_catalogue_fact_gaps_name_each_statement_studio_json_contradicts(self):
        studio = {
            "products": {
                "ab": {"name": "Ab", "tier": "free"},
                "cd": {"name": "Cd", "tier": "free"},
                "ef": {"name": "Ef", "tier": "paid"},
                "gh": {"name": "Gh", "tier": "free", "stage": "development"},
                "ij": {"name": "Ij", "tier": "free", "stage": "development"},
            }
        }
        readme = (
            "Ab and Cd are free to download.\n\n"
            "The studio makes 3 plugins. [Ab](products/ab), [Cd](products/cd) and [Ef](products/ef).\n"
            "The other 1 aren't on sale yet.\n"
        )
        listing = "export const PAID_PRODUCTS_LISTED: boolean = false;\n"
        guide = (
            "- `products/`:\n  - `ab` — A kick\n  - `cd` — A snare\n  - `ef` — A hat\n"
            "  - `gh` — A clap, in development (JUCE)\n  - `ij` — A tom, in development (JUCE)\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(
                root,
                {
                    "studio.json": json.dumps(studio),
                    repo_rules.README: readme,
                    repo_rules.AGENTS_GUIDE: guide,
                    repo_rules.catalog.LISTING: listing,
                },
            )
            self.assertEqual(repo_rules.catalogue_fact_gaps(root), [])
            (root / repo_rules.catalog.LISTING).write_text(listing.replace("false", "true"), encoding="utf-8")
            self.assertEqual(repo_rules.catalogue_fact_gaps(root), ['README.md: say "The other 1 are on sale"'])
            (root / repo_rules.catalog.LISTING).write_text(listing, encoding="utf-8")
            del studio["products"]["gh"]["stage"]
            studio["products"]["ef"]["stage"] = "development"
            studio["products"]["kl"] = {"name": "Kl", "tier": "paid"}
            (root / "studio.json").write_text(json.dumps(studio), encoding="utf-8")
            self.assertEqual(
                repo_rules.catalogue_fact_gaps(root),
                [
                    'README.md: say "The studio makes 4 plugins."',
                    'README.md: say "Ab, Cd and Gh are free to download"',
                    "README.md: name Gh beside the others, linked to products/gh, and what it does",
                    "README.md: name Kl beside the others, linked to products/kl, and what it does",
                    'AGENTS.md: say "in development" in the bullet of ef',
                    'AGENTS.md: drop "in development" from the bullet of gh',
                ],
            )

    def test_agents_guide_keeps_each_line_short(self):
        long_lines = repo_rules.long_guide_lines()
        if long_lines:
            self.fail(
                f"Each {repo_rules.AGENTS_GUIDE} keeps every line to {repo_rules.GUIDE_LINE_CAP} characters: git "
                "merges line by line, so two pull requests that each add to one long line conflict. Put each "
                "header or helper on its own sub-bullet under its module, as modules/AGENTS.md does, and "
                "break any other long bullet into sub-bullets, one header, helper or rule each:\n"
                + "\n".join(long_lines)
            )

    def test_long_guide_lines_name_each_line_over_the_cap(self):
        cap = repo_rules.GUIDE_LINE_CAP
        guide = "# Guide\n" + "a" * cap + "\n  - `x.h` " + "b" * cap + "\n- ok\n"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(root, {repo_rules.AGENTS_GUIDE: guide, "modules/AGENTS.md": guide})
            said = f":3: {cap + 10} characters: - `x.h` " + "b" * 52
            self.assertEqual(repo_rules.long_guide_lines(root), [f"AGENTS.md{said}", f"modules/AGENTS.md{said}"])

    def test_every_copy_of_the_credo_matches_the_product_principles(self):
        drift = repo_rules.credo_drift()
        if drift:
            self.fail(
                f"Rule Zero's motto is {repo_rules.CREDO_SOURCE}'s: reword it there first, then make each copy "
                "below say the same words:\n" + "\n".join(drift)
            )

    def test_credo_drift_names_each_copy_that_differs(self):
        motto = "**Invent first. Engineer meticulously. Make it worth hearing.**\n"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(
                root,
                {
                    repo_rules.CREDO_SOURCE: motto,
                    repo_rules.AGENTS_GUIDE: motto,
                    "docs/HBA-Product-Brief.md": motto.replace("worth hearing", "musical"),
                    "docs/DESIGN.md": "Rule Zero, reworded.\n",
                },
            )
            self.assertEqual(
                repo_rules.credo_drift(root),
                [
                    "docs/HBA-Product-Brief.md: Invent first. Engineer meticulously. Make it musical.",
                    "docs/DESIGN.md: no motto",
                ],
            )
            (root / repo_rules.CREDO_SOURCE).write_text("No motto here.\n", encoding="utf-8")
            self.assertEqual(
                repo_rules.credo_drift(root),
                [f"{repo_rules.CREDO_SOURCE}: no 'Invent first. Engineer meticulously. ...' motto"],
            )

    def test_catalogue_name_gaps_name_each_product_left_out(self):
        studio = json.dumps(
            {
                "products": {"cd": {"name": "Cd Ef"}, "gh": {"name": "Gh", "tier": "free"}},
                "archive": {
                    "ab": {"name": "Ab", "companions": {"AbLink": {"name": "Ab Link"}, "AbStage": {"name": "Ab Stage"}}}
                },
            }
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(
                root,
                {
                    "studio.json": studio,
                    repo_rules.TRADEMARKS: "# Policy\n\nAb, Cd and Gh.\n\n## The marks\n\nThe names Ab, Ab Link and "
                    "Cd-Ef.\n\n## Other\n\nCd Ef, Ab Stage and Gh.\n",
                },
            )
            self.assertEqual(repo_rules.trademark_gaps(root), ["Cd Ef (cd)", "Gh (gh)", "Ab Stage (ab/AbStage)"])
            (root / repo_rules.TRADEMARKS).write_text("Ab, Cd Ef and Gh.\n", encoding="utf-8")
            self.assertEqual(repo_rules.trademark_gaps(root), ["TRADEMARKS.md: no '## The marks' section"])

    def test_every_products_stage_fits_its_fields(self):
        gaps = repo_rules.stage_gaps()
        if gaps:
            self.fail(
                f"A product's stage in studio.json decides what releases, sells and shows it "
                f"({repo_rules.STAGES_README}):\n" + "\n".join(gaps)
            )

    def test_stage_gaps_name_each_product_whose_fields_dont_fit_its_stage(self):
        studio = {
            "products": {
                "ab": {"name": "Ab", "tier": "paid", "price": 19, "firstEdition": 2027},
                "cd": {"name": "Cd", "tier": "free", "stage": "experiment"},
                "ef": {"name": "Ef", "tier": "paid", "stage": "experiment"},
                "gh": {"name": "Gh", "tier": "paid", "price": 9, "stage": "development"},
                "ij": {"name": "Ij", "tier": "free", "stage": "beta"},
            }
        }
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(root, {"studio.json": json.dumps(studio)})
            self.assertEqual(
                repo_rules.stage_gaps(root),
                [
                    "ef is an experiment, which is always free: set its tier to free",
                    (
                        "gh is in development: remove its price and firstEdition, which only a released product has; set "
                        "them in the pull request that removes its stage"
                    ),
                    "Ij's stage is 'beta': set it to development or experiment, or remove it for a released product",
                ],
            )

    def test_the_archive_keeps_each_retired_product_whole_and_its_identifiers_unused(self):
        gaps = repo_rules.archive_gaps(set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                f"studio.json's archive lists the retired products ({repo_rules.STAGES_README}, \"Retire a "
                'product"):\n' + "\n".join(gaps)
            )

    def test_archive_gaps_name_each_field_leftover_and_reused_identifier(self):
        gone = {
            "name": "Gone",
            "bundle": "com.example.gone",
            "manufacturerCode": "Hbmu",
            "pluginCode": "Gone",
            "license": "AGPL-3.0-or-later",
            "finalRelease": "gone/v1.2.3",
            "retired": "2026-12-10",
            "companions": {"GoneLink": {"name": "Gone Link", "bundle": "com.example.gone.link", "pluginCode": "Gnlk"}},
        }
        studio = {
            "products": {
                "ab": {"name": "gone link", "bundle": "com.example.ab", "pluginCode": "GONE"},
                "cd": {"name": "Cd", "bundle": "COM.EXAMPLE.GONE", "pluginCode": "Gnlk"},
            },
            "archive": {"gone": gone, "old": {"name": "Old", "finalRelease": "old/2.0", "retired": "soon"}},
        }
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(root, {"studio.json": json.dumps(studio), "products/old/CMakeLists.txt": ""})
            self.assertEqual(
                repo_rules.archive_gaps(files, root),
                [
                    (
                        "cd takes the bundle ID com.example.gone, which retired gone used: an identifier is retired for good, "
                        "so hosts never load a new plug-in as the old one; choose another"
                    ),
                    (
                        "ab takes the name Gone Link, which retired gone used: an identifier is retired for good, so hosts "
                        "never load a new plug-in as the old one; choose another"
                    ),
                    (
                        "cd takes the plug-in code Gnlk, which retired gone used: an identifier is retired for good, so hosts "
                        "never load a new plug-in as the old one; choose another"
                    ),
                    (
                        "archive.old has no bundle, manufacturerCode, pluginCode, license: copy each from the product's entry "
                        f"as it last released ({repo_rules.STAGES_README})"
                    ),
                    "archive.old.finalRelease is 'old/2.0': name its last release's tag, old/vX.Y.Z",
                    "archive.old.retired is 'soon': give the date it was retired, YYYY-MM-DD",
                    (
                        "products/old/ is still here, but old is retired: delete it; its final release's tag, old/2.0, keeps "
                        "the code"
                    ),
                ],
            )

    def test_every_product_is_filed_under_its_name(self):
        gaps = repo_rules.slug_gaps()
        if gaps:
            self.fail(
                "A product's slug is its name in lower case with hyphens. Rename the folder, targets and identifiers "
                'with it (factory/release/README.md, "Rename a product\'s slug"):\n' + "\n".join(gaps)
            )

    def test_slug_gaps_name_each_product_filed_under_another_name(self):
        studio = {"products": {"old": {"name": "New Name"}, "ab-3x12": {"name": "AB-3X12"}, "cd": {"name": "Cd"}}}
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(root, {"studio.json": json.dumps(studio)})
            self.assertEqual(repo_rules.slug_gaps(root), ["old is named New Name: its slug is new-name"])

    def test_no_product_takes_an_identifier_a_renamed_one_had(self):
        gaps = repo_rules.former_name_gaps()
        if gaps:
            self.fail(f"{repo_rules.catalog.FORMER_NAMES} keeps what products were called before:\n" + "\n".join(gaps))

    def test_former_name_gaps_name_each_reused_identifier_and_stale_key(self):
        def product(name, bundle, code):
            return {"name": name, "bundle": bundle, "pluginCode": code}

        studio = {
            "products": {
                "new": product("New", "com.example.new", "Neww"),
                "old": product("Older", "com.example.OLD", "Oldd"),
            }
        }
        former = {
            "new": [{"slug": "old", "name": "Old", "bundle": "com.example.old", "pluginCode": "Oldd"}],
            "lost": [{"slug": "older", "name": "Oldest"}],
        }
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(root, {"studio.json": json.dumps(studio), repo_rules.catalog.FORMER_NAMES: json.dumps(former)})
            reused = "which new had before it was renamed: its old releases and sessions still name it; choose another"
            self.assertEqual(
                repo_rules.former_name_gaps(root),
                [
                    f"old takes the slug old, {reused}",
                    f"old takes the bundle ID com.example.old, {reused}",
                    f"old takes the plug-in code Oldd, {reused}",
                    "lost is not in studio.json: key its former names by the slug it has now",
                ],
            )

    def test_a_product_in_development_needs_only_its_code(self):
        # What a release, the store and the site read, a product in development goes without: no price, release
        # note or 1.0 version. The rules on code still hold for it (studio_products).
        studio = {
            "products": {
                "ab": {"name": "Ab", "bundle": "com.example.ab", "pluginCode": "Abab", "tier": "free"},
                "cd": {
                    "name": "Cd",
                    "bundle": "com.example.cd",
                    "pluginCode": "Cdcd",
                    "tier": "paid",
                    "stage": "development",
                },
            }
        }
        tree = {
            "studio.json": json.dumps(studio),
            repo_rules.AGENTS_GUIDE: "- `products/`:\n  - `ab` — An effect\n  - `cd` — An instrument\n",
            repo_rules.TRADEMARKS: "## The marks\n\nAb and Cd.\n",
            "products/cd/CMakeLists.txt": "project(Cd VERSION 0.1.0 LANGUAGES CXX)\n",
            "products/cd/core/include/cd/engine.h": "#pragma once\n",
        }
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(root, tree)
            self.assertEqual(repo_rules.studio_products(root), ["ab", "cd"])
            self.assertEqual(repo_rules.paid_products(root), {})
            for gaps in (
                repo_rules.stage_gaps(root),
                repo_rules.archive_gaps(files, root),
                repo_rules.product_list_gaps(root),
                repo_rules.trademark_gaps(root),
                repo_rules.paid_version_gaps(repo_rules.paid_products(root), root),
                repo_rules.release_note_gaps(repo_rules.paid_products(root), set(files), root),
            ):
                self.assertEqual(gaps, [])
            # Released, the same product owes a buyer a 1.0 version and its release note.
            del studio["products"]["cd"]["stage"]
            (root / "studio.json").write_text(json.dumps(studio), encoding="utf-8")
            self.assertEqual(repo_rules.paid_products(root), {"cd": "Cd"})
            self.assertTrue(repo_rules.paid_version_gaps(repo_rules.paid_products(root), root))

    def test_no_other_companys_product_or_artist_describes_ours(self):
        hits, stale = repo_rules.other_name_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Another company's product name, an artist's name, a record's name its drum break is known by "
                "(RECORDING_NAMES), or a name of ours retired because another maker used it first "
                "(RETIRED_NAMES) stands in shipped or published text "
                "(presets and their file and folder names, release notes, READMEs, press, parameter "
                "references, the website, the clips, brand art, patterns, installers, a plug-in's strings). "
                "Say what ours does in its own words. A label or preset renamed keeps its old name in "
                "products/<product>/core/include/<ns>/renamed.h, so old presets, sessions and favourites still "
                "load. Where the word is honest there (a credit to a person, the common noun it also is, or "
                "what a product works with, such as a DAW or a kit map), add (name, glob) naming that one file "
                "to ALLOWED_NAMES in factory/quality/repo_rules.py, with a comment saying why:\n" + "\n".join(hits)
            )
        if stale:
            self.fail(
                "Remove the entries of ALLOWED_NAMES in factory/quality/repo_rules.py that no longer match "
                "anything:\n" + "\n".join(stale)
            )

    def test_other_name_hits_read_what_ships_and_skip_the_rest(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/ab/presets/02-mefjus-snap.json": '{"name": "Snap", "shaper": "Buchla"}\n',
                    "products/ab/README.md": "A ladder and an MS-20.\nA Nordic chill, a Moog-ish ladder.\n",
                    "products/ab/core/include/ab/params.h": (
                        '// The Buchla 259 paper.\nauto x = "Warm 909"; auto y = virusGrain;\n'
                    ),
                    "products/ab/core/include/ab/renamed.h": 'Renamed r{"Buchla", "West Fold"};\n',
                    "products/ab/core/src/legacy.cpp": 'auto old = "Buchla";\n',
                    "products/ab/plugin/CMakeLists.txt": (
                        '# Nord-grade\njuce_add_plugin(Ab DESCRIPTION "Nord-grade synth")\n'
                    ),
                    "products/ab/tests/core/Tests.cpp": 'CHECK(label == "Buchla");\n',
                    "products/ab/tools/assign.py": "# Like a Serum bank\n",
                    "web/lib/catalog.ts": 'const a = "with MPC swing";\nconst b = "Hyperpop slap";\n',
                    "web/public/audio/ab/04-sophie-slap.mp3": "",
                    "docs/notes.md": "Kemper\n",
                    "products/ab/brand/logo/ab-logotype.svg": "<text>Ab, after the Korg</text>\n",
                    "products/ab/patterns/akai-swing.json": "{}\n",
                    "products/ab/presets/Rhodes Keys/01-warm.json": '{"name": "Warm"}\n',
                    "products/ab/packaging/macos/scripts/preinstall": 'echo "Kemper"\n',
                    "cmake/Product.cpp.in": '// Roland\nconstexpr auto kName = "@NAME@ for Serum users";\n',
                    "factory/release/windows.nsi": '!define WELCOME "Like a Nord"\n',
                    "factory/release/test_release.py": '"Nord"\n',
                    "products/ab/presets/03-red-chili.json": '{"name": "Red Chili", "drive": "Chili", "m": "Curry Drive"}\n',
                    "products/ab/core/include/ab/spice_drive.h": "// Spice\n",
                    "products/ab/patterns/amen-rinse.json": '{"name": "Amen Rinse"}\n',
                    "products/ab/presets/04-think.json": '{"name": "Think", "note": "a fundamental, I think; Think Var"}\n',
                },
            )
            hits, stale = repo_rules.other_name_hits(
                files,
                allow=(("*", "products/*/core/include/*/renamed.h"), ("Buchla", "products/xy/legacy.cpp")),
                root=root,
            )
            self.assertEqual(
                hits,
                [
                    "cmake/Product.cpp.in:2: Serum",
                    "factory/release/windows.nsi:1: Nord",
                    "products/ab/README.md:1: MS-20",
                    "products/ab/README.md:2: Moog",
                    "products/ab/brand/logo/ab-logotype.svg:1: Korg",
                    "products/ab/core/src/legacy.cpp:1: Buchla",
                    "products/ab/packaging/macos/scripts/preinstall:1: Kemper",
                    "products/ab/patterns/akai-swing.json (its name): Akai",
                    "products/ab/patterns/amen-rinse.json (its name): Amen",
                    "products/ab/patterns/amen-rinse.json:1: Amen",
                    "products/ab/plugin/CMakeLists.txt:2: Nord",
                    "products/ab/presets/02-mefjus-snap.json (its name): Mefjus",
                    "products/ab/presets/02-mefjus-snap.json:1: Buchla",
                    'products/ab/presets/03-red-chili.json:1: "Chili"',
                    "products/ab/presets/03-red-chili.json:1: Curry Drive",
                    'products/ab/presets/04-think.json:1: "Think"',
                    "products/ab/presets/04-think.json:1: Think Var",
                    "products/ab/presets/Rhodes Keys/ (its name): Rhodes",
                    "web/lib/catalog.ts:1: MPC",
                    "web/public/audio/ab/04-sophie-slap.mp3 (its name): SOPHIE",
                ],
            )
            self.assertEqual(stale, ["('Buchla', 'products/xy/legacy.cpp')"])


class FactoryPythonTests(unittest.TestCase):
    def test_factory_python_3_9_contract_is_pinned_in_pyproject_and_ci(self):
        pyproject = repo_rules.read(repo_rules.ROOT / "pyproject.toml")
        self.assertIn('target-version = "py39"', pyproject)
        self.assertIn('python-version = "3.9"', pyproject)
        workflow = repo_rules.read(repo_rules.ROOT / ".github/workflows/native.yml")
        pins = repo_rules.python_tool_pins()
        for required in (
            f"uvx ruff=={pins['ruff']} check",
            f"uvx ruff=={pins['ruff']} format --check",
            f"uvx ty=={pins['ty']} check",
            f"uv run --project film --locked --with ty=={pins['ty']} ty check --project film",
            "uv run --isolated --no-project --python 3.9 factory/quality/run_tests.py factory/quality",
            "uv run --isolated --no-project --python 3.9 factory/quality/run_tests.py factory/release",
            "uv run --project film --locked python film/tests/run_ci.py",
        ):
            with self.subTest(required=required):
                self.assertIn(required, workflow)


class PaidVersionTests(unittest.TestCase):
    def test_paid_products_are_at_least_1_0(self):
        gaps = repo_rules.paid_version_gaps(repo_rules.paid_products())
        if gaps:
            self.fail(
                'A paid plug-in (tier "paid" in studio.json) is sold at the full price, so it never ships '
                "below 1.0. Set the version in its products/<slug>/CMakeLists.txt project() to 1.0.0 or "
                "higher; one never released starts at 1.0.0. Then write products/<slug>/docs/releases/"
                "<version>.md for that version (git mv an unreleased 0.x note to 1.0.0.md and fix its "
                "'# <Name> <version>' and '## What's new in <version>' lines):\n" + "\n".join(gaps)
            )

    def test_paid_version_gaps_name_each_product_below_1_0(self):
        studio = {
            "products": {
                "ab": {"name": "Ab", "tier": "paid"},
                "cd": {"name": "Cd Ef", "tier": "paid"},
                "gh": {"name": "Gh", "tier": "paid"},
                "ij": {"name": "Ij", "tier": "paid"},
                "kl": {"name": "Kl", "tier": "free"},
                "mn": {"name": "Mn", "tier": "paid"},
            }
        }
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(
                root,
                {
                    "studio.json": json.dumps(studio),
                    "products/ab/CMakeLists.txt": "project(Ab VERSION 1.0.0 LANGUAGES CXX)\n",
                    "products/cd/CMakeLists.txt": "project(CdEf VERSION 0.1.3 LANGUAGES C CXX)\n",
                    "products/gh/CMakeLists.txt": "project(Gh VERSION 0.99.99 LANGUAGES CXX)\n",
                    "products/ij/CMakeLists.txt": "project(Ij VERSION 10.0.0 LANGUAGES CXX)\n",
                    "products/kl/CMakeLists.txt": "project(Kl VERSION 0.1.0 LANGUAGES CXX)\n",
                },
            )
            self.assertEqual(
                repo_rules.paid_version_gaps(repo_rules.paid_products(root), root),
                [
                    (
                        "Cd Ef (cd) is 0.1.3: set project(CdEf VERSION 0.1.3) in products/cd/CMakeLists.txt to "
                        "project(CdEf VERSION 1.0.0) or higher"
                    ),
                    (
                        "Gh (gh) is 0.99.99: set project(Gh VERSION 0.99.99) in products/gh/CMakeLists.txt to "
                        "project(Gh VERSION 1.0.0) or higher"
                    ),
                    (
                        "Mn (mn): products/mn/CMakeLists.txt has no single project(... VERSION x.y.z); give it one, "
                        "1.0.0 or higher"
                    ),
                ],
            )


GOOD_NOTE = """# Ab 1.2.3

Ab is a test instrument that plays a sine wave into a filter, with eight macros on every preset and a
modulation matrix whose routes each carry a response curve, sold for macOS, Windows and Linux in the same
store library, with a manual on the website that lists every parameter it has.

## What's new in 1.2.3
- The filter's resonance now reaches self-oscillation at its top, and the 4 factory presets that used it
  were rebalanced so they play at the level they had before, without clipping the output stage at the end
  of the chain or changing their macros, which keep their names and travel.
- The 16-slot matrix, with routes that can be scaled by a second source, is unchanged.
"""


class ReleaseNoteTests(unittest.TestCase):
    def test_paid_release_notes_say_what_the_product_is_and_what_changed(self):
        gaps = repo_rules.release_note_gaps(repo_rules.paid_products(), set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                "factory/release/release.py publishes products/<slug>/docs/releases/<version>.md as the "
                "GitHub release a buyer reads, for the version in the product's CMakeLists.txt. Write it "
                "as:\n\n# <Name> <version>\n\n<A paragraph of at least "
                f"{repo_rules.RELEASE_NOTE_MIN_SUMMARY_WORDS} words, in plain language, naming the product "
                "and saying what it is: what it does to sound or MIDI, its formats, its presets.>\n\n"
                "## What's new in <version>\n- <What a user notices changed since the last published "
                "version, read from git log; say plainly when sound or sessions change, and how to keep "
                "an older version.>\n\nAt least "
                f"{repo_rules.RELEASE_NOTE_MIN_WORDS} words in all. 'N factory presets' (or songs) must "
                "count products/<slug>/presets/*.json, and 'N-slot' must equal kModSlotCount:\n" + "\n".join(gaps)
            )

    def test_cutline_notes_name_the_pad_keys_the_engine_reads(self):
        hits = repo_rules.pad_midi_range_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Name Pad MIDI's keys as kPerfPadHints in products/cutline/core/include/cl/pattern.h does "
                "(C4 = 60, as Cutline shows note names):\n" + "\n".join(hits)
            )

    def test_release_note_gaps_name_each_problem(self):
        path = "products/ab/docs/releases/1.2.3.md"
        cases = {
            "a good note": (None, 4, 16, []),
            "no note": ("", 4, 16, [f"{path}: missing, and the release publishes it as Ab 1.2.3's notes"]),
            "an old title": (("# Ab 1.2.3", "# Ab 1.2.2"), 4, 16, [f"{path}: the first line must be '# Ab 1.2.3'"]),
            "a bullet for a summary": (
                ("Ab is a test", "- Ab is a test"),
                4,
                16,
                [
                    (
                        f"{path}: no summary under the title: a paragraph of at least 40 words that names Ab and says "
                        "what it is"
                    )
                ],
            ),
            "another heading": (
                ("## What's new in 1.2.3", "## New"),
                4,
                16,
                [f"{path}: no '## What's new in 1.2.3' section with at least one '- ' bullet"],
            ),
            "a wrong preset count": (
                None,
                2,
                16,
                [f"{path}: says '4 factory presets', and products/ab/presets holds 2"],
            ),
            "a wrong slot count": (None, 4, 32, [f"{path}: says '16-slot', and kModSlotCount is 32"]),
        }
        for case, (edit, presets, slots, expected) in cases.items():
            with self.subTest(case), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                tree = {
                    "studio.json": '{"products": {"ab": {"name": "Ab", "tier": "paid"}, "cd": {"name": "Cd"}}}',
                    "products/ab/CMakeLists.txt": "project(Ab VERSION 1.2.3 LANGUAGES CXX)\n",
                    "products/ab/core/include/ab/modulation.h": f"inline constexpr int kModSlotCount = {slots};\n",
                    **{f"products/ab/presets/{i}.json": "{}" for i in range(presets)},
                }
                if edit != "":
                    tree[path] = GOOD_NOTE.replace(edit[0], edit[1]) if isinstance(edit, tuple) else GOOD_NOTE
                files = _write_tree(root, tree)
                self.assertEqual(
                    repo_rules.release_note_gaps(repo_rules.paid_products(root), set(files), root), expected
                )

    def test_release_note_gaps_count_words(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            short = "# Ab 1.2.3\n\n" + " ".join(["Ab"] * 40) + "\n\n## What's new in 1.2.3\n- One.\n"
            files = _write_tree(
                root,
                {
                    "studio.json": '{"products": {"ab": {"name": "Ab", "tier": "paid"}, "cd": {"name": "Cd"}}}',
                    "products/ab/CMakeLists.txt": "project(Ab VERSION 1.2.3 LANGUAGES CXX)\n",
                    "products/ab/core/include/ab/modulation.h": "inline constexpr int kModSlotCount = 16;\n",
                    "products/ab/docs/releases/1.2.3.md": short,
                },
            )
            self.assertEqual(
                repo_rules.release_note_gaps(repo_rules.paid_products(root), set(files), root),
                ["products/ab/docs/releases/1.2.3.md: 47 words, fewer than 120"],
            )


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


WATCH = (
    'on:\n  workflow_run:\n    workflows: ["Studio checks"]\n    types: [completed]\n'
    "  push:\n    branches: [main]\n"
    '  schedule:\n    - cron: "*/15 * * * *"\n  workflow_dispatch:\n\n'
    "permissions:\n  actions: write\n  pull-requests: write\n\n"
    "concurrency:\n  group: studio-queue-watch\n  cancel-in-progress: false\n\njobs:\n"
    "      - uses: actions/checkout@v7\n        with:\n"
    "          sparse-checkout: /factory/release/queue_status.py\n"
    "        run: python3 factory/release/queue_status.py --issue --build-main --start-daily --comment-conflicts\n"
)


class QueueWatchTests(unittest.TestCase):
    def test_the_queue_watch_runs_after_each_studio_checks_run_and_on_a_timer_and_never_overlaps(self):
        gaps = repo_rules.queue_watch_gaps(repo_rules.read(repo_rules.ROOT / repo_rules.QUEUE_WATCH))
        if gaps:
            self.fail("\n".join(gaps))

    def test_a_build_of_main_starts_queue_watch_when_it_ends(self):
        native = repo_rules.read(repo_rules.ROOT / repo_rules.QUEUE_GUARD_WORKFLOW)
        watch = repo_rules.read(repo_rules.ROOT / repo_rules.QUEUE_WATCH)
        self.assertEqual(repo_rules.main_build_report_gaps(native, watch), [])
        cases = {
            "no watch job": (native.replace("  watch:\n", "  told:\n"), watch, "no `watch` job"),
            "only when green": (
                native.replace(
                    "if: always() && github.ref == 'refs/heads/main'", "if: github.ref == 'refs/heads/main'"
                ),
                watch,
                "if: always()",
            ),
            "a token that can't start it": (
                native[: native.index("  watch:\n")]
                + native[native.index("  watch:\n") :].replace("actions: write", "actions: read"),
                watch,
                "actions: write",
            ),
            "a watch that doesn't wait": (native, watch.replace("gh run watch", "gh run view"), "gh run watch"),
            "a job that outlasts it": (
                native.replace("needs: [required, cache-sweep, settle]", "needs: required"),
                watch,
                "can start before cache-sweep, settle ends",
            ),
            "a new job it doesn't wait for": (
                native.replace("\n  watch:\n", "\n  later:\n    runs-on: ubuntu-26.04\n\n  watch:\n"),
                watch,
                "can start before later ends",
            ),
        }
        for name, (native_text, watch_text, says) in cases.items():
            with self.subTest(name):
                self.assertNotEqual((native_text, watch_text), (native, watch))
                gaps = repo_rules.main_build_report_gaps(native_text, watch_text)
                self.assertTrue(any(says in gap for gap in gaps), gaps)

    def test_queue_watch_gaps_name_each_problem(self):
        self.assertEqual(repo_rules.queue_watch_gaps(WATCH), [])
        self.assertEqual(
            repo_rules.queue_watch_gaps(
                WATCH.replace("concurrency:\n  group: studio-queue-watch", "concurrency: studio-queue-watch")
            ),
            [],
        )
        self.assertEqual(repo_rules.queue_watch_gaps(WATCH.replace("branches: [main]", "branches:\n      - main")), [])
        cases = {
            "no schedule": (WATCH.replace('  schedule:\n    - cron: "*/15 * * * *"\n', ""), "no schedule"),
            "the timer alone": (
                WATCH.replace('  workflow_run:\n    workflows: ["Studio checks"]\n    types: [completed]\n', ""),
                "when a Studio checks run ends",
            ),
            "after another workflow": (
                WATCH.replace("Studio checks", "Studio website"),
                "when a Studio checks run ends",
            ),
            "main never built": (WATCH.replace(" --build-main", ""), "--build-main"),
            "a token that can't start it": (WATCH.replace("actions: write", "actions: read"), "actions: write"),
            "on pull requests": (
                WATCH.replace("  workflow_dispatch:", "  workflow_dispatch:\n  pull_request:"),
                "runs on pull_request",
            ),
            "in the merge queue": (WATCH.replace("  workflow_dispatch:", "  merge_group:"), "runs on merge_group"),
            "inline triggers": (WATCH.replace("on:\n", "on: [push, workflow_dispatch]\nx:\n"), "runs on every push"),
            "a push on any branch": (WATCH.replace("    branches: [main]\n", ""), "runs on every push"),
            "a push on other branches": (WATCH.replace("branches: [main]", "branches: ['**']"), "runs on every push"),
            "merges seen late": (WATCH.replace("  push:\n    branches: [main]\n", ""), "a push to main"),
            "daily runs on their timers": (WATCH.replace(" --start-daily", ""), "--start-daily"),
            "no concurrency": (WATCH.replace("concurrency:\n  group: studio-queue-watch\n", ""), "concurrency"),
            "whitespace-only concurrency block": (
                WATCH.replace("concurrency:\n  group: studio-queue-watch\n", "concurrency:\n" + "\t\t\n" * 500),
                "concurrency",
            ),
            "conflicts found when the first lands": (WATCH.replace(" --comment-conflicts", ""), "--comment-conflicts"),
            "a token that can't comment": (
                WATCH.replace("pull-requests: write", "pull-requests: read"),
                "pull-requests: write",
            ),
            "every file checked out": (
                WATCH.replace("          sparse-checkout: /factory/release/queue_status.py\n", ""),
                "sparse-checkout",
            ),
        }
        for case, (text, says) in cases.items():
            with self.subTest(case):
                gaps = repo_rules.queue_watch_gaps(text)
                self.assertTrue(any(says in gap for gap in gaps), gaps)


class DependencyTests(unittest.TestCase):
    def test_visage_clones_nothing_from_git(self):
        hits = repo_rules.visage_clones(repo_rules.read(repo_rules.ROOT / repo_rules.STUDIO_DEPENDENCIES))
        if hits:
            self.fail(
                "Visage clones these with git at every configure, and one failed clone fails the CI job. In "
                "hba_add_visage (cmake/StudioDependencies.cmake), download each tag or commit with "
                "CPMAddPackage(NAME <name>_source URL <tarball> URL_HASH SHA256=<digest> DOWNLOAD_ONLY YES), "
                'then FetchContent_Declare(<name> SOURCE_DIR "${<name>_source_SOURCE_DIR}" EXCLUDE_FROM_ALL), '
                "both before CPMAddPackage(NAME visage). After a Visage update, list every FetchContent_Declare "
                "with GIT_REPOSITORY in its sources and record them under its new digest in VISAGE_GIT_FETCHES "
                "(factory/quality/repo_rules.py):\n" + "\n".join(hits)
            )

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


def _write_tree(root: Path, files: dict[str, str]) -> list[str]:
    for rel, text in files.items():
        (root / rel).parent.mkdir(parents=True, exist_ok=True)
        (root / rel).write_text(text, encoding="utf-8")
    return sorted(files)


class AudioFileListTests(unittest.TestCase):
    def test_no_product_lists_the_audio_file_types_by_hand(self):
        self.assertTrue(
            repo_rules.audio_file_types(), f"kAudioFileExtensions not found in {repo_rules.AUDIO_FILES_HEADER}"
        )
        hits = repo_rules.audio_format_list_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                'A hint or message that lists audio file types drifts from what a drop takes. Say "an audio '
                "file\", or build the list with `hba::host::audioFileTypes()` (and a chooser's pattern with "
                "`audioFileWildcards()`) from `" + repo_rules.AUDIO_FILES_HEADER + "`:\n" + "\n".join(hits)
            )

    def test_audio_format_list_precision(self):
        header = (
            'inline constexpr std::array<std::string_view, 3> kAudioFileExtensions{".wav", ".aiff",\n'
            '                                                                 ".flac"};\n'
            'const char* names = "WAV, AIFF or FLAC";\n'
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    repo_rules.AUDIO_FILES_HEADER: header,
                    "products/a/ui/src/stage.cpp": 'draw("Drop a WAV, AIFF or FLAC");\n',
                    "modules/m/src/chooser.cpp": 'open("*.wav;*.aiff");\n',
                    "products/a/plugin/src/ok.cpp": (
                        'draw("Drop an audio file");  // a WAV or FLAC both load\n'
                        'label("Load WAV");\n'
                        'tip("Pick a wavetable, then a flacon of wave shapes");\n'
                        '/* "WAV, AIFF" in a comment */\n'
                    ),
                    "products/a/tests/x.cpp": 'write("a.wav"); write("b.flac"); check("WAV or FLAC");\n',
                    "products/a/tools/render.cpp": 'usage("render in.wav|in.aiff");\n',
                    "web/lib/manual.ts": 'const text = "Drop a WAV, AIFF or FLAC";\n',
                },
            )
            self.assertEqual(repo_rules.audio_file_types(root), ["wav", "aiff", "flac"])
            self.assertEqual(
                [hit.rsplit(":", 1)[0] for hit in repo_rules.audio_format_list_hits(files, root)],
                ["modules/m/src/chooser.cpp:1", "products/a/ui/src/stage.cpp:1"],
            )


class EmailListTests(unittest.TestCase):
    def test_the_site_never_sends_a_broadcast(self):
        hits = repo_rules.broadcast_send_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "The site creates the list's mail as a draft broadcast and the owner sends it by hand from "
                "Resend's dashboard: create it with createDraft in web/server/resend.ts, and never call a "
                "broadcast's send or create one with send: true:\n" + "\n".join(hits)
            )

    def test_broadcast_send_precision(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "web/lib/a.ts": 'await fetch(`${RESEND}/broadcasts/${id}/send`, { method: "POST" });\n',
                    "web/lib/b.ts": "await resend.broadcasts.send(id);\n",
                    "web/app/c.ts": 'const body = { segment_id: s, "send": true };\n',
                    "web/lib/d.ts": "const body = { send: true };\n",
                    "web/lib/ok.ts": (
                        'await resend(config, "/broadcasts", { body, method: "POST" }, send);\n'
                        "const sendConfirmation = async () => {};\n"
                    ),
                    "web/tests/e.test.ts": 'assert.ok(!url.includes("/broadcasts/x/send"));\n',
                    "factory/f.ts": "await resend.broadcasts.send(id);\n",
                },
            )
            self.assertEqual(
                [hit.split(":")[0] for hit in repo_rules.broadcast_send_hits(files, root)],
                ["web/app/c.ts", "web/lib/a.ts", "web/lib/b.ts", "web/lib/d.ts"],
            )


PROMISE = "Owners of All Plugins 2027 get All Plugins 2028 for at least 50% off."
STORE_PY = f'NEXT_EDITION_PROMISE = "{PROMISE}"\n'
LEGAL_TS = f'export const NEXT_EDITION_PROMISE =\n  "{PROMISE}";\n'


class PromiseTests(unittest.TestCase):
    def test_store_py_holds_codes_to_the_promise_the_site_makes(self):
        gaps = repo_rules.promise_gaps()
        if gaps:
            self.fail(
                "`store.py loyalty` holds its codes to factory/release/store.py NEXT_EDITION_PROMISE, and the "
                "site makes the promise as web/lib/legal.ts NEXT_EDITION_PROMISE: change both, word for word, "
                "and keep the site's one string literal, not a template, so this rule can read it:\n" + "\n".join(gaps)
            )

    def test_promise_gaps_precision(self):
        legal, store = repo_rules.SITE_PROMISE[0], repo_rules.STORE_PROMISE[0]
        cases = {
            LEGAL_TS: [],
            'const OFFER = "All Plugins 2028 for at least 50% off";\n'
            "export const NEXT_EDITION_PROMISE = `Owners of All Plugins 2027 get ${OFFER}.`;\n": [
                f"{legal}: NEXT_EDITION_PROMISE is not one string literal"
            ],
            f'// "{PROMISE}"\nexport const NEXT_EDITION_PROMISE = OFFER;\n': [
                f"{legal}: NEXT_EDITION_PROMISE is not one string literal"
            ],
            LEGAL_TS.replace("50%", "40%"): [
                (
                    f'{legal}: NEXT_EDITION_PROMISE is "{PROMISE.replace("50%", "40%")}", and {store} '
                    f'NEXT_EDITION_PROMISE is "{PROMISE}"'
                )
            ],
        }
        for site, gaps in cases.items():
            with self.subTest(site=site), tempfile.TemporaryDirectory() as tmp:
                _write_tree(Path(tmp), {store: STORE_PY, legal: site})
                self.assertEqual(repo_rules.promise_gaps(Path(tmp)), gaps)
        with tempfile.TemporaryDirectory() as tmp:
            _write_tree(Path(tmp), {store: 'NEXT_EDITION_PROMISE = f"{OFFER}."\n', legal: LEGAL_TS})
            self.assertEqual(repo_rules.promise_gaps(Path(tmp)), [f"{store}: NEXT_EDITION_PROMISE is not one string"])
        with tempfile.TemporaryDirectory() as tmp:
            _write_tree(Path(tmp), {store: STORE_PY})
            self.assertEqual(repo_rules.promise_gaps(Path(tmp)), [f"{legal}: cannot be read"])

    def test_the_promise_is_read_from_git_where_the_checkout_leaves_web_out(self):
        legal, store = repo_rules.SITE_PROMISE[0], repo_rules.STORE_PROMISE[0]
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            git = functools.partial(subprocess.run, cwd=root, check=True, capture_output=True)
            git(["git", "init", "-q"])
            _write_tree(root, {store: STORE_PY, legal: LEGAL_TS.replace("50%", "40%")})
            git(["git", "add", "."])
            (root / legal).unlink()
            self.assertEqual(len(repo_rules.promise_gaps(root)), 1)
            (root / legal).write_text(LEGAL_TS, encoding="utf-8")
            git(["git", "add", "."])
            (root / legal).unlink()
            self.assertEqual(repo_rules.promise_gaps(root), [])


class StudioEngineeringRuleTests(unittest.TestCase):
    def test_product_targets_link_studio_warnings(self):
        gaps = repo_rules.product_warning_gaps(repo_rules.tracked_files())
        if gaps:
            self.fail(
                "Every product CMake library, executable or plug-in must link its `<ns>_warnings` target "
                "(from `hba_product_setup` in `cmake/StudioProject.cmake`). A plug-in without it also compiles "
                "JUCE with other flags than the rest do, so none of it comes from their compile cache:\n"
                + "\n".join(gaps)
            )

    def test_every_engine_enforces_nonblocking(self):
        gaps = repo_rules.nonblocking_gaps(repo_rules.studio_products(), set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                "Every product engine must call `hba_require_nonblocking(<engine-target>)` in CMake and mark what "
                "the audio thread enters it by, `process(...)` and every `reset`, `clearAudio`, `noteOn`, `noteOff` "
                "and `allNotesOff` in its headers, with `HBA_NONBLOCKING` or `<NS>_NONBLOCKING`. Clang's "
                "function-effect checks and RealtimeSanitizer read only what is marked:\n" + "\n".join(gaps)
            )

    def test_the_nonblocking_rule_finds_an_engine_that_requires_or_marks_nothing(self):
        required = "hba_require_nonblocking(x_engine)\n"
        marked = "void process(float* out, int n) noexcept HBA_NONBLOCKING;\n"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/good/engine/CMakeLists.txt": required,
                    "products/good/engine/include/g/engine.h": marked.replace("HBA_", "GD_"),
                    "products/comments/engine/CMakeLists.txt": "# " + required,
                    "products/comments/engine/include/c/engine.h": "// "
                    + marked
                    + "void process(float* out, int n);\n",
                    "products/elsewhere/engine/CMakeLists.txt": required,
                    "products/elsewhere/ui/view.h": marked,
                    "products/entries/engine/CMakeLists.txt": required,
                    "products/entries/engine/include/e/engine.h": (
                        "class Engine {\n"
                        "    void process(const Params& p, Slice slice = {0, 0}) noexcept;\n"
                        "    bool reset() noexcept { return other_.reset(); }\n"
                        "    void noteOn(int note, float velocity = curve(1)) noexcept HBA_NONBLOCKING;\n"
                        "    void noteOff(int note) noexcept HBA_NONBLOCKING { return process(note); }\n"
                        "};\n"
                    ),
                    "products/entries/engine/src/space.h": marked,
                },
            )
            self.assertEqual(
                repo_rules.nonblocking_gaps(("good", "comments", "elsewhere", "entries"), files, root),
                [
                    "comments: no CMakeLists.txt calls hba_require_nonblocking(<engine-target>)",
                    "products/comments/engine/include/c/engine.h:2: process(...) is not marked HBA_NONBLOCKING",
                    "comments: no engine header declares process(...) with HBA_NONBLOCKING or <NS>_NONBLOCKING",
                    "elsewhere: no engine header declares process(...) with HBA_NONBLOCKING or <NS>_NONBLOCKING",
                    "products/entries/engine/include/e/engine.h:2: process(...) is not marked HBA_NONBLOCKING",
                    "products/entries/engine/include/e/engine.h:3: reset(...) is not marked HBA_NONBLOCKING",
                ],
            )

    def test_realtime_sanitizer_runs_every_engine_test(self):
        gaps = repo_rules.realtime_suite_gaps(repo_rules.tracked_files())
        if gaps:
            self.fail(
                "RealtimeSanitizer finds a blocking call only in code a test reaches, so it runs every engine "
                "test. Give `hba_realtime_suite` only the tags it leaves out (`hba_realtime_suite(target "
                '"~[timing]")`, or no spec at all), never a tag a test must have such as `[engine]`: a test '
                "tagged only by its feature (`[truth]`, `[dsp]`) would never run there. To make a slow one "
                "cheaper there, sample its sweeps with `sweep`, `sweepStep`, `sweepLimit` or `HBA_SWEEP` from "
                "`hba/core/test/sweep.h`: the test and its path stay instrumented, and a build at the full depth "
                "still plays the whole sweep. Don't leave its tag out of `hba_realtime_suite` (only a clock "
                "tag discovered RUN_SERIAL on this same target, and Livecut Redux's `[core]` and `[presets]`, which run no "
                "engine, are left out), and don't compile code out under `HBA_RTSAN`. Leave every marked function "
                "watched too: tests call hundreds of them directly, with nothing marked above to watch for them. "
                "What watching costs is cut in cmake/realtime, for all of them at once:\n" + "\n".join(gaps)
            )

    def test_no_wrapping_millisecond_counter(self):
        hits = repo_rules.wrapping_millisecond_counter_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Use `juce::Time::currentTimeMillis()` (64-bit) or `getMillisecondCounterHiRes()`, not "
                "`juce::Time::getMillisecondCounter()`: its 32-bit count wraps after 49.7 days of uptime, and "
                "a time taken across the wrap reads as far in the past (an undo burst never coalesces, a "
                "deadline never comes):\n" + "\n".join(hits)
            )

    def test_product_tests_run_the_message_thread_through_the_shared_helper(self):
        hits = repo_rules.own_message_pump_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Run the message thread with hba::host::runMessageThread, or wait for what the test needs with "
                "runMessageThreadUntil (hba/host/message_thread.h), not a copy of JUCE's or CoreFoundation's "
                "pump: a fixed pump returns before a timer's tick, and each copy drifts on its own:\n" + "\n".join(hits)
            )

    def test_a_stages_tabs_bring_back_a_deck_put_away(self):
        hits = repo_rules.quiet_tab_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "A station's tab opens its page with `openStation(focus)`, and Motion's with `openMotion(tab)`: an iPad "
                "app that has put the deck away for its keys brings it back for them. `setFocus` and `setMotion` only "
                "keep the page up with what is played on the stage (hba/kit/studio_context.h):\n" + "\n".join(hits)
            )

    def test_quiet_tab_hits_finds_tabs_and_not_presses_that_play(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sources = {
                "products/a/ui/src/stage.cpp": (
                    "ctx.setFocus(st.focus);\n"
                    "ctx_.setFocus(static_cast<Focus>(i));\n"
                    "context_.setFocus(kStations[static_cast<std::size_t>(at)].focus);\n"
                    "context_.setMotion(context_.motionTab);\n"
                    "ctx_.setFocus(Focus::filter1);\n"
                    "ctx_.setFocus(orb == 1 ? Focus::filter2 : Focus::filter1);\n"
                    "ctx_.openStation(st.focus);\n"
                    "// ctx.setFocus(st.focus);\n"
                ),
                "products/a/ui/src/deck.cpp": "ctx.setMotion(tab);\n",
                "products/a/ui/src/editor.cpp": "c.setFocus(f);\n",
                "products/sendust/ui/src/stage.cpp": "context_.setFocus(openFocus_);\nctx.setFocus(st.focus);\n",
            }
            for name, text in sources.items():
                (root / name).parent.mkdir(parents=True, exist_ok=True)
                (root / name).write_text(text)
            self.assertEqual(
                repo_rules.quiet_tab_hits(sources, root),
                [f"products/a/ui/src/stage.cpp:{line}" for line in (1, 2, 3, 4)]
                + ["products/sendust/ui/src/stage.cpp:2"],
            )

    def test_every_menu_opens_where_a_finger_can_play_it(self):
        hits = repo_rules.own_menu_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Open the menu with `Context::showMenu(menu, anchor)` (hba/kit/context.h), not its own `show()`: only "
                "the kit's menu has rows a finger can pick, scrolls under one and closes for one outside "
                "(hba/ui/menu.h):\n" + "\n".join(hits)
            )

    def test_own_menu_hits_finds_a_menu_shown_by_itself(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sources = {
                "products/a/ui/src/deck.cpp": "visage::PopupMenu options;\noptions.show(&anchor);\n",
                "products/b/ui/src/deck.cpp": "void open(visage::PopupMenu& m) {\n    m.show(this, at);\n}\n",
                "products/c/ui/src/deck.cpp": "visage::PopupMenu menu;\nctx.showMenu(menu, *this);\npage.show(1);\n",
                "products/d/ui/tests/MenuTests.cpp": "visage::PopupMenu menu;\nmenu.show(&anchor);\n",
                "products/e/ui/src/deck.cpp": "auto menu = options();\nmenu.show(this);\nmenu_->show(\n    &anchor);\n",
                "products/f/plugin/src/Menu.cpp": "juce::PopupMenu menu;\nmenu.showMenuAsync({});\n",
                "products/afterbar/Kit.h": "juce::PopupMenu menu;\nmenu.showMenuAsync({});\n",
                "products/g/plugin/src/Menu.cpp": "juce::PopupMenu menu;\nhba::host::showJuceMenu(menu, look, {}, picked);\n",
                "modules/plugin-host/include/hba/host/plugin_editor.h": "showJuceMenu(menu, look, {}, picked);\nmenu.showMenuAsync({});\n",
                "modules/plugin-host/include/hba/host/juce_menu.h": "menu.showMenuAsync(options, picked);\n",
            }
            for name, text in sources.items():
                (root / name).parent.mkdir(parents=True, exist_ok=True)
                (root / name).write_text(text)
            self.assertEqual(
                repo_rules.own_menu_hits(sources, root),
                [
                    "modules/plugin-host/include/hba/host/plugin_editor.h:2",
                    "products/a/ui/src/deck.cpp:2",
                    "products/b/ui/src/deck.cpp:2",
                    "products/e/ui/src/deck.cpp:2",
                    "products/e/ui/src/deck.cpp:4",
                    "products/f/plugin/src/Menu.cpp:2",
                    "products/g/plugin/src/Menu.cpp:2",
                ],
            )

    def test_a_wheel_moves_a_control_by_how_far_it_turned(self):
        hits = repo_rules.wheel_sign_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Read a wheel event with `hba::kit::WheelSteps` (hba/kit/wheel.h): a member's `step(e)` for a choice "
                "or a list, `WheelSteps::notches(e)` for a continuous value. A trackpad sends dozens of small events "
                "a swipe, and one read by its sign moves a whole step for each:\n" + "\n".join(hits)
            )

    def test_wheel_sign_hits_finds_a_step_an_event_and_not_a_wheel_added_up(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/ui/src/stage.cpp": "\nconst int dir = e.wheel_delta_y > 0.0f ? 1 : -1;\n"
                    "if (0.0f < e.wheel_delta_x)\n",
                    "products/b/ui/src/stage.cpp": "if (e.wheel_delta_y == 0.0f) // wheel_delta_y > 0\n"
                    "if (std::abs(e.wheel_delta_y) < 1.0e-5f)\ntouch_.wheel(e.wheel_delta_y);\n",
                    "modules/visage-ui/src/kit/graph.cpp": "nudge(id, e.wheel_delta_y < 0 ? -1 : 1);\n",
                    repo_rules.WHEEL_STEPS: "return e.wheel_delta_y > 0.0f;\n",
                },
            )
            self.assertEqual(
                repo_rules.wheel_sign_hits(files, root),
                [
                    "modules/visage-ui/src/kit/graph.cpp:1",
                    "products/a/ui/src/stage.cpp:2",
                    "products/a/ui/src/stage.cpp:3",
                ],
            )

    def test_every_dialog_is_drawn_as_the_editor_it_opens_over(self):
        hits = repo_rules.stock_dialog_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Ask or tell the player with an `hba::host::StudioDialogs` member (hba/host/studio_dialog.h), or "
                "`tell(title, message)` in a model on `StudioPluginModel`: JUCE's box has its own colours, targets "
                "too small for a finger and lets keys through to the host:\n" + "\n".join(hits)
            )

    def test_stock_dialog_hits_finds_juces_box_and_the_systems(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/plugin/src/PluginModel.cpp": "\njuce::AlertWindow::showMessageBoxAsync(icon, t, m);\n",
                    "products/b/plugin/src/PluginModel.cpp": "tell(title, message); // not an AlertWindow\n",
                    "modules/plugin-host/include/hba/host/a.h": "juce::NativeMessageBox::showAsync(options, {});\n",
                },
            )
            self.assertEqual(
                repo_rules.stock_dialog_hits(files, root),
                ["modules/plugin-host/include/hba/host/a.h:1", "products/a/plugin/src/PluginModel.cpp:2"],
            )

    def test_what_a_plugin_renders_has_the_depths_the_host_holds(self):
        hits = repo_rules.saved_route_render_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Render, export and report from `processor_.playedRoutes()` (hba/host/studio_processor.h): "
                "`routes()` is the matrix as saved, without a Route Depth the host is automating, so the file "
                "would not sound as the plug-in does:\n" + "\n".join(hits)
            )

    def test_saved_route_render_hits_finds_each_way_to_render(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/plugin/src/PluginModel.cpp": "req.routes = processor_.modulation.routes();\n"
                    "engine->setRoutes(processor_.routes());\nreq.routes = processor_.playedRoutes();\n",
                    "products/a/plugin/src/PluginProcessor.cpp": "return engine_.tailSeconds(p, matrix.routes());\n"
                    "modulation.setRoutes(modulation.routes());\n",
                    "products/a/plugin/src/Presets.cpp": "preset.routes = stores.modulation.routes();\n",
                    "products/a/tests/plugin/PluginTests.cpp": "req.routes = s.proc->modulation.routes();\n",
                },
            )
            self.assertEqual(
                repo_rules.saved_route_render_hits(files, root),
                [
                    "products/a/plugin/src/PluginModel.cpp:1",
                    "products/a/plugin/src/PluginModel.cpp:2",
                    "products/a/plugin/src/PluginProcessor.cpp:1",
                ],
            )

    def test_a_test_that_opens_a_juce_window_survives_another_one_closing(self):
        hits = repo_rules.uncovered_window_test_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Hold `const hba::host::DesktopTest desktop;` (hba/host/desktop_test.h) in place of "
                "juce::ScopedJuceInitialiser_GUI: JUCE walks the X11 window tree whenever a window moves, and one "
                "that another test closes meanwhile ends this one, now and then, in anyone's build:\n" + "\n".join(hits)
            )

    def test_uncovered_window_test_hits_finds_a_menu_test_with_juce_alone(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/tests/plugin/MenuTests.cpp": "juce::ScopedJuceInitialiser_GUI gui;\n"
                    "model.openHostPresetMenu(anchor);\n",
                    "products/b/tests/plugin/MenuTests.cpp": "hba::host::DesktopTest desktop;\n"
                    "model.openHostPresetMenu(anchor);\n",
                    "products/c/tests/plugin/PluginTests.cpp": "juce::ScopedJuceInitialiser_GUI gui;\n",
                },
            )
            self.assertEqual(
                repo_rules.uncovered_window_test_hits(files, root), ["products/a/tests/plugin/MenuTests.cpp:1"]
            )

    def test_every_font_is_made_with_its_displays_scale(self):
        hits = repo_rules.unscaled_font_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Draw and measure with the kit's `text`, `caps`, `textWidth`, `capsWidth` and `fitText` "
                "(hba/kit/text.h), or hold `const auto f = hba::kit::font(context, size)`, and do not name "
                "`visage::Font`: Visage draws a font at the display's scale, which only `hba::ui::fontPx` "
                f"({repo_rules.STUDIO_FONT}) gives it. A font made without one stops a Debug build on Visage's "
                "assertion and, in a release, measures widths up to a tenth off what a Retina or 125 % display "
                "draws:\n" + "\n".join(hits)
            )

    def test_unscaled_font_hits_finds_a_font_named_outside_the_kits_text(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    repo_rules.STUDIO_FONT: "return visage::Font(pixelSize, file, displayScale);\n",
                    "modules/visage-ui/include/hba/kit/text.h": "inline visage::Font font(const Context& context);\n",
                    "modules/visage-ui/src/kit/text.cpp": "const visage::Font f = font(context, designSize);\n",
                    "modules/visage-ui/src/kit/graph.cpp": "text(canvas, ctx, said, x, y, w, h, visage::Font::kCenter);\n",
                    "products/a/ui/src/stage.cpp": (
                        "// not visage::Font(12.0f, file)\n"
                        "const auto held = hba::kit::font(context, 9.5f);\n"
                        "void label(visage::Font :: Justification just);\n"
                        "const visage::Font f(12.0f, file);\n"
                        "auto g = visage::Font { 12.0f, file };\n"
                        "auto w = visage :: Font(9.0f, file).stringWidth(text);\n"
                        "auto p = std::make_unique<visage::Font>(9.0f, file);\n"
                    ),
                    "products/a/ui/third_party/x/x.cpp": "visage::Font(12.0f, file);\n",
                },
            )
            self.assertEqual(
                repo_rules.unscaled_font_hits(files, root),
                [f"products/a/ui/src/stage.cpp:{line}" for line in (4, 5, 6, 7)],
            )

    def test_every_character_an_editor_draws_is_in_the_studio_font(self):
        hits = repo_rules.missing_glyph_hits(repo_rules.tracked_files(), repo_rules.studio_glyphs())
        if hits:
            self.fail(
                f"Write these with characters Inter has ({repo_rules.STUDIO_FONTS}), such as \u25bc for \u25be, or draw "
                "the shape. Visage hands a character its font lacks to the system's emoji rasterizer, which looks "
                "different on every system; on Windows, Cutline's \u25be raised an error as the plug-in unloaded:\n"
                + "\n".join(hits)
            )

    def test_missing_glyph_hits_reads_a_character_however_it_is_written(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/ui/src/stage.cpp": (
                        "// a comment may draw \u25be\n"
                        'text("Fills \\u25BE");\n'
                        'text("Fills \\xE2\\x96\\xBE" "Bars");\n'
                        'text("Fills \\342\\226\\276");\n'
                        'text("Fills \u25be");\n'
                        "glyph(U'\\U000025BE');\n"
                        'text(R"(Fills \u25be)");\n'
                        'text("\\xE2\\x96\\xBC 90\\u00B0 \\xC3\\x97 \u2192 \\n\\0");\n'
                        'text(R"(C:\\u25BE)");\n'
                        'const char magic[] = "\\x89PNG\\xFF";\n'
                    ),
                    "modules/visage-ui/src/kit/graph.cpp": 'text("\u25be");\n',
                    "products/a/presets/one.json": (
                        '{\n  "name": "Sub \u25be",\n  "category": "\\ud83d\\ude00",\n  "about": "4\u00d7 \u2014 wide"\n}\n'
                    ),
                    "products/a/tests/UiTests.cpp": 'type("\u65e5\u672c");\n',
                    "products/a/tools/render.cpp": 'print("\u25be");\n',
                    "modules/core/testing/include/x.h": 'type("\u25be");\n',
                    "products/a/ui/third_party/x.cpp": 'text("\u25be");\n',
                },
            )
            self.assertEqual(
                repo_rules.missing_glyph_hits(files, repo_rules.studio_glyphs(), root),
                [
                    "modules/visage-ui/src/kit/graph.cpp:1: \u25be (U+25BE)",
                    "products/a/presets/one.json:2: \u25be (U+25BE)",
                    "products/a/presets/one.json:3: \U0001f600 (U+1F600)",
                    *(f"products/a/ui/src/stage.cpp:{line}: \u25be (U+25BE)" for line in range(2, 8)),
                ],
            )

    def test_studio_glyphs_are_those_every_weight_of_the_font_has(self):
        glyphs = repo_rules.studio_glyphs()
        self.assertLessEqual({ord(c) for c in "Az09 \u00b0\u00d7\u2212\u221e\u25b2\u25bc"}, glyphs)
        self.assertFalse({0x25BE, 0x65E5, 0x1F600} & glyphs)
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaisesRegex(ValueError, "no fonts"):
                repo_rules.studio_glyphs(Path(tmp))

    def test_every_realtime_updater_stops_before_its_processor_is_destroyed(self):
        hits = repo_rules.updater_without_stop_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Call stopUpdates() first in the PluginProcessor destructor: the updater's timer belongs to the "
                "base class, so until it stops a tick can run handleAsyncUpdate on members already destroyed:\n"
                + "\n".join(hits)
            )

    def test_updater_without_stop_hits_finds_the_processor_that_never_stops(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/plugin/src/PluginProcessor.h": "class P : private hba::host::RealtimeAsyncUpdater {};\n",
                    "products/a/plugin/src/PluginProcessor.cpp": "P::~P() { cancelPendingUpdate(); } // stopUpdates()\n",
                    "products/b/plugin/src/PluginProcessor.h": "class P : private hba::host::RealtimeAsyncUpdater {};\n",
                    "products/b/plugin/src/PluginProcessor.cpp": "P::~P() { stopUpdates(); }\n",
                    "products/c/plugin/src/PluginProcessor.h": "class P {};\n",
                    "products/d/plugin/src/Processor.h": "class P : private hba::host::RealtimeAsyncUpdater {};\n",
                },
            )
            self.assertEqual(
                repo_rules.updater_without_stop_hits(files, root),
                ["products/a/plugin/src/PluginProcessor.h", "products/d/plugin/src/Processor.h"],
            )

    def test_no_processor_is_a_juce_async_updater(self):
        hits = repo_rules.processor_async_updater_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Derive the processor from `hba::host::RealtimeAsyncUpdater` (hba/host/realtime_updater.h), "
                "not `juce::AsyncUpdater`: the same triggerAsyncUpdate and handleAsyncUpdate, but a trigger only "
                "sets an atomic. Automation reaches a parameter listener on the audio thread, and JUCE's "
                "triggerAsyncUpdate posts to the system queue, which may block there:\n" + "\n".join(hits)
            )

    def test_no_processor_resets_its_history_or_picked_preset(self):
        hits = repo_rules.processor_session_reset_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Leave `history` and `presets.reloadFromState()` to `hba::host::StudioProcessor`, which resets both "
                "on the message thread once restoreSession() returns true: a host may load a session on another "
                "thread while the open editor reads them:\n" + "\n".join(hits)
            )

    def test_the_session_reset_rule_finds_each_form(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/plugin/src/PluginProcessor.cpp": "bool P::restoreSession() {\n    history = {};\n}\n",
                    "products/b/src/PluginProcessor.cpp": "void f() { history.clearHistory(); }\n",
                    "products/c/plugin/src/Processor.cpp": "void f() { presets.reloadFromState(); }\n",
                    "products/d/plugin/src/PluginProcessor.cpp": "// history = {};\nbool f() { return history == g; }\n",
                    "products/e/plugin/src/PluginProcessor.h": "hba::core::History<HistorySnapshot> history;\n",
                    "products/f/plugin/src/PluginModel.cpp": "void f() { history = {}; }\n",
                },
            )
            self.assertEqual(
                repo_rules.processor_session_reset_hits(files, root),
                [
                    "products/a/plugin/src/PluginProcessor.cpp:2",
                    "products/b/src/PluginProcessor.cpp:1",
                    "products/c/plugin/src/Processor.cpp:1",
                ],
            )

    def test_a_release_guard_lets_a_cancelled_press_through(self):
        hits = repo_rules.cancelled_release_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Let a cancelled release through before you compare its button "
                "(`if (e.button_id != button_ && !e.isCancelled()) return;`). When the window loses a press, Visage "
                "cancels it with no button named, so this control would keep its drag and its host gestures open:\n"
                + "\n".join(hits)
            )

    def test_the_release_guard_rule_finds_each_form(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/ui/src/a.cpp": "void Grid::mouseUp(const E& e) {\n"
                    "    if (e.button_id != button_ && button_ != kNone)\n        return;\n"
                    "    if (click && !e.isCancelled())\n        toggle();\n}\n",
                    "products/b/ui/src/b.cpp": "void mouseUp(const E& e) override {\n"
                    "    if (!e.isLeftButton())\n        return;\n    end();\n}\n",
                    "products/c/ui/src/c.cpp": "void mouseUp(const E& e) override {\n"
                    "    if (e.button_id != button_ && !e.isCancelled())\n        return;\n    end();\n}\n",
                    "products/d/ui/src/d.cpp": "void T::mouseUp(const E& e) {\n    if (e.isCancelled()) {\n"
                    "        drop();\n        return;\n    }\n    if (e.button_id != button_)\n        return;\n}\n",
                    "products/e/ui/src/e.cpp": "void mouseDown(const E& e) override {\n"
                    "    if (!e.isLeftButton())\n        return;\n}\nvoid mouseUp(const E&) override { end(); }\n",
                },
            )
            self.assertEqual(
                repo_rules.cancelled_release_hits(files, root),
                ["products/a/ui/src/a.cpp:2", "products/b/ui/src/b.cpp:2"],
            )

    def test_engine_compare_exchange_names_one_memory_order(self):
        hits = repo_rules.two_order_compare_exchange_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Give `compare_exchange_strong` / `compare_exchange_weak` one memory order in engine and "
                "module code (the failure order follows from it). Microsoft's two-order overload calls a "
                "helper with a static table, which `-Werror=function-effects` rejects in non-blocking code, "
                "so the Windows build fails while macOS and Linux pass:\n" + "\n".join(hits)
            )

    def test_the_compare_exchange_rule_counts_the_orders_of_each_call(self):
        two = "a.compare_exchange_weak(old, next(old),\n  std::memory_order_acq_rel, std::memory_order_relaxed);\n"
        one = "a.compare_exchange_strong(old, 1, std::memory_order_acq_rel); b.load(std::memory_order_relaxed);\n"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "modules/core/include/m.h": one + two,
                    "products/a/engine/src/e.cpp": "// " + one + two,
                    "products/a/engine/src/ok.cpp": one,
                    "products/a/plugin/src/p.cpp": two,
                },
            )
            self.assertEqual(
                repo_rules.two_order_compare_exchange_hits(files, root),
                ["modules/core/include/m.h:2", "products/a/engine/src/e.cpp:2"],
            )

    def test_nonblocking_code_fills_with_loops(self):
        hits = repo_rules.realtime_stl_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "In a function or lambda marked `HBA_NONBLOCKING`, `<NS>_NONBLOCKING` or "
                "`[[clang::nonblocking]]`, write the loop, not the algorithm: `for (auto& x : arr) x = v;` "
                "for `arr.fill(v)` or `std::fill(arr.begin(), arr.end(), v)`, `for (int i = 0; i < n; ++i) "
                "p[i] = v;` for `std::fill_n(p, n, v)`, and `std::max(a, std::max(b, c))` for "
                "`std::max({a, b, c})` (likewise `std::min`). `nth_element`, `minmax_element` and `ranges::minmax` "
                "over a range (likewise `min` and `max`) go the same way. Microsoft's STL implements these through "
                "helpers that `-Werror=function-effects` rejects, so the Windows build fails while macOS and "
                "Linux pass:\n" + "\n".join(hits)
            )

    def test_every_reported_tail_is_measured(self):
        gaps = repo_rules.tail_test_gaps(repo_rules.studio_products(), set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                "A host may stop processing once the reported tail has passed, cutting what still rings. Test "
                "each product's getTailLengthSeconds() against its engine: render the longest-ringing settings, "
                "measure where the output stays below -90 dBFS and check the tail covers it (see "
                "products/resolvent/tests/engine/EngineTests.cpp):\n" + "\n".join(gaps)
            )

    def test_every_editor_is_checked_idle(self):
        gaps = repo_rules.idle_repaint_gaps(repo_rules.studio_products(), set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                "An idle editor (no note sounding, pointer still) must not redraw every tick: it burns the "
                "host's CPU while Live plays. Give each product with scripted UI sessions a "
                "tests/ui/scripts/idle.txt that releases its notes, lets the picture settle (`tick`, `time`) "
                "and ends each page it visits with `still 120`, which fails naming the frames that redrew "
                "(see products/pole-field/tests/ui/scripts/idle.txt):\n" + "\n".join(gaps)
            )

    def test_idle_repaint_gaps_name_each_product(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/tests/ui/scripts/stage.txt": "focus 0\n",
                    "products/b/tests/ui/scripts/idle.txt": "tick 60\ntime 120\n",
                    "products/c/tests/ui/scripts/idle.txt": "tick 60\n  still 120\n",
                    "products/d/tests/engine/EngineTests.cpp": "",
                },
            )
            gaps = repo_rules.idle_repaint_gaps(["a", "b", "c", "d"], files, root)
        self.assertEqual(
            gaps,
            ["a: no products/a/tests/ui/scripts/idle.txt", "products/b/tests/ui/scripts/idle.txt: no `still N` line"],
        )

    def test_every_script_page_exists(self):
        gaps = repo_rules.script_page_gaps(repo_rules.studio_products(), set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                "An editor asked for a page it does not have shows the nearest one, so the script checks that page "
                "again, passes, and leaves the page it meant unchecked. Give each `focus PAGE [TAB]` the number of a "
                "page in the product's `enum class Focus` (products/<product>/ui/src/theme.h) and, on Motion, a tab "
                "up to Responses:\n" + "\n".join(gaps)
            )

    def test_script_page_gaps_name_each_line(self):
        deck = "enum class Focus { browse, pad = 1, motion, library };\n"
        shows = "void Editor::setFocus(int focus, int tab) { impl_->context.show(focus, tab); }\n"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/core/include/a/params.h": "inline constexpr int kModCount = 4; // was = 9;\n",
                    "products/a/ui/src/theme.h": deck
                    + "inline constexpr int kMatrixTab = kModCount;\nContext c{.matrixTab = kMatrixTab, .voicing = v};",
                    "products/a/ui/src/editor.cpp": shows,
                    "products/a/tests/ui/scripts/names.txt": "# focus 9\nfocus 0\nfocus 2 5\nfocus 2 6\n"
                    "  focus 3 0\nfocus 4\nfocus -1\nfocus 1 2\nfocused Search presets\n",
                    "products/b/core/include/b/modulation.h": "enum class Curve : std::uint8_t { env, lfo, count };\n"
                    "inline constexpr int kCurves = static_cast<int>(Curve::count);\n",
                    "products/b/ui/src/theme.h": deck,
                    "products/b/ui/src/editor.cpp": "Context c{.matrixTab = kCurves};\n" + shows,
                    "products/b/tests/ui/scripts/motion.txt": "focus 2 3\nfocus 2 4\n",
                    "products/c/ui/src/theme.h": deck + "enum class MotionTab { lfo, matrix, responses };\n",
                    "products/c/ui/src/editor.cpp": "void Editor::setFocus(int focus, int tab) { stationTab = tab; }",
                    "products/c/tests/ui/sessions/tabs.txt": "focus 0 2\nfocus 2 2\nfocus 2 3\n",
                    "products/d/ui/src/theme.h": deck + "Context c{.matrixTab = tabs()};",
                    "products/d/tests/ui/scripts/idle.txt": "focus 0\n",
                    "products/e/tests/ui/scripts/idle.txt": "still 120\n",
                },
            )
            gaps = repo_rules.script_page_gaps(["a", "b", "c", "d", "e"], files, root)
        self.assertEqual(
            gaps,
            [
                "products/a/tests/ui/scripts/names.txt:4: focus 2 6: Motion's tabs are 0 to 5",
                "products/a/tests/ui/scripts/names.txt:6: focus 4: the pages are 0 to 3",
                "products/a/tests/ui/scripts/names.txt:7: focus -1: the pages are 0 to 3",
                "products/a/tests/ui/scripts/names.txt:8: focus 1 2: page 1 has no tabs",
                "products/b/tests/ui/scripts/motion.txt:2: focus 2 4: Motion's tabs are 0 to 3",
                "products/c/tests/ui/sessions/tabs.txt:3: focus 2 3: Motion's tabs are 0 to 2",
                "d: no `enum class Focus` with a motion page, or no `.matrixTab`, read in products/d/ui/src",
            ],
        )

    def test_platform_requirements_match_the_build(self):
        gaps = repo_rules.platform_requirement_gaps(repo_rules.tracked_files())
        if gaps:
            self.fail(
                "Every plug-in page prints studio.json's platforms and formatsNotOffered as its system "
                "requirements, so they must say what the build makes and release.yml tests. Change the build "
                "or studio.json, and for Linux run factory/release/linux-distros.sh on the archive:\n" + "\n".join(gaps)
            )

    def test_platform_requirement_gaps_name_each_drift(self):
        platforms = {
            "macos": {
                "minimum": "12",
                "architectures": ["arm64", "x86_64"],
                "formats": ["VST3", "AU"],
                "runner": "macos-26",
            },
            "windows": {"minimum": "10", "architectures": ["x64"], "formats": ["VST3", "AU"], "runner": "windows-2025"},
            "linux": {
                "architectures": ["x86_64"],
                "formats": ["VST3"],
                "runner": "ubuntu-26.04",
                "runsOn": [{"image": "ubuntu:24.04"}],
            },
        }
        studio = {"platforms": platforms, "formatsNotOffered": ["CLAP"], "products": {"a": {}}}
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "studio.json": json.dumps(studio),
                    "products/a/CMakeLists.txt": 'set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")',
                    "products/a/plugin/CMakeLists.txt": (
                        "juce_add_plugin(A\n    FORMATS VST3 LV2 ${HBA_aax_format}\n)\nhba_product(a A)"
                    ),
                    "cmake/StudioProduct.cmake": "function(hba_clap_plugins manual support)\nendfunction()\n",
                    "cmake/native-presets.json": json.dumps(
                        {
                            "configurePresets": [
                                {"name": "release", "cacheVariables": {"CMAKE_OSX_ARCHITECTURES": "arm64"}}
                            ]
                        }
                    ),
                    ".github/workflows/release.yml": "    matrix:\n        os: [macos-26, ubuntu-26.04]\n",
                    "factory/release/release.py": '"-ubuntu-26.04-aarch64.tar.gz"',
                    "cmake/StudioDependencies.cmake": "CPMAddPackage(\n        NAME JUCE\n        VERSION 9.0.7\n",
                },
            )
            gaps = "\n".join(repo_rules.platform_requirement_gaps(files, root))
            (root / "cmake/StudioDependencies.cmake").write_text("NAME JUCE\n        VERSION 10.0.0\n")
            unknown = "\n".join(repo_rules.platform_requirement_gaps(files, root))
        for expected in (
            "CMAKE_OSX_DEPLOYMENT_TARGET is not macOS 12",
            "CMAKE_OSX_ARCHITECTURES is not arm64;x86_64",
            "the package matrix is not macos-26, ubuntu-26.04, windows-2025",
            "cmake/ubuntu-26.04-packages.txt is missing",
            "doesn't name ubuntu:26.04",
            "not named *-ubuntu-26.04-x86_64.tar.gz",
            "only platforms.macos can list AU",
            "builds CLAP, LV2, which no platform",
            "builds CLAP, which studio.json's formatsNotOffered",
            "platforms.windows.minimum is not 10 version 1607, the oldest Windows JUCE 9.0.7 runs on",
        ):
            self.assertIn(expected, gaps)
        self.assertIn("JUCE 10.0.0 has no row in repo_rules.JUCE_WINDOWS_MINIMUM", unknown)

    def test_every_plug_in_builds_an_aax_on_request_filed_where_pro_tools_lists_it(self):
        gaps = repo_rules.aax_gaps(repo_rules.studio_products(), repo_rules.tracked_files())
        if gaps:
            self.fail(
                "HBA_AAX (cmake/StudioProduct.cmake) builds every plug-in as an AAX too. In each "
                f"juce_add_plugin, list {repo_rules.AAX_FORMAT} last in FORMATS, and beside VST3_CATEGORIES "
                f"give AAX_CATEGORY AAX_ePlugInCategory_{repo_rules.AAX_INSTRUMENT_CATEGORY} for an "
                "instrument, and for an effect, for each menu Pro Tools should list it in, "
                "AAX_ePlugInCategory_ followed by one of "
                + ", ".join(repo_rules.AAX_EFFECT_CATEGORIES)
                + ":\n"
                + "\n".join(gaps)
            )

    def test_aax_gaps_name_each_plug_in_that_builds_no_aax_or_misfiles_it(self):
        good = (
            "juce_add_plugin({name}\n    FORMATS VST3 AU Standalone ${{HBA_aax_format}}\n    IS_SYNTH {synth}\n"
            "    VST3_CATEGORIES Fx\n    AAX_CATEGORY AAX_ePlugInCategory_{category}\n"
            "    COPY_PLUGIN_AFTER_BUILD ON)\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "studio.json": json.dumps({"aaxManufacturerCode": "Hbm", "products": {}}),
                    "products/a/plugin/CMakeLists.txt": good.format(name="A", synth="TRUE", category="SWGenerators"),
                    "products/b/plugin/CMakeLists.txt": good.format(name="B", synth="FALSE", category="Reverb"),
                    "products/c/plugin/CMakeLists.txt": good.format(name="C", synth="TRUE", category="EQ"),
                    "products/d/CMakeLists.txt": good.format(name="D", synth="FALSE", category="None"),
                    "products/e/plugin/CMakeLists.txt": "juce_add_plugin(E\n    FORMATS VST3 AU\n    IS_SYNTH FALSE\n"
                    "    # AAX_CATEGORY AAX_ePlugInCategory_EQ\n)\n",
                    "products/f/plugin/CMakeLists.txt": good.format(
                        name="F", synth="FALSE", category="Dynamics AAX_ePlugInCategory_SoundField"
                    ),
                    "products/g/plugin/CMakeLists.txt": good.format(
                        name="G", synth="FALSE", category="Reverb AAX_ePlugInCategory_SWGenerators"
                    ),
                    "products/h/plugin/CMakeLists.txt": good.format(
                        name="H", synth="TRUE", category="SWGenerators AAX_ePlugInCategory_Effect"
                    ),
                    "products/i/plugin/CMakeLists.txt": good.format(
                        name="I", synth="FALSE", category="Delay\n        Dither SWGenerators"
                    ),
                },
            )
            gaps = repo_rules.aax_gaps(["a", "b", "c", "d", "e", "f", "g", "h", "i"], files, root)
        self.assertEqual(
            gaps,
            [
                "studio.json: aaxManufacturerCode is 'Hbm', not the four characters Avid registered",
                (
                    "products/c/plugin/CMakeLists.txt: C is an instrument filed as AAX_ePlugInCategory_EQ, not "
                    "AAX_ePlugInCategory_SWGenerators alone"
                ),
                (
                    "products/d/CMakeLists.txt: D is an effect filed as AAX_ePlugInCategory_None, which is no effect's "
                    "category"
                ),
                "products/e/plugin/CMakeLists.txt: E does not list ${HBA_aax_format} last in its FORMATS",
                "products/e/plugin/CMakeLists.txt: E names no AAX_CATEGORY",
                (
                    "products/g/plugin/CMakeLists.txt: G is an effect filed as AAX_ePlugInCategory_SWGenerators, which is no "
                    "effect's category"
                ),
                (
                    "products/h/plugin/CMakeLists.txt: H is an instrument filed as AAX_ePlugInCategory_SWGenerators "
                    "AAX_ePlugInCategory_Effect, not AAX_ePlugInCategory_SWGenerators alone"
                ),
                "products/i/plugin/CMakeLists.txt: I is an effect filed as SWGenerators, which is no effect's category",
            ],
        )

    def test_tail_test_gaps_skip_tested_and_tailless_products(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/plugin/src/P.h": "double getTailLengthSeconds() const override { return 1.0; }",
                    "products/a/tests/plugin/T.cpp": "CHECK(proc.getTailLengthSeconds() >= measured);",
                    "products/b/plugin/src/P.h": "double getTailLengthSeconds() const override;",
                    "products/b/tests/plugin/T.cpp": "// getTailLengthSeconds() is not checked here",
                    "products/c/plugin/src/P.h": "// getTailLengthSeconds() const override",
                    "products/d/plugin/src/P.h": "double getTailLengthSeconds() const override { return 0.0; }",
                    "products/d/tests/engine/E.cpp": "CHECK(eng.tailSeconds(p, routes) >= measured);",
                },
            )
            gaps = repo_rules.tail_test_gaps(["a", "b", "c", "d"], set(files), root)
        self.assertEqual(gaps, ["b: no test under products/b/tests checks the tail it reports"])

    def test_every_effect_takes_a_mono_track_onto_a_stereo_output(self):
        gaps = repo_rules.mono_to_stereo_gaps(repo_rules.studio_products(), set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                "On a mono track an effect must still output stereo, or its width, spread, Left/Right and "
                "Mid/Side do nothing. Accept mono in, stereo out with `hba::host::isEffectLayoutSupported`, "
                "widen the input with `hba::host::MonoInputWidener` "
                "(`modules/plugin-host/include/hba/host/effect_buses.h`), and test it with "
                "`hba::host::playMonoToStereo` (`effect_bus_probe.h`):\n" + "\n".join(gaps)
            )

    def test_mono_to_stereo_gaps_skip_tested_effects_and_instruments(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/plugin/CMakeLists.txt": "AU_MAIN_TYPE kAudioUnitType_MusicEffect",
                    "products/a/tests/plugin/T.cpp": "const auto take = hba::host::playMonoToStereo(proc);",
                    "products/b/plugin/CMakeLists.txt": "AU_MAIN_TYPE kAudioUnitType_MusicEffect",
                    "products/b/tests/plugin/T.cpp": "// playMonoToStereo(proc) is not called here",
                    "products/c/plugin/CMakeLists.txt": "AU_MAIN_TYPE kAudioUnitType_MusicDevice",
                },
            )
            gaps = repo_rules.mono_to_stereo_gaps(["a", "b", "c"], set(files), root)
        self.assertEqual(gaps, ["b: no test under products/b/tests plays a mono track onto a stereo output"])

    def test_every_effect_meters_the_audio_passing_its_host_bypass(self):
        gaps = repo_rules.bypass_meter_gaps(repo_rules.studio_products(), set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                "While a host bypasses an effect its meters must follow the audio passing and its engine show "
                "at rest, not freeze or fall silent. In processBlockBypassed, after the dry delay, pass the "
                "block to `analysis.pushBypassed(left, right, numSamples, rest)` "
                "(`modules/plugin-host/include/hba/host/stereo_analysis_channel.h`) with the report the engine "
                "gives once emptied, or publish `hba::host::samplePeaks` of the block where the product keeps "
                "its own meters, and test it with `hba::host::meterBypassed` "
                "(`modules/plugin-host/testing/include/hba/host/bypass_meter_probe.h`):\n" + "\n".join(gaps)
            )

    def test_bypass_meter_gaps_skip_tested_effects_instruments_and_effects_without_a_bypass(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/plugin/CMakeLists.txt": "AU_MAIN_TYPE kAudioUnitType_MusicEffect",
                    "products/a/plugin/src/P.cpp": "void P::processBlockBypassed(Buffer& b) {}",
                    "products/a/tests/plugin/T.cpp": "const auto take = hba::host::meterBypassed<a::ui::Visuals>(*proc);",
                    "products/b/plugin/CMakeLists.txt": "AU_MAIN_TYPE kAudioUnitType_MusicEffect",
                    "products/b/plugin/src/P.cpp": "void P::processBlockBypassed(Buffer& b) {}",
                    "products/b/tests/plugin/T.cpp": "// meterBypassed(*proc) is not called here",
                    "products/c/plugin/CMakeLists.txt": "AU_MAIN_TYPE kAudioUnitType_MusicDevice",
                    "products/c/plugin/src/P.cpp": "void P::processBlockBypassed(Buffer& b) {}",
                    "products/d/CMakeLists.txt": "AU_MAIN_TYPE kAudioUnitType_MusicEffect",
                    "products/d/src/P.cpp": "// processBlockBypassed( is JUCE's default here",
                    "products/e/CMakeLists.txt": "AU_MAIN_TYPE kAudioUnitType_MusicEffect",
                    "products/e/src/P.cpp": "void P::processBlockBypassed(Buffer& b) {}",
                    "products/e/tests/T.cpp": "hba::host::meterBypassed(*proc, frame);",
                },
            )
            gaps = repo_rules.bypass_meter_gaps(["a", "b", "c", "d", "e"], set(files), root)
        self.assertEqual(gaps, ["b: no test under products/b/tests meters its host bypass"])

    def test_midi_learn_reserves_exactly_the_controllers_each_product_plays(self):
        gaps = repo_rules.played_controller_gaps(repo_rules.preset_products(), set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                "A controller a product plays itself (its MidiExpressionParser sink's onModWheel, onSustain "
                "or onTimbre with a body, a sustain-pedal test, getControllerNumber() == N, "
                "isControllerOfType(N)) is one MIDI learn "
                "must refuse, and one it refuses must be one the product plays. List exactly those in the "
                "`learn_` member of its PluginProcessor.h, with the constants of "
                f"{repo_rules.MIDI_LEARN_CORE} (add one there for a new controller), then match "
                "PLAYED_CCS in web/lib/manuals/kit.ts:\n" + "\n".join(gaps)
            )

    def test_controller_exemptions_follow_the_learn_table(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    repo_rules.MIDI_LEARN_CORE: "",
                    "products/a/plugin/src/PluginProcessor.h": "hba::host::MidiLearn learn_{*this, {}};",
                    "products/a/plugin/src/PluginProcessor.cpp": "if (msg.getControllerNumber() == 98) play();",
                },
            )
            for first in (96, 99):
                with self.subTest(first=first):
                    (root / repo_rules.MIDI_LEARN_CORE).write_text(f'reserveRange<{first}, 101>("sets an NRPN");')
                    gaps = repo_rules.played_controller_gaps(["a"], set(files), root)
                    self.assertEqual(bool(gaps), first > 98)

    def test_played_controller_gaps_read_the_sink_the_pedal_and_controller_numbers(self):
        core = (
            'reserveRange<0, 0>("selects a bank");\n'
            'inline const MidiLearn::Reserved kModWheelCc{1, "plays the Wheel source"};\n'
            'inline const MidiLearn::Reserved kSustainCc{64, "is the sustain pedal"};\n'
            'inline const MidiLearn::Reserved kSlideCc{74, "plays the Slide source"};\n'
        )
        sink = (
            "void onModWheel(float v) noexcept { engine.setModWheel(v); }\n"
            "void onSustain(bool) noexcept {}\n"
            "void onTimbre(float v) noexcept {\n    slide = v;\n}\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    repo_rules.MIDI_LEARN_CORE: core,
                    "products/a/plugin/src/PluginProcessor.h": "hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc}};",
                    "products/a/plugin/src/PluginProcessor.cpp": sink,
                    "products/b/plugin/src/PluginProcessor.h": "hba::host::MidiLearn learn_{*this,\n {hba::core::kSustainCc, hba::core::kSlideCc},\n"
                    ' {{"x", "y"}}};',
                    "products/b/plugin/src/PluginProcessor.cpp": "if (msg.isSustainPedalOn()) down = true;",
                    "products/c/plugin/src/PluginProcessor.cpp": "// learn_ is not here",
                    "products/d/src/PluginProcessor.h": "hba::host::MidiLearn learn_{*this, {hba::core::kModWheelCc}};",
                    "products/d/src/PluginProcessor.cpp": "if (msg.getControllerNumber() == 1) wheel = v; else if (msg.getControllerNumber() == 0) bank();",
                    "products/e/plugin/src/PluginProcessor.h": "hba::host::MidiLearn learn_{*this, {hba::core::kBogusCc}};",
                    "products/e/tests/T.cpp": "if (msg.getControllerNumber() == 7) {}",
                    "products/f/plugin/src/PluginProcessor.h": "hba::host::MidiLearn learn_{*this, {}};",
                    "products/f/core/src/Midi.cpp": "void onSustain(bool on) override { held = on; }",
                    "products/g/plugin/src/PluginProcessor.h": "hba::host::MidiLearn learn_{*this, {}};",
                    "products/g/plugin/src/PluginProcessor.cpp": "else if (msg.isControllerOfType(1)) wheel(v);",
                    "products/h/plugin/src/PluginProcessor.h": "hba::host::MidiLearn learn_{*this, {}};",
                    "products/h/plugin/src/PluginProcessor.cpp": "auto block = learn_.wheel(macro, routes, wheel);",
                },
            )
            gaps = repo_rules.played_controller_gaps(["a", "b", "c", "d", "e", "f", "g", "h"], set(files), root)
        self.assertEqual(
            gaps,
            [
                "a: plays CC 74 (products/a/plugin/src/PluginProcessor.cpp onTimbre) but learn_ does not reserve it",
                "b: learn_ reserves CC 74, which nothing in its MIDI handling plays",
                "c: no `hba::host::MidiLearn learn_{*this, {...}}` member in its plug-in sources",
                (
                    "e: products/e/plugin/src/PluginProcessor.h reserves kBogusCc, not a constant of "
                    f"{repo_rules.MIDI_LEARN_CORE}"
                ),
                "f: plays CC 64 (products/f/core/src/Midi.cpp onSustain) but learn_ does not reserve it",
                (
                    "g: plays CC 1 (products/g/plugin/src/PluginProcessor.cpp isControllerOfType(1)) but learn_ does not "
                    "reserve it"
                ),
                "h: plays CC 1 (products/h/plugin/src/PluginProcessor.cpp learn_.wheel) but learn_ does not reserve it",
            ],
        )

    def test_every_product_runs_the_shared_processor_tests(self):
        gaps = repo_rules.shared_processor_test_gaps(repo_rules.preset_products(), set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                "Each product's plug-in runs the shared processor tests in modules/plugin-host/tests: "
                "hba_product_tests in cmake/StudioProject.cmake builds each of them (keep every file in its "
                "add_executable) for a product made with hba_product_plugin; a product with its own test "
                "target adds each file to it:\n" + "\n".join(gaps)
            )

    def test_every_product_probes_its_on_render_its_mutate_and_its_wav(self):
        gaps = repo_rules.feature_probe_gaps(repo_rules.studio_products(), set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                "A product that offers ON RENDER bounces in its own tests with "
                "hba::host::compareRenderQuality and checks its session with checkRenderQualitySession "
                "(hba/host/render_quality_probe.h), on a sound its Quality changes; one that marks parameters "
                "for Mutate presses it in its own tests with hba::host::probeMutate (hba/host/mutate_probe.h), "
                "measured by its own render; one whose model has prepareWavBounce plays the mod wheel into its file "
                "with hba::host::probeWheelExport (hba/host/wheel_export_probe.h). List the test file in the "
                "product's tests/CMakeLists.txt:\n" + "\n".join(gaps)
            )

    def test_clap_tail_states_must_be_declared_and_each_must_run(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            build = "products/a/plugin/CMakeLists.txt"
            declaration = 'set_property(TARGET A PROPERTY HBA_CLAP_INFINITE_TAIL Hold=1 "Mode=Live FX,Freeze=1")'
            files = _write_tree(
                root,
                {
                    "products/a/engine/engine.cpp": "double Engine::tailSeconds() { return limits::infinity(); }",
                    build: "# " + declaration,
                },
            )
            self.assertEqual(len(repo_rules.feature_probe_gaps(["a"], set(files), root)), 1)
            (root / build).write_text(declaration)
            reached = {"clapInfinite Hold=1"}
            gaps = repo_rules.feature_probe_gaps(["a"], set(files), root, executed=reached)
            self.assertEqual(len(gaps), 1)
            self.assertIn("Mode=Live FX,Freeze=1", gaps[0])
            reached.add("clapInfinite Mode=Live FX,Freeze=1")
            self.assertEqual(repo_rules.feature_probe_gaps(["a"], set(files), root, executed=reached), [])

    def test_feature_probe_must_belong_to_a_discovered_executable(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            build = "products/a/tests/CMakeLists.txt"
            files = _write_tree(
                root,
                {
                    "products/a/core/src/params.cpp": "p.mutates(0.5f);",
                    "products/a/tests/plugin/MutateTests.cpp": "probeMutate(model, 16, 1.0f, level);",
                    build: "",
                },
            )
            for line, missing in (
                ("set(unused plugin/MutateTests.cpp)", True),
                ("add_executable(other plugin/MutateTests.cpp)", True),
                ("target_sources(t PRIVATE plugin/MutateTests.cpp.old)", True),
                ('target_sources(t PRIVATE "plugin/MutateTests.cpp")', False),
            ):
                with self.subTest(line=line):
                    (root / build).write_text(f"add_executable(t main.cpp)\n{line}\ncatch_discover_tests(t)")
                    gaps = repo_rules.feature_probe_gaps(["a"], set(files), root)
                    self.assertEqual(bool(gaps), missing)

    def test_feature_probe_requires_a_passing_test_that_reached_it(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/core/src/params.cpp": "p.mutates(0.5f);",
                    "products/a/tests/CMakeLists.txt": "add_executable(t probe.cpp)\ncatch_discover_tests(t)",
                    "products/a/tests/probe.cpp": "probeMutate(model, 16, 1.0f, level);",
                },
            )
            report = root / "junit.xml"
            marker = "<system-out>[hba-probe] probeMutate\n</system-out>"
            for output, missing in (
                ("", True),
                ("<skipped/>" + marker, True),
                ("<failure/>" + marker, True),
                (marker, False),
            ):
                with self.subTest(output=output):
                    report.write_text(f'<testsuite><testcase status="run">{output}</testcase></testsuite>')
                    gaps = repo_rules.feature_probe_gaps(
                        ["a"], set(files), root, executed=feature_probes.executed_probes(report)
                    )
                    self.assertEqual(bool(gaps), missing)
                    if missing:
                        self.assertIn("probeMutate", gaps[0])

    def test_feature_probe_gaps_name_each_probe_a_product_skips(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            offers = "hba::host::RenderQuality renderQuality{state.state, 3};"
            files = _write_tree(
                root,
                {
                    "products/a/plugin/src/PluginProcessor.h": offers,
                    "products/a/plugin/src/PluginModel.h": "void prepareWavBounce(bool force = false) override;",
                    "products/a/core/src/params.cpp": "p.mutates(0.5f);",
                    "products/a/tests/CMakeLists.txt": "add_executable(t plugin/PluginTests.cpp)\ncatch_discover_tests(t)\n"
                    "# plugin/MutateTests.cpp\n",
                    "products/a/tests/plugin/PluginTests.cpp": "compareRenderQuality(make, setup, 2, f0);\n"
                    "// checkRenderQualitySession(make, 2);",
                    "products/a/tests/plugin/MutateTests.cpp": "probeMutate(model, 16, 1.0f, level);",
                    "products/b/plugin/src/PluginProcessor.h": "// hba::host::RenderQuality renderQuality{tree, 3};",
                    "products/b/tests/plugin/PluginTests.cpp": "probeMutate(model, 16, 1.0f, level);",
                    "products/c/src/PluginProcessor.h": offers,
                    "products/c/tests/CMakeLists.txt": "add_executable(t plugin/PluginTests.cpp)\ncatch_discover_tests(t)",
                    "products/c/tests/plugin/PluginTests.cpp": "compareRenderQuality<Make>(make, s, 1, f);\n"
                    "checkRenderQualitySession(make, 1);",
                },
            )
            reached = {"compareRenderQuality", "checkRenderQualitySession"}
            self.assertEqual(len(repo_rules.feature_probe_gaps(["c"], set(files), root, executed=reached)), 1)
            reached.add("clapQuality")
            self.assertEqual(repo_rules.feature_probe_gaps(["c"], set(files), root, executed=reached), [])
            gaps = repo_rules.feature_probe_gaps(["a", "b", "c"], set(files), root)
        self.assertEqual(
            gaps,
            [
                "a: offers ON RENDER, but no test its tests/CMakeLists.txt builds calls checkRenderQualitySession",
                "a: offers Mutate, but no test its tests/CMakeLists.txt builds calls probeMutate",
                "a: offers a WAV to drag out, but no test its tests/CMakeLists.txt builds calls probeWheelExport",
            ],
        )

    def test_a_spec_that_sets_its_mutate_share_offers_mutate(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            built = "add_executable(t plugin/PluginTests.cpp)\ncatch_discover_tests(t)"
            files = _write_tree(
                root,
                {
                    "products/a/core/include/a/params.h": (
                        "constexpr ParamSpec hit(ParamSpec s, float share) {\n    s.mutate = share;\n    return s;\n}"
                    ),
                    "products/b/core/include/b/params.h": "ParamInfo info{.mutate = 0.25f};",
                    "products/c/core/include/c/params.h": (
                        "ParamInfo info{.mutate = 0.0f};\nbool kept = p.mutate == x;\n"
                        "float mutate = 0.2f;\nq.mutate = 0;"
                    ),
                    "products/d/core/include/d/params.h": "s.mutate = 0.05f;",
                    **{f"products/{slug}/tests/CMakeLists.txt": built for slug in "abcd"},
                    **{f"products/{slug}/tests/plugin/PluginTests.cpp": 'TEST_CASE("x") {}' for slug in "abc"},
                    "products/d/tests/plugin/PluginTests.cpp": "probeMutate(model, 6, 1.0f, level);",
                },
            )
            gaps = repo_rules.feature_probe_gaps(["a", "b", "c", "d"], set(files), root)
        self.assertEqual(
            gaps,
            [
                "a: offers Mutate, but no test its tests/CMakeLists.txt builds calls probeMutate",
                "b: offers Mutate, but no test its tests/CMakeLists.txt builds calls probeMutate",
            ],
        )

    def test_parameters_are_read_through_their_own_value(self):
        gaps = repo_rules.apvts_copy_read_gaps(set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                "A learned MIDI controller sets a parameter's own value on the audio thread "
                "(hba/host/midi_learn.h); APVTS's copy (getRawParameterValue, getParameterAsValue) catches up "
                "only when the host is told, on the message thread, so an engine reading it hears the move up "
                "to a timer tick late and a preset saved from it misses it. Read a parameter through "
                "hba::host::ParameterReadout or ParameterSnapshotter (hba/host/parameters.h). A read that must "
                "stay goes in APVTS_COPY_READS_ALLOWED in factory/quality/repo_rules.py, counted, with its "
                "reason:\n" + "\n".join(gaps)
            )

    def test_apvts_copy_read_gaps_count_each_file_against_its_allowance(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/plugin/src/Engine.cpp": 'gain = state.getRawParameterValue("gain")->load();',
                    "products/a/plugin/src/Ok.cpp": '// getRawParameterValue("gain") is APVTS\'s copy\n'
                    'read = hba::host::ParameterReadout(state, "gain");',
                    "products/a/tests/T.cpp": 'CHECK(state.getRawParameterValue("gain")->load() == 1.0f);',
                    "modules/m/src/Bound.cpp": 'auto v = state.getParameterAsValue ("mix");',
                    "products/livecut-redux/src/PluginProcessor.cpp": "\n".join(
                        f"p{i} = state.getRawParameterValue(k{i});" for i in range(2)
                    ),
                },
            )
            gaps = repo_rules.apvts_copy_read_gaps(set(files), root)
        self.assertEqual(
            gaps,
            [
                "modules/m/src/Bound.cpp: 1 read(s) of APVTS's copy (getRawParameterValue, getParameterAsValue)",
                (
                    "modules/plugin-host/include/hba/host/parameters.h: APVTS_COPY_READS_ALLOWED allows 1 read(s), it has "
                    "0; lower the count, or drop the entry"
                ),
                "products/a/plugin/src/Engine.cpp: 1 read(s) of APVTS's copy (getRawParameterValue, getParameterAsValue)",
                (
                    "products/livecut-redux/src/PluginProcessor.cpp: 2 read(s) of APVTS's copy (getRawParameterValue, "
                    "getParameterAsValue), 1 allowed"
                ),
            ],
        )

    def test_shared_processor_test_gaps_name_each_file_left_out(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    repo_rules.STUDIO_PROJECT_CMAKE: "macro(hba_product_tests ns)\n"
                    '    add_executable(hba_program_tests "${R}/modules/plugin-host/tests/ProgramListTests.cpp"\n'
                    '        # "${R}/modules/plugin-host/tests/AboutTests.cpp"\n'
                    '        "${R}/modules/plugin-host/tests/MidiLearnTests.cpp"\n'
                    '        "${R}/modules/plugin-host/tests/HostFormatTests.cpp"\n'
                    '        "${R}/modules/plugin-host/tests/UndoTests.cpp")\n'
                    "endmacro()\n"
                    "# modules/plugin-host/tests/AboutTests.cpp\n",
                    "products/a/CMakeLists.txt": "hba_product_plugin(A)\nhba_product_tests(A)\n",
                    "products/b/CMakeLists.txt": "add_executable(BTests\n    t.cpp\n"
                    '    "${R}/modules/plugin-host/tests/MidiLearnTests.cpp")\n'
                    "# modules/plugin-host/tests/AboutTests.cpp\n",
                },
            )
            gaps = repo_rules.shared_processor_test_gaps(["a", "b"], set(files), root)
        self.assertEqual(
            gaps,
            [
                (
                    f"a: hba_product_tests in {repo_rules.STUDIO_PROJECT_CMAKE} does not build "
                    "modules/plugin-host/tests/AboutTests.cpp"
                ),
                "b: no test target builds modules/plugin-host/tests/ProgramListTests.cpp",
                "b: no test target builds modules/plugin-host/tests/AboutTests.cpp",
                "b: no test target builds modules/plugin-host/tests/HostFormatTests.cpp",
                "b: no test target builds modules/plugin-host/tests/UndoTests.cpp",
            ],
        )

    def test_modules_that_list_their_headers_list_every_one(self):
        gaps = repo_rules.unlisted_module_headers(set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                "A module whose CMakeLists.txt names its headers in target_sources names every header it ships "
                "under include/, so an IDE's project shows it. Add each one:\n" + "\n".join(gaps)
            )

    def test_unlisted_module_headers_skip_modules_that_list_none(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "modules/a/CMakeLists.txt": 'target_sources(a INTERFACE "${D}/include/hba/a/one.h")\n'
                    "# include/hba/a/two.h\n",
                    "modules/a/include/hba/a/one.h": "",
                    "modules/a/include/hba/a/two.h": "",
                    "modules/a/include/hba/a/third_party/x.h": "",
                    "modules/b/CMakeLists.txt": "add_library(b INTERFACE)\n",
                    "modules/b/include/hba/b/one.h": "",
                },
            )
            gaps = repo_rules.unlisted_module_headers(set(files), root)
        self.assertEqual(gaps, ["modules/a/include/hba/a/two.h: not in modules/a/CMakeLists.txt"])

    def test_the_headers_every_editor_source_reads_leave_out_the_json_library(self):
        hits = repo_rules.json_in_light_headers(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Every editor source reads these headers, and the JSON library adds about a second to compiling each. "
                "Include hba/core/user_library_types.h or renamed_name.h, and the codecs only where they are used:\n"
                + "\n".join(hits)
            )

    def test_json_in_light_headers_follows_includes(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "modules/visage-ui/include/hba/kit/model.h": "#include <hba/core/library.h>\n",
                    "modules/core/include/hba/core/library.h": "#include <hba/core/codec.h>\n#include <string>\n",
                    "modules/core/include/hba/core/codec.h": "#include <nlohmann/json.hpp>\n",
                    "products/p/core/include/p/renamed.h": '#include "p/names.h"\n',
                    "products/p/core/include/p/names.h": "",
                    "products/p/core/include/p/preset.h": "#include <hba/core/codec.h>\n",
                },
            )
            hits = repo_rules.json_in_light_headers(files, root)
        self.assertEqual(
            hits, ["modules/visage-ui/include/hba/kit/model.h: through modules/core/include/hba/core/codec.h"]
        )

    def test_test_probes_stay_off_the_shipped_include_path(self):
        hits = repo_rules.shipped_probe_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "A test probe belongs in modules/plugin-host/testing/include/hba/host/, which only tests reach "
                "(they link hba_plugin_host_testing), not on a module's shipped include path:\n" + "\n".join(hits)
            )

    def test_shipped_probe_hits_find_probes_under_include(self):
        self.assertEqual(
            repo_rules.shipped_probe_hits(
                [
                    "modules/plugin-host/include/hba/host/mutate_probe.h",
                    "modules/plugin-host/core/include/hba/host/latency_probe.h",
                    "modules/plugin-host/testing/include/hba/host/mutate_probe.h",
                    "modules/dsp/include/hba/dsp/probe.h",
                ]
            ),
            [
                "modules/plugin-host/core/include/hba/host/latency_probe.h",
                "modules/plugin-host/include/hba/host/mutate_probe.h",
            ],
        )

    def test_products_link_no_shared_target_twice(self):
        hits = repo_rules.redundant_link_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Drop the second name: hba_studio_kit links hba_visage_ui, and hba_plugin_host_headers links "
                "hba_studio_ui (products/cutline/ui/CMakeLists.txt links the kit alone):\n" + "\n".join(hits)
            )

    def test_redundant_link_hits_read_one_link_at_a_time(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/ui/CMakeLists.txt": "target_link_libraries(a_ui PUBLIC a_core hba_visage_ui\n"
                    "    hba_studio_kit PRIVATE visage)\n",
                    "products/a/plugin/CMakeLists.txt": "target_link_libraries(A PRIVATE hba_plugin_host PUBLIC\n"
                    "    hba_studio_ui hba_plugin_host_headers)\n"
                    "target_link_libraries(B PUBLIC hba_studio_ui)\n"
                    "# target_link_libraries(C hba_studio_kit hba_visage_ui)\n",
                    "products/b/ui/CMakeLists.txt": "target_link_libraries(b_ui PUBLIC hba_studio_kit)\n"
                    "target_link_libraries(b_x PUBLIC hba_visage_ui)\n",
                },
            )
            hits = repo_rules.redundant_link_hits(files, root)
        self.assertEqual(
            hits,
            [
                "products/a/plugin/CMakeLists.txt: A links hba_studio_ui beside hba_plugin_host_headers, which brings it in",
                "products/a/ui/CMakeLists.txt: a_ui links hba_visage_ui beside hba_studio_kit, which brings it in",
            ],
        )

    def test_editors_do_not_own_history(self):
        hits = repo_rules.editor_history_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "The processor owns `hba::core::History` so undo/redo and A/B survive closing the editor; "
                "do not put `hba/core/history.h` or `core::History` in UI or editor sources:\n" + "\n".join(hits)
            )

    def test_host_parameter_layout_and_parsers(self):
        gaps = repo_rules.host_parameter_gaps(repo_rules.preset_products(), set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                "Every product must put automatable `macro1`..`macro8` first, pass `parseValue` to "
                "`hba::host::makeParameterLayout`, and test `isAutomatable()` + `getValueForText()`:\n"
                + "\n".join(gaps)
            )

    def test_host_parameter_gaps_read_every_layout_call(self):
        tests = 'CHECK(p->isAutomatable()); CHECK(p->getValueForText("1") > 0.0f);'
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/plugin/src/PluginProcessor.cpp": 'state(*this, nullptr, "A", hba::host::makeParameterLayout(kParams))',
                    "products/a/tests/plugin/PluginTests.cpp": tests,
                    "products/b/plugin/src/PluginProcessor.cpp": "hba::host::makeParameterLayout(kParams, range, [](auto& s, float v) { return format(s, v); })",
                    "products/b/tests/plugin/PluginTests.cpp": tests,
                    "products/c/src/Parameters.cpp": "hba::host::makeParameterLayout(kParams, range, format, nullptr)",
                    "products/c/tests/PluginTests.cpp": tests,
                    "products/d/plugin/src/PluginProcessor.cpp": "// the layout is not here",
                    "products/d/tests/plugin/PluginTests.cpp": tests + " hba::host::makeParameterLayout(kParams)",
                    "products/e/src/Parameters.cpp": "hba::host::makeParameterLayout(kParams, range, format, parse)",
                    "products/e/tests/PluginTests.cpp": tests,
                },
            )
            gaps = repo_rules.host_parameter_gaps(["a", "b", "c", "d", "e"], set(files), root)
        self.assertEqual(
            gaps,
            [
                (
                    "products/b/plugin/src/PluginProcessor.cpp: makeParameterLayout must pass a parseValue function for "
                    "host-typed values"
                ),
                "products/c/src/Parameters.cpp: makeParameterLayout must pass a parseValue function for host-typed values",
                "d: no plug-in source calls hba::host::makeParameterLayout",
            ],
        )

    def test_host_parameter_gaps_count_the_shared_suite_only_where_a_product_builds_it(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = {
                "cmake/StudioProject.cmake": 'add_executable(hba_program_tests "${R}/modules/plugin-host/tests/'
                'HostFormatTests.cpp")',
                "modules/plugin-host/tests/HostFormatTests.cpp": "p->isAutomatable(); p->getValueForText(t);",
                "products/a/CMakeLists.txt": "hba_product_tests(A)",
                "products/a/plugin/src/Parameters.cpp": "hba::host::makeParameterLayout(a, b, c, parse);",
                "products/b/CMakeLists.txt": "add_subdirectory(tests)  # not hba_product_tests(B)\n"
                "# hba_product_tests(B)",
                "products/b/plugin/src/Parameters.cpp": "hba::host::makeParameterLayout(a, b, c, parse);",
            }
            for name, text in files.items():
                (root / name).parent.mkdir(parents=True, exist_ok=True)
                (root / name).write_text(text)
            gaps = repo_rules.host_parameter_gaps(["a", "b"], set(files), root)
        self.assertEqual(
            gaps,
            [
                "b: no plugin test checks isAutomatable() (host automation contract)",
                "b: no plugin test checks getValueForText() (host-typed values)",
            ],
        )

    def test_every_product_has_at_least_16_mod_slots_and_valid_factory_macros(self):
        slugs = repo_rules.preset_products()
        files = set(repo_rules.tracked_files())
        capacities, cap_gaps = repo_rules.mod_slot_capacities(slugs, files)
        if cap_gaps:
            self.fail(
                "Every product must declare `kModSlotCount >= 16` in `products/<slug>/core/`:\n" + "\n".join(cap_gaps)
            )
        preset_gaps = repo_rules.preset_macro_gaps(slugs, files, capacities)
        if preset_gaps:
            self.fail(
                "Factory presets must name eight single capitalised words (<= 9 chars), keep routed macros "
                "at 0, open pad axes at their declared positions, and leave at least 3 of 16 (or 4 of 32) matrix slots free:\n"
                + "\n".join(preset_gaps)
            )

    def test_the_macro_rule_finds_each_way_a_preset_breaks_it(self):
        names = ["Bite", "Air", "Width", "Drive", "Sub", "Move", "Space", "Tone"]

        def preset(**changes):
            return json.dumps({"macroNames": names, "params": {}, "modMatrix": [], **changes})

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/presets/00-good.json": preset(modMatrix=[{"source": "Macro 1"}] * 13),
                    "products/a/presets/01-few-names.json": preset(macroNames=names[:7]),
                    "products/a/presets/02-long-name.json": preset(macroNames=["Two Words", *names[1:]]),
                    "products/a/presets/03-raised.json": preset(params={"macro3": 0.5}),
                    "products/a/presets/04-full.json": preset(modMatrix=[{"source": "LFO 1"}] * 14),
                    "products/a/presets/05-broken.json": "{",
                    "products/a/presets/notes.txt": "{",
                    "products/pads/tools/pad_axes.json": json.dumps({"00-pad": [0.5], "01-routed": [0.5]}),
                    "products/pads/presets/00-pad.json": preset(params={"macro1": 0.5}),
                    "products/pads/presets/01-routed.json": preset(
                        params={"macro1": 0.25}, modMatrix=[{"source": "Macro 1"}]
                    ),
                },
            )
            gaps = repo_rules.preset_macro_gaps(("a", "pads"), files, {"a": 16, "pads": 32}, root)
            broken = gaps.pop(4)
            self.assertIn("products/a/presets/05-broken.json: invalid JSON", broken)
            self.assertEqual(
                gaps,
                [
                    "products/a/presets/01-few-names.json: macroNames must list 8 names",
                    (
                        "products/a/presets/02-long-name.json: macro name 'Two Words' must be one capitalised word of "
                        "at most 9 chars"
                    ),
                    "products/a/presets/03-raised.json: macro3 must open at 0",
                    "products/a/presets/04-full.json: 14 routes in a 16-slot matrix leaves fewer than 3 free",
                    "products/pads/presets/01-routed.json: macro1 must open at 0.5",
                    (
                        "products/pads/presets/01-routed.json: macro1 drives a pad directly and cannot also have a "
                        "factory route"
                    ),
                ],
            )

    def test_factory_choice_indices_do_not_need_clamping(self):
        files = repo_rules.tracked_files()
        gaps = []
        for slug in repo_rules.preset_products():
            root = f"products/{slug}/"
            reference = repo_rules.ROOT / root / "docs/parameters.json"
            params = json.loads(repo_rules.read(reference))["parameters"]
            counts = {p["id"]: len(p["choices"]) for p in params if p["kind"] == "choice"}
            for path in files:
                if not path.startswith(root + "presets/") or not path.endswith(".json"):
                    continue
                preset = json.loads(repo_rules.read(repo_rules.ROOT / path))
                for key, value in preset.get("params", preset).items():
                    if key in counts and type(value) in (int, float) and value not in range(counts[key]):
                        gaps.append(f"{path}: {key} is {value}, use an index from 0 to {counts[key] - 1}")
        if gaps:
            self.fail("\n".join(gaps))

    def test_factory_routes_use_modulators_that_run(self):
        hits = repo_rules.idle_modulator_routes(repo_rules.preset_products())
        if hits:
            self.fail(
                "A Motion modulator that is off sends nothing, so the route does nothing and a macro that opens the "
                "modulator does nothing either. Turn the modulator on, at zero depth where a macro opens it, or drop "
                "the route, in the script that builds the preset too:\n" + "\n".join(hits)
            )

    def test_a_route_from_through_or_into_an_idle_modulator_is_named(self):
        table = {
            "parameters": [
                {"id": "mod1On", "kind": "toggle", "default": "On"},
                {"id": "mod2On", "kind": "toggle", "default": "Off"},
                {"id": "mod1Depth", "kind": "continuous", "default": "100%"},
            ]
        }
        routes = [
            {"source": "Mod 1", "dest": "cutoff"},
            {"source": "Mod 2", "dest": "cutoff"},
            {"source": "Velocity", "dest": "mix", "via": "Mod 2"},
            {"source": "Macro 1", "dest": "mod1Depth"},
            {"source": "Mod Env", "dest": "cutoff"},
            {"source": "ModWheel", "dest": "cutoff"},
        ]
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(
                root,
                {
                    "products/a/docs/parameters.json": json.dumps(table),
                    "products/a/presets/default.json": json.dumps({"params": {}, "modMatrix": routes}),
                    "products/a/presets/off.json": json.dumps({"mod1On": False, "mod2On": True, "modMatrix": routes}),
                },
            )
            self.assertEqual(
                repo_rules.idle_modulator_routes(("a",), root),
                [
                    "products/a/presets/default.json: Mod 2 to cutoff, but mod2On is off",
                    "products/a/presets/default.json: Velocity to mix, but mod2On is off",
                    "products/a/presets/off.json: Mod 1 to cutoff, but mod1On is off",
                    "products/a/presets/off.json: Macro 1 to mod1Depth, but mod1On is off",
                ],
            )

    def test_factory_presets_hold_each_route_once(self):
        hits = repo_rules.repeated_routes(repo_rules.preset_products())
        if hits:
            self.fail(
                "These routes share a source, destination, via and response map, and their amounts fit in one. Fold "
                "them into one route with the summed amount, in the script that builds the preset too:\n"
                + "\n".join(hits)
            )

    def test_a_repeated_route_is_named_where_one_slot_would_hold_it(self):
        bend = [[0.0, 0.0, 0.0, "line"], [1.0, 0.5, 0.0, "line"]]
        routes = [
            {"source": "Mod 1", "dest": "cutoff", "amount": 0.4},
            {"source": "Mod 1", "dest": "cutoff", "amount": 0.5, "map": []},
            {"source": "Mod 1", "dest": "cutoff", "amount": 0.1, "map": bend},
            {"source": "Mod 1", "dest": "cutoff", "amount": 0.1, "via": "Velocity"},
            {"source": "Mod 1", "dest": "mix", "amount": 0.1},
            {"source": "Mod 2", "dest": "cutoff", "amount": 0.7, "via": "Env"},
            {"source": "Mod 2", "dest": "cutoff", "amount": -0.7, "via": "Env"},
            {"source": "Mod 3", "dest": "cutoff", "amount": -1.0},
            {"source": "Mod 3", "dest": "cutoff", "amount": -1.0},
        ]
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(
                root,
                {
                    "products/a/presets/none.json": "{}",
                    "products/a/presets/twice.json": json.dumps({"modMatrix": routes}),
                },
            )
            self.assertEqual(
                repo_rules.repeated_routes(("a",), root),
                [
                    "products/a/presets/twice.json: Mod 1 to cutoff, 2 times, 0.9 in all",
                    "products/a/presets/twice.json: Mod 2 to cutoff via Env, 2 times, 0 in all",
                ],
            )

    def test_assign_macros_tables_match_presets(self):
        failures = repo_rules.assign_macros_failures(repo_rules.studio_products(), set(repo_rules.tracked_files()))
        if failures:
            self.fail(
                "Run `python3 products/<slug>/tools/assign_macros.py --rewrite` after changing factory presets "
                "so presets and the macros table agree:\n" + "\n".join(failures)
            )

    def test_a_macros_script_that_fails_is_reported_with_its_first_lines(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            check = "import sys\nassert sys.argv[1:] == ['--check']\n"
            files = _write_tree(
                root,
                {
                    "products/good/tools/assign_macros.py": check,
                    "products/bad/tools/assign_macros.py": check + "sys.exit('one\\ntwo\\nthree\\nfour')\n",
                    "products/none/tools/other.py": "raise SystemExit(1)\n",
                },
            )
            self.assertEqual(
                repo_rules.assign_macros_failures(("good", "bad", "none"), files, root),
                ["products/bad/tools/assign_macros.py --check failed: one | two | three"],
            )

    def test_a_builder_that_writes_another_bank_or_fails_is_named(self):
        builder = (
            "import pathlib\n"
            "PRESETS_DIR = pathlib.Path()\n"
            "def main():\n"
            "    for name in ('same', 'changed', 'extra'):\n"
            "        (PRESETS_DIR / f'{name}.json').write_text(name)\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(
                root,
                {
                    "products/a/tools/build_presets.py": builder,
                    "products/a/presets/same.json": "same",
                    "products/a/presets/changed.json": "edited by hand",
                    "products/a/presets/shipped.json": "never built",
                    "products/b/tools/build_presets.py": "raise SystemExit('no recipe')\n",
                    "products/b/presets/one.json": "{}",
                },
            )
            self.assertEqual(
                repo_rules.preset_builder_failures(("a", "b"), root),
                [
                    "products/a/presets/changed.json: built differently",
                    "products/a/presets/extra.json: built differently",
                    "products/a/presets/shipped.json: not built",
                    "b: no recipe",
                ],
            )

    def test_preset_builders_write_the_shipped_bank(self):
        failures = repo_rules.preset_builder_failures(("hatflux", "varactor"))
        if failures:
            self.fail(
                "`tools/build_presets.py` replaces the whole bank, so it must hold every preset that ships. Put the "
                "change in the builder, then run it:\n" + "\n".join(failures[:12])
            )

    def test_no_unguarded_windows_crt_calls(self):
        hits = repo_rules.windows_crt_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "MSVC treats `getenv` and `sscanf` as errors. Use `juce::SystemStats::getEnvironmentVariable` "
                "(or guard `_dupenv_s` under `#if defined(_WIN32)`) and `std::from_chars`:\n" + "\n".join(hits)
            )

    def test_products_start_testing_through_the_shared_macro(self):
        hits = repo_rules.product_enable_testing_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Start a product's tests with hba_product_tests(<NS>), or hba_enable_catch2_tests() where the "
                "product declares its test targets itself, never enable_testing() by hand: the macro also "
                "plays every CLAP the product builds in the studio's CLAP host "
                "(modules/plugin-host/testing/clap_probe.cpp):\n" + "\n".join(hits)
            )

    def test_juce_starts_only_through_a_local_scoped_initialiser(self):
        hits = repo_rules.juce_initialiser_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Start JUCE with `const juce::ScopedJuceInitialiser_GUI gui;` declared without `static`, in the "
                "test case that needs the message thread. JUCE counts those, so one ending never shuts JUCE down "
                "under another. A static one shuts JUCE down at exit after statics it needs and aborts the "
                "test binary; initialiseJuce_GUI and shutdownJuce_GUI are not counted, so a scoped one ending "
                "leaves the next test with no message thread:\n" + "\n".join(hits)
            )

    def test_nothing_beside_juce_is_named_near_or_far(self):
        hits = repo_rules.windows_macro_name_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "`near` and `far` are empty macros in <windows.h>, which JUCE includes, so a variable or lambda "
                "with either name compiles on macOS and Linux and fails on Windows, which only the merge queue "
                "builds. Give it another name:\n" + "\n".join(hits)
            )

    def test_kindred_keeps_its_library_and_pin_beside_its_kits(self):
        self.assertIn("kindred", repo_rules.preset_products())
        tests = repo_rules.read(repo_rules.ROOT / "products/kindred/tests/Tests.cpp")
        self.assertIn("PROCESSOR_STATE", tests)
        self.assertIn("PIN_RECALL", tests)

    def test_composers_save_scores_without_preset_banks(self):
        for slug in set(repo_rules.studio_products()) - set(repo_rules.preset_products()):
            item = repo_rules.catalog.products()[slug]
            self.assertEqual((item["kind"], item["tier"]), ("composer", "free"))
            root = repo_rules.ROOT / "products" / slug
            self.assertFalse((root / "presets").exists())
            self.assertIn("PROCESSOR_STATE", repo_rules.read(root / "tests/Tests.cpp"))

    def test_network_is_confined_to_afterbar_requests(self):
        hits = repo_rules.network_code_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Outside Afterbar’s two OpenAI transports and Stage's link to its own app on this computer "
                "(repo_rules.LOOPBACK_FILES), no URL streams, downloads, sockets or HTTP clients in "
                "`products/` or `modules/`, and every JUCE target keeps `JUCE_USE_CURL=0` and "
                "`JUCE_WEB_BROWSER=0`. The one thing allowed is opening a page in the player's browser "
                "(`juce::HyperlinkButton`, `juce::URL::launchInDefaultBrowser`), as the About page's links "
                "do (`modules/plugin-host/include/hba/host/about_page.h`):\n" + "\n".join(hits)
            )

    def test_no_visage_on_resize_overwrite(self):
        hits = repo_rules.visage_on_resize_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "`frame.onResize() = f` replaces Visage's built-in resize handler. Override `resized()` or "
                "chain with `+=` instead:\n" + "\n".join(hits)
            )

    def test_no_request_keyboard_focus_in_mouse_down(self):
        hits = repo_rules.focus_in_mouse_down_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Do not call `requestKeyboardFocus()` inside `mouseDown`: Visage already focuses a clicked "
                "frame that accepts keystrokes and records it as a click:\n" + "\n".join(hits)
            )

    def test_quality_labels_and_measured_claims(self):
        quality_hits = repo_rules.quality_label_hits(repo_rules.studio_products())
        if quality_hits:
            self.fail(
                "Quality choices must name the factor or mode they run, never 'Live' or 'HQ':\n"
                + "\n".join(quality_hits)
            )
        claim_hits, stale = repo_rules.measured_claim_hits(repo_rules.tracked_files())
        if claim_hits:
            self.fail(
                "Do not claim 'analog', 'zero latency', 'true peak', 'linear phase' or 'bit-perfect' in UI, "
                "README or About text unless a test measures it (and add the verified snippet to "
                "`MEASURED_CLAIMS` in `factory/quality/repo_rules.py`):\n" + "\n".join(claim_hits)
            )
        if stale:
            self.fail(
                "Remove obsolete entries from `MEASURED_CLAIMS` in `factory/quality/repo_rules.py`:\n"
                + "\n".join(stale)
            )

    def test_every_product_saves_presets_the_shared_way(self):
        gaps = repo_rules.preset_save_gaps(repo_rules.preset_products(), set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                "Save presets the one shared way: `Presets` is `hba::host::StudioPresetBank<PresetTraits>` "
                "(`modules/plugin-host/include/hba/host/studio_preset_bank.h`) and `PluginModel` derives from "
                "`hba::host::StudioPluginModel` (`studio_plugin_model.h`), or, for a bank not yet on them, "
                "`Presets::save(name, replace)` returns `hba::host::writeUserPreset(userDirectory(), ...)` and "
                "`PluginModel::savePreset()` calls `saveDialog_.open(...)` on an `hba::host::PresetSaveDialog` "
                "member (`preset_save.h`); no FileChooser, no replaceWithText:\n" + "\n".join(gaps)
            )

    def test_every_product_lists_its_factory_presets_as_programs(self):
        slugs = repo_rules.studio_products()
        gaps = repo_rules.program_list_gaps(slugs, set(repo_rules.tracked_files()))
        if gaps:
            self.fail(
                "List every factory preset in the product's `presets/programs.txt`, one file name a line, each "
                "once and under a name no other preset carries; add a new preset's line at the end. Answer "
                "the host's program calls from `hba::host::HostPrograms programs{*this, presets};` "
                "(`modules/plugin-host/include/hba/host/host_programs.h`):\n" + "\n".join(gaps)
            )
        changes = repo_rules.program_order_changes(slugs)
        if changes:
            self.fail(
                "A host keeps a program by its number: keep every line `origin/main`'s `programs.txt` has at "
                "its place, and add new presets after them. A factory preset's file may be renamed: change its "
                "line where it is. A factory preset on `origin/main` is never removed, as that renumbers every "
                "program after it: to retire one, keep its file and line and rework the preset.\n" + "\n".join(changes)
            )

    def test_product_tools_answer_help_without_running(self):
        hits = repo_rules.tools_deaf_to_help(repo_rules.tracked_files())
        if hits:
            self.fail(
                "`--help` runs these scripts, and a preset builder then rewrites the whole bank. Read the command line "
                "before doing anything, even for a script with no options: "
                "`argparse.ArgumentParser(description=__doc__).parse_args()`.\n" + "\n".join(hits)
            )

    def test_product_hues_stay_clear_of_alert_red(self):
        hits = repo_rules.alert_hue_hits(repo_rules.studio_products(), set(repo_rules.tracked_files()))
        if hits:
            self.fail(
                "Keep each product's `kHue` in `ui/src/theme.h` clear of the kit's alert red (28 deg):\n"
                + "\n".join(hits)
            )

    def test_kit_motion_and_envelope_ordering(self):
        hits = repo_rules.kit_ordering_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Call `addMotionValues` before `addMotion` (with `addMotion` last so its browser draws over "
                "the page), and call `envelopeZone` before chaining onto `onLayout`:\n" + "\n".join(hits)
            )

    def test_every_station_page_says_what_it_is_for(self):
        hits, stale = repo_rules.role_line_gaps(repo_rules.tracked_files())
        if hits:
            self.fail(
                'Give each page outside the Motion tab a role line: call `p.setRole("...")` with one plain '
                "sentence on what the page is for, true to the DSP and the web manual "
                "(`modules/visage-ui/include/hba/kit/page.h`). Check it at the design size and at 70 %; if the "
                "left column has no room, add the page to `ROLE_LINE_EXEMPT` in "
                "`factory/quality/repo_rules.py`:\n" + "\n".join(hits)
            )
        if stale:
            self.fail(
                "Remove obsolete entries from `ROLE_LINE_EXEMPT` in `factory/quality/repo_rules.py`:\n"
                + "\n".join(stale)
            )

    def test_cross_product_audit_guards(self):
        files = repo_rules.tracked_files()
        drag_hits = repo_rules.x11_drag_release_hits(files)
        if drag_hits:
            self.fail(
                "Use `hba::host::dragExternalFile` for file drag-outs, and call "
                "`hba::ui::releasePointerForFileDrag` before starting one from a custom `mouseDrag`:\n"
                + "\n".join(drag_hits)
            )
        fnv_hits = repo_rules.mangled_fnv_hits(files)
        if fnv_hits:
            self.fail(
                "Use `hba::core::Fnv1a` (`modules/core/include/hba/core/hash.h`), not the truncated "
                "1469598103934665603 FNV-1a offset:\n" + "\n".join(fnv_hits)
            )


class EngineeringRulePrecisionTests(unittest.TestCase):
    def test_product_warning_gaps_catches_missing_warnings_and_skips_interface(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/CMakeLists.txt": (
                        "add_library(a_hdr INTERFACE)\n"
                        "add_library(a_alias ALIAS a_core)\n"
                        "add_library(a_core STATIC a.cpp)\n"
                        "target_link_libraries(a_core PRIVATE a_warnings)\n"
                        "add_executable(a_tool tool.cpp)\n"
                        "target_link_libraries(a_tool PRIVATE a_core)\n"
                    ),
                    "products/a/plugin/CMakeLists.txt": (
                        "juce_add_plugin(A\n    FORMATS AU VST3)\n"
                        "target_link_libraries(A PRIVATE a_core a_warnings)\n"
                        "juce_add_plugin(Bare FORMATS VST3)\n"
                        "target_link_libraries(Bare PRIVATE a_core)\n"
                    ),
                },
            )
            self.assertEqual(
                repo_rules.product_warning_gaps(files, root),
                [
                    "products/a/CMakeLists.txt: target a_tool does not link <ns>_warnings",
                    "products/a/plugin/CMakeLists.txt: target Bare does not link <ns>_warnings",
                ],
            )

    def test_realtime_exclusions_belong_to_the_target(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            tract = "products/tract-form/tests/CMakeLists.txt"
            livecut = "products/livecut-redux/tests/CMakeLists.txt"
            files = _write_tree(
                root,
                {
                    tract: (
                        'hba_realtime_suite(tf_engine_tests "~[benchmark]~[presets]")\n'
                        'catch_discover_tests(tf_engine_tests TEST_SPEC "[benchmark]" PROPERTIES RUN_SERIAL TRUE)\n'
                        'hba_realtime_suite(other "~[benchmark]")\n'
                    ),
                    livecut: (
                        'hba_realtime_suite(LivecutEngineTests "~[core]~[presets]")\n'
                        'hba_realtime_suite(other "~[core]")\n'
                    ),
                },
            )
            self.assertEqual(
                repo_rules.realtime_suite_gaps(files, root),
                [
                    f"{livecut}: other cannot exclude [core] from RealtimeSanitizer",
                    f"{tract}: tf_engine_tests cannot exclude [presets] from RealtimeSanitizer",
                    f"{tract}: other cannot exclude [benchmark] from RealtimeSanitizer",
                ],
            )

    def test_realtime_suite_gaps_catch_a_tag_required_or_left_out_and_code_compiled_out(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/tests/CMakeLists.txt": (
                        "if(HBA_RTSAN)\n"
                        '    hba_realtime_suite(a_engine_tests "[engine]~[timing]~[slow]")\n'
                        '    # hba_realtime_suite(a_engine_tests "[engine]~[sweep]")\n'
                        "endif()\n"
                    ),
                    "products/livecut-redux/tests/CMakeLists.txt": (
                        'hba_realtime_suite(LivecutEngineTests "~[core]~[presets]")\n'
                    ),
                    "products/c/tests/CMakeLists.txt": "hba_realtime_suite(c_engine_tests)\n",
                    "products/d/tests/CMakeLists.txt": 'hba_realtime_suite(d_engine_tests "*")\n',
                    "products/e/tests/engine/CMakeLists.txt": (
                        'hba_realtime_suite(\n    e_engine_tests "~[timing]Every tempo")\n'
                    ),
                    "products/a/tests/EngineTests.cpp": (
                        "// HBA_RTSAN is defined by hba_realtime_suite\n"
                        "#if !defined(HBA_RTSAN)\n"
                        'TEST_CASE("every tempo", "[engine]") {}\n'
                        "#endif\n"
                    ),
                    "products/a/tests/Fine.cpp": 'const char* name = "HBA_RTSAN";\n',
                    repo_rules.SWEEP_HEADER: "#if defined(HBA_RTSAN)\n#endif\n",
                },
            )
            self.assertEqual(
                repo_rules.realtime_suite_gaps(files, root),
                [
                    "products/a/tests/CMakeLists.txt: the RealtimeSanitizer suite runs only `[engine]`",
                    "products/a/tests/CMakeLists.txt: a_engine_tests cannot exclude [timing] from RealtimeSanitizer",
                    "products/a/tests/CMakeLists.txt: a_engine_tests cannot exclude [slow] from RealtimeSanitizer",
                    "products/a/tests/EngineTests.cpp:2: reads HBA_RTSAN",
                    "products/d/tests/CMakeLists.txt: the RealtimeSanitizer suite runs only `*`",
                    "products/e/tests/engine/CMakeLists.txt: the RealtimeSanitizer suite runs only `Every tempo`",
                    "products/e/tests/engine/CMakeLists.txt: e_engine_tests cannot exclude [timing] from RealtimeSanitizer",
                ],
            )

    def test_realtime_suite_gaps_catch_what_stops_the_sanitizer_watching(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    repo_rules.NONBLOCKING_HEADER: (
                        "#if __has_cpp_attribute(clang::nonblocking)\n"
                        "#define HBA_NONBLOCKING [[clang::nonblocking]]\n"
                        "#endif\n"
                        "#if __has_feature(realtime_sanitizer)\n"
                        "#undef HBA_NONBLOCKING\n"
                        "#endif\n"
                    ),
                    "products/a/CMakeLists.txt": (
                        "# -fno-sanitize=realtime\ntarget_compile_options(a_engine PRIVATE -fno-sanitize=realtime)\n"
                    ),
                    "products/a/engine/src/a.h": (
                        "#define AB_NONBLOCKING HBA_NONBLOCKING\n"
                        "#define AC_NONBLOCKING\n"
                        "# undef HBA_NONBLOCKING\n"
                        "// __rtsan_disable()\n"
                        '__attribute__((no_sanitize("realtime"))) void quick();\n'
                        "void slow() { __rtsan::ScopedDisabler off; __rtsan_disable(); }\n"
                    ),
                },
            )
            self.assertEqual(
                repo_rules.realtime_suite_gaps(files, root),
                [
                    f"{path}: `{what}` stops RealtimeSanitizer watching"
                    for path, what in (
                        (f"{repo_rules.NONBLOCKING_HEADER}:4", "realtime_sanitizer"),
                        ("products/a/CMakeLists.txt:2", "-fno-sanitize"),
                        ("products/a/engine/src/a.h:2", "#define AC_NONBLOCKING"),
                        ("products/a/engine/src/a.h:3", "# undef HBA_NONBLOCKING"),
                        ("products/a/engine/src/a.h:5", "no_sanitize"),
                        ("products/a/engine/src/a.h:6", "__rtsan::ScopedDisabler"),
                        ("products/a/engine/src/a.h:6", "__rtsan_disable"),
                    )
                ],
            )

    def test_windows_crt_allows_win32_guarded_getenv_and_catches_unguarded(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/ok.cpp": (
                        "#if defined(_WIN32)\n"
                        '  _dupenv_s(&v, &n, "CI");\n'
                        "#else\n"
                        '  auto* p = std::getenv("CI");\n'
                        "#endif\n"
                        '// std::sscanf(buf, "%d", &x);\n'
                    ),
                    "products/a/bad.cpp": (
                        'int f(const char* s) { int x = 0; std::sscanf(s, "%d", &x); return getenv("X") != nullptr; }\n'
                    ),
                },
            )
            hits = repo_rules.windows_crt_hits(files, root)
            self.assertEqual(len(hits), 1)
            self.assertIn("products/a/bad.cpp:1:", hits[0])

    def test_a_product_starting_its_tests_by_hand_is_caught(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/CMakeLists.txt": "if(A_BUILD_TESTS)\n    hba_enable_catch2_tests()  # not enable_testing()\nendif()\n",
                    "products/b/CMakeLists.txt": "# enable_testing() is the macro's\nif(B_BUILD_TESTS)\n    enable_testing()\nendif()\n",
                    "modules/CMakeLists.txt": "enable_testing()\n",
                },
            )
            self.assertEqual(repo_rules.product_enable_testing_hits(files, root), ["products/b/CMakeLists.txt:3"])

    def test_juce_started_by_hand_or_statically_is_caught_and_a_local_initialiser_allowed(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/tests/ok.cpp": (
                        'TEST_CASE("x") {\n'
                        "    const juce::ScopedJuceInitialiser_GUI gui; // not initialiseJuce_GUI() by hand\n"
                        "}\n"
                    ),
                    "products/a/tests/bad.cpp": (
                        'TEST_CASE("y") {\n'
                        "    static const juce::ScopedJuceInitialiser_GUI gui;\n"
                        "}\n"
                        "struct Guard {\n"
                        "    Guard() { juce::initialiseJuce_GUI(); }\n"
                        "    ~Guard() { juce::shutdownJuce_GUI(); }\n"
                        "};\n"
                    ),
                },
            )
            hits = repo_rules.juce_initialiser_hits(files, root)
            self.assertEqual(
                [hit.split(": ")[0] for hit in hits],
                ["products/a/tests/bad.cpp:2", "products/a/tests/bad.cpp:5", "products/a/tests/bad.cpp:6"],
            )

    def test_windows_macro_names_are_caught_beside_juce_only(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "modules/plugin-host/include/hba/host/probe.h": (
                        "// how near the two are\n"
                        "const auto near = [](double a, double b) { return a == b; };\n"
                        'CHECK(name == "far below");\n'
                        "const float nearest = 0.0f, far = 1.0f;\n"
                    ),
                    "products/a/tests/plugin/PluginTests.cpp": "bool ok = near(a, b);\n",
                    "products/a/plugin/src/PluginModel.cpp": "const int farthest = 2;\n",
                    "modules/visage-ui/src/kit/graph.cpp": "const int near = nearest(x, y);\n",
                    "products/a/ui/src/deck.cpp": "const float far = 1.0f;\n",
                },
            )
            self.assertEqual(
                repo_rules.windows_macro_name_hits(files, root),
                [
                    (
                        "modules/plugin-host/include/hba/host/probe.h:2: const auto near = [](double a, double b) "
                        "{ return a == b; };"
                    ),
                    "modules/plugin-host/include/hba/host/probe.h:4: const float nearest = 0.0f, far = 1.0f;",
                    "products/a/tests/plugin/PluginTests.cpp:1: bool ok = near(a, b);",
                ],
            )

    def test_a_loopback_file_reaches_this_computer_and_nowhere_else(self):
        path = repo_rules.LOOPBACK_FILES[0]
        named = 'constexpr const char* kThisComputer = "127.0.0.1";\n'
        fine = named + "juce::StreamingSocket s;\ns.connect(kThisComputer, port, 200);\n"
        self.assertEqual(repo_rules.loopback_hits(path, fine), [])
        self.assertEqual(repo_rules.loopback_hits(path, 's.createListener(0, "127.0.0.1");\n'), [])
        for bad in (
            named + "s.connect(host, port, 200);\n",
            "s.connect(kThisComputer, port, 200);\n",
            'constexpr const char* kThisComputer = "10.0.0.4";\ns.connect(kThisComputer, port, 200);\n',
            "s.createListener(0);\n",
            named + "juce::DatagramSocket s;\n",
            named + 'juce::URL("https://example.com").createInputStream(options);\n',
            named + 'const char* other = "example.com";\n',
        ):
            with self.subTest(bad=bad):
                self.assertNotEqual(repo_rules.loopback_hits(path, bad), [])

    def test_network_rule_allows_files_and_the_browser_and_catches_streams(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/ok.cpp": (
                        "auto s = file.createInputStream();\n"
                        "juce::URL(kSite).launchInDefaultBrowser();\n"
                        "// url.readEntireTextStream();\n"
                    ),
                    "modules/b/bad.cpp": (
                        "auto s = juce::URL(u).createInputStream(juce::URL::InputStreamOptions(p));\n"
                        "auto t = url.createInputStream (false);\n"
                        "juce::StreamingSocket socket;\n"
                    ),
                    "products/a/plugin/CMakeLists.txt": (
                        "juce_add_plugin(A)\njuce_add_plugin(ALink)\n"
                        "target_compile_definitions(A PUBLIC JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)\n"
                        "# JUCE_USE_CURL=0\n"
                    ),
                },
            )
            hits = repo_rules.network_code_hits(files, root)
            self.assertEqual(
                [h.split(":")[0] + ":" + h.split(":")[1] for h in hits[:3]],
                ["modules/b/bad.cpp:1", "modules/b/bad.cpp:2", "modules/b/bad.cpp:3"],
            )
            self.assertEqual(len(hits), 5)
            self.assertTrue(all("CMakeLists.txt: 2 JUCE target(s) but 1" in h for h in hits[3:]))

    def test_visage_on_resize_and_focus_in_mouse_down_precision(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/ui/src/ok.cpp": (
                        "void f() { frame.onResize() += [] {}; /* onResize() = x; */ }\n"
                        "void open() { requestKeyboardFocus(); }\n"
                    ),
                    "products/a/ui/src/bad.cpp": (
                        "void f() { frame.onResize() = [] {}; }\n"
                        "void mouseDown(const MouseEvent& e) override {\n"
                        "    if (hit) requestKeyboardFocus();\n"
                        "}\n"
                    ),
                },
            )
            self.assertEqual(len(repo_rules.visage_on_resize_hits(files, root)), 1)
            self.assertEqual(len(repo_rules.focus_in_mouse_down_hits(files, root)), 1)

    def test_realtime_stl_hits_only_nonblocking_code(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/engine/src/engine.cpp": (
                        "void Engine::prepare(int n) {\n"  # 1
                        "    ring.fill(0.0f);\n"  # 2 offline
                        "    const auto run = [&]() noexcept AB_NONBLOCKING { buf.fill(0.0f); };\n"  # 3 hit
                        "}\n"
                        "void Engine::reset() noexcept AB_NONBLOCKING {\n"  # 5
                        "    // ring.fill(0.0f);\n"  # 6 comment
                        "    for (int i = 0; i < n; ++i) {\n"
                        "        if (i > 2) {\n"
                        "            std::fill(a.begin(), a.end(), 0.0f);\n"  # 9 hit
                        "        }\n"
                        "    }\n"
                        "    const auto f = [&](int k) { slots[k]->fill(1); };\n"  # 12 hit
                        "    const float m = std::max({x, y, z});\n"  # 13 hit
                        "    const float lo = std::min<float>( {x, y});\n"  # 14 hit
                        "    const float ok = std::max(x, std::max(y, z));\n"
                        "    std::fill_n(p, n, 0.0f);\n"  # 16 hit
                        "    if constexpr (kStereo) { right.fill(0.0f); }\n"  # 17 hit
                        "}\n"
                        "struct Ring {\n"
                        "    void clear() noexcept HBA_NONBLOCKING { std::ranges::fill(data, 0); }\n"  # 20 hit
                        "    void load() { data.fill(0); }\n"  # 21 offline
                        "    void tick() [[clang::nonblocking]] { if (on) { data.fill(0); } }\n"  # 22 hit
                        "    void range() noexcept HBA_NONBLOCKING {\n"
                        "        const auto [low, high] = std::ranges::minmax(data);\n"  # 24 hit
                        "        std::nth_element(a, b, c);\n"  # 25 hit
                        "        const auto it = std::ranges::max_element(data);\n"  # 26 hit
                        "        const auto [x, y] = std::minmax(a, b);\n"
                        "        const float ok = std::ranges::max(x, y);\n"
                        "    }\n"
                        "};\n"
                    ),
                    "products/a/core/src/tables.cpp": "void build() { table.fill(0); }\n",
                    "products/a/core/include/a/marks.h": (
                        "#define AB_NONBLOCKING HBA_NONBLOCKING\n"
                        "namespace a {\n"
                        "inline const auto zero = [](auto& t) { t.fill(0); };\n"
                        "}\n"
                    ),
                },
            )
            self.assertEqual(
                [":".join(hit.split(":")[:2]) for hit in repo_rules.realtime_stl_hits(files, root)],
                [f"products/a/engine/src/engine.cpp:{line}" for line in (3, 9, 12, 13, 14, 16, 17, 20, 22, 24, 25, 26)],
            )

    def test_wrapping_millisecond_counter_hits_spare_the_wide_clocks_and_comments(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/plugin/src/PluginModel.cpp": "auto t = juce::Time::getMillisecondCounter();\n",
                    "products/a/plugin/src/Clock.cpp": (
                        "// getMillisecondCounter() wraps\n"
                        "auto a = juce::Time::getMillisecondCounterHiRes();\n"
                        "auto b = juce::Time::currentTimeMillis();\n"
                    ),
                    "modules/m/tests/Wait.cpp": "\nwhile (juce::Time::getMillisecondCounter () < end) {}\n",
                },
            )
            hits = repo_rules.wrapping_millisecond_counter_hits(files, root)
            self.assertEqual(hits, ["modules/m/tests/Wait.cpp:2", "products/a/plugin/src/PluginModel.cpp:1"])

    def test_own_message_pump_hits_only_products_tests(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/tests/plugin/PluginTests.cpp": (
                        "// not CFRunLoopRunInMode\nCFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);\n"
                    ),
                    "products/b/tests/plugin/PluginTests.cpp": "juce::detail::dispatchNextMessageOnSystemQueue(true);\n",
                    "products/b/plugin/src/Host.cpp": "juce::detail::dispatchNextMessageOnSystemQueue(true);\n",
                    "products/c/tests/plugin/MacAboutTests.mm": "CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, true);\n",
                    "modules/plugin-host/testing/include/hba/host/message_thread.h": "CFRunLoopRunInMode(m, 0.01, false);",
                },
            )
            self.assertEqual(
                repo_rules.own_message_pump_hits(files, root),
                ["products/a/tests/plugin/PluginTests.cpp:2", "products/b/tests/plugin/PluginTests.cpp:1"],
            )

    def test_processor_async_updater_hits_only_processors(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/plugin/src/PluginProcessor.h": (
                        "// not juce::AsyncUpdater\nclass P : private juce::AsyncUpdater {};\n"
                    ),
                    "products/a/plugin/src/PluginEditor.h": "class E : private juce::AsyncUpdater {};\n",
                    "products/b/plugin/src/PluginProcessor.h": "class P : private hba::host::RealtimeAsyncUpdater {};\n",
                    "products/c/plugin/src/Processor.h": "class P : private juce::AsyncUpdater {};\n",
                    "products/d/Processor.h": "class Analysis : private juce::AsyncUpdater {};\n",
                },
            )
            self.assertEqual(
                repo_rules.processor_async_updater_hits(files, root),
                ["products/a/plugin/src/PluginProcessor.h:2", "products/c/plugin/src/Processor.h:1"],
            )

    def test_editor_history_ignores_visual_ring_buffer_and_catches_studio_history(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/ui/src/stage.cpp": "struct History { float bins[16]; };\n",
                    "products/a/plugin/src/PluginEditor.h": "#include <hba/core/history.h>\nhba::core::History h_;\n",
                },
            )
            hits = repo_rules.editor_history_hits(files, root)
            self.assertEqual(len(hits), 2)
            self.assertTrue(all("PluginEditor.h" in h for h in hits))

    def test_preset_save_gaps_catch_own_writes_and_missing_dialog(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/plugin/src/Presets.cpp": "auto r = hba::host::writeUserPreset(dir, n, t, false);\n",
                    "products/a/plugin/src/PluginModel.h": "hba::host::PresetSaveDialog saveDialog_;\n",
                    "products/a/tests/plugin/Presets.cpp": "file.replaceWithText(text);\n",
                    "products/s/plugin/src/Presets.h": "using Presets = hba::host::StudioPresetBank<PresetTraits>;\n",
                    "products/s/plugin/src/Presets.cpp": "Preset PresetTraits::capture(const Stores& stores) {}\n",
                    "products/s/plugin/src/PluginModel.h": "class PluginModel final : public hba::host::StudioPluginModel<ui::Model, P, ParamId> {};\n",
                    "products/b/src/Presets.h": "// StudioPresetBank<PresetTraits>\n",
                    "products/b/src/Presets.cpp": "// writeUserPreset(\nfile.replaceWithText(text);\n",
                    "products/b/src/PluginModel.h": "// StudioPluginModel<\nstd::unique_ptr<juce::FileChooser> chooser_;\n",
                },
            )
            self.assertEqual(repo_rules.preset_save_gaps(["a", "s"], files, root), [])
            gaps = repo_rules.preset_save_gaps(["b", "c"], files, root)
            self.assertEqual(len(gaps), 5)
            self.assertTrue(any("does not save through" in g for g in gaps))
            self.assertTrue(any("Presets.cpp:2: writes or picks" in g for g in gaps))
            self.assertTrue(any("does not ask through" in g for g in gaps))
            self.assertTrue(any(g.startswith("products/c/: no Presets.cpp") for g in gaps))

    def test_program_list_gaps_catch_missing_twice_unknown_and_shared_names(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/presets/one.json": '{"name": "One"}',
                    "products/a/presets/two.json": '{"name": "Two"}',
                    "products/a/presets/programs.txt": "one.json\n\ntwo.json\n",
                    "products/a/plugin/src/PluginProcessor.h": "hba::host::HostPrograms programs{*this, presets};\n",
                    "products/b/presets/one.json": '{"name": "Same"}',
                    "products/b/presets/two.json": '{"name": "Same"}',
                    "products/b/presets/three.json": '{"name": "Three"}',
                    "products/b/presets/programs.txt": "one.json\none.json\ntwo.json\ngone.json\n",
                    "products/b/src/PluginProcessor.h": "int getNumPrograms() override { return 1; }\n",
                    "products/c/presets/one.json": '{"name": "One"}',
                    "products/d/plugin/src/PluginProcessor.h": "int getNumPrograms() override { return 1; }\n",
                    "products/e/presets/one.json": '{"name": "One"}',
                    "products/e/presets/programs.txt": "one.json\n",
                    "products/e/plugin/src/Processor.h": "int getNumPrograms() override { return 1; }\n",
                },
            )
            self.assertEqual(repo_rules.program_list_gaps(["a", "d"], files, root), [])
            self.assertEqual(len(repo_rules.program_list_gaps(["e"], files, root)), 1)
            gaps = repo_rules.program_list_gaps(["b", "c"], files, root)
            self.assertEqual(len(gaps), 6, gaps)
            self.assertTrue(any("one.json is listed twice" in g for g in gaps))
            self.assertTrue(any("gone.json is not a preset" in g for g in gaps))
            self.assertTrue(any("is named 'Same', as one.json is" in g for g in gaps))
            self.assertTrue(any("three.json is not listed" in g for g in gaps))
            self.assertTrue(any("src/PluginProcessor.h: does not answer" in g for g in gaps))
            self.assertTrue(any(g == "products/c/presets/programs.txt: missing" for g in gaps))

    def test_program_order_changes_allow_only_renames_in_place_and_additions_at_the_end(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            listing = root / "products/a/presets/programs.txt"
            listing.parent.mkdir(parents=True)
            git = functools.partial(subprocess.run, cwd=root, check=True, capture_output=True)
            git(["git", "init", "-q"])
            listing.write_text("one.json\ntwo.json\nthree.json\n", encoding="utf-8")
            git(["git", "add", "."])
            git(["git", "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-qm", "base"])
            self.assertEqual(repo_rules.program_order_changes(["a", "b"], root, "HEAD"), [])
            listing.write_text("one.json\ntwo.json\nthree.json\nfour.json\n", encoding="utf-8")
            self.assertEqual(repo_rules.program_order_changes(["a"], root, "HEAD"), [])
            listing.write_text("uno.json\ntwo.json\ntres.json\nfour.json\n", encoding="utf-8")
            self.assertEqual(repo_rules.program_order_changes(["a"], root, "HEAD"), [])
            listing.write_text("one.json\nthree.json\nfour.json\n", encoding="utf-8")
            self.assertEqual(
                repo_rules.program_order_changes(["a"], root, "HEAD"),
                ["products/a/presets/programs.txt: two.json, program 1 on HEAD, is gone"],
            )
            listing.write_text("one.json\ntwo.json\n", encoding="utf-8")
            self.assertEqual(
                repo_rules.program_order_changes(["a"], root, "HEAD"),
                ["products/a/presets/programs.txt: three.json, program 2 on HEAD, is gone"],
            )
            listing.write_text("one.json\nfour.json\ntwo.json\nthree.json\n", encoding="utf-8")
            self.assertEqual(
                repo_rules.program_order_changes(["a"], root, "HEAD"),
                ["products/a/presets/programs.txt: program 1 is four.json, where HEAD has two.json"],
            )
            listing.write_text("two.json\none.json\nthree.json\n", encoding="utf-8")
            self.assertEqual(len(repo_rules.program_order_changes(["a"], root, "HEAD")), 1)
            self.assertEqual(repo_rules.program_order_changes(["a"], root, "no-such-ref"), [])

    def test_a_tool_that_reads_no_command_line_is_deaf_to_help(self):
        runs = 'if __name__ == "__main__":\n    main()\n'
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/tools/build_presets.py": runs,
                    "products/a/tools/assign_macros.py": "from macros_lib import (\n    main,\n    route,\n)\n" + runs,
                    "products/b/tools/build_presets.py": "import argparse\n" + runs,
                    "products/b/tools/shared.py": "TABLE = 1\n",
                    "factory/tool.py": runs,
                },
            )
            self.assertEqual(repo_rules.tools_deaf_to_help(files, root), ["products/a/tools/build_presets.py"])

    def test_a_branch_answers_for_the_programs_main_had_when_it_left(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            listing = root / "products/a/presets/programs.txt"
            listing.parent.mkdir(parents=True)
            git = functools.partial(subprocess.run, cwd=root, check=True, capture_output=True)
            commit = ["git", "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-qam", "next"]
            git(["git", "init", "-q", "-b", "main"])
            listing.write_text("one.json\n", encoding="utf-8")
            git(["git", "add", "."])
            git(commit)
            git(["git", "checkout", "-q", "-b", "work"])
            git(["git", "checkout", "-q", "main"])
            listing.write_text("one.json\ntwo.json\n", encoding="utf-8")
            git(commit)
            git(["git", "checkout", "-q", "work"])
            self.assertEqual(repo_rules.program_order_changes(["a"], root, "main"), [])
            listing.write_text("uno.json\n", encoding="utf-8")
            self.assertEqual(repo_rules.program_order_changes(["a"], root, "main"), [])
            listing.write_text("", encoding="utf-8")
            self.assertEqual(len(repo_rules.program_order_changes(["a"], root, "main")), 1)

    def test_a_new_file_is_held_to_the_rules_before_it_is_added(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(root, {".gitignore": "build/\n", "new.h": "", "build/made.h": ""})
            subprocess.run(["git", "init", "-q"], cwd=root, check=True)
            self.assertEqual(sorted(repo_rules.tracked_files(root)), [".gitignore", "new.h"])

    def test_kit_ordering_checks_motion_and_envelope_zone(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/ui/src/deck.cpp": (
                        "namespace a::ui {\n"
                        "void goodMotion() { hba::kit::addMotionValues(p, 0, v); hba::kit::addMotion(p, 0); return page; }\n"
                        'void badMotion() { hba::kit::addMotion(p, 0); p.toggle(id, "X"); }\n'
                        "void badEnv() { p.onLayout = [] {}; hba::kit::envelopeZone(p); }\n"
                        "}\n"
                    ),
                },
            )
            hits = repo_rules.kit_ordering_hits(files, root)
            self.assertEqual(len(hits), 3)
            self.assertTrue(any("addMotionValues before addMotion" in h for h in hits))
            self.assertTrue(any("addMotion must be last" in h for h in hits))
            self.assertTrue(any("envelopeZone before chaining onto onLayout" in h for h in hits))

    def test_role_line_gaps_find_station_pages_without_one(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/ui/src/deck.cpp": (
                        "namespace a::ui {\n"
                        "std::unique_ptr<Page> roled(Context& ctx) {\n"
                        '    auto page = std::make_unique<Page>(ctx, "FOLD", [] { return std::string("x"); });\n'
                        '    page->setRole("What it is for.");\n'
                        "    return page;\n"
                        "}\n"
                        "std::unique_ptr<Page> bare(Context& ctx, int which) {\n"
                        "    if (which == 0) {\n"
                        '        auto page = std::make_unique<hba::kit::Page>(ctx, "SUB", [] { return std::string(); });\n'
                        '        // p.setRole("a comment is not a role line");\n'
                        "        return page;\n"
                        "    }\n"
                        "    return nullptr;\n"
                        "}\n"
                        "std::unique_ptr<Page> modPage(Context& ctx, int mod) {\n"
                        '    const std::string eyebrow = "MOTION  \\xc2\\xb7  MOD " + std::to_string(mod + 1);\n'
                        '    return std::make_unique<Page>(ctx, eyebrow, [] { return std::string("Sine"); });\n'
                        "}\n"
                        "std::unique_ptr<Page> playPage(Context& ctx) {\n"
                        '    auto page = std::make_unique<Page>(ctx, "PLAY", [] { return std::string(); });\n'
                        '    page->value(ParamId::motion, "MOTION", kCentreX, 162.0f);\n'
                        "    return page;\n"
                        "}\n"
                        "std::unique_ptr<Page> roomless(Context& ctx) {\n"
                        '    return std::make_unique<Page>(ctx, "STRATA", [] { return std::string(); });\n'
                        "}\n"
                        "}\n"
                    ),
                },
            )
            hits, stale = repo_rules.role_line_gaps(
                files,
                exempt=(("products/a/ui/src/deck.cpp", "roomless"), ("products/a/ui/src/deck.cpp", "roled")),
                root=root,
            )
            self.assertEqual(
                hits,
                [
                    "products/a/ui/src/deck.cpp:9: bare builds a page with no role line",
                    "products/a/ui/src/deck.cpp:20: playPage builds a page with no role line",
                ],
            )
            self.assertEqual(stale, ["products/a/ui/src/deck.cpp: roled"])

    def test_measured_claims_detects_new_claims_and_stale_allowlist(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/README.md": "Real 4x true-peak limiter.\nAlso zero-latency magic.\n",
                },
            )
            hits, stale = repo_rules.measured_claim_hits(
                files,
                allow=(("products/a/README.md", "4x true-peak limiter"), ("products/a/README.md", "gone")),
                root=root,
            )
            self.assertEqual(len(hits), 1)
            self.assertIn("zero-latency", hits[0])
            self.assertEqual(stale, ["products/a/README.md: 'gone'"])

    def test_x11_drag_and_mangled_fnv_precision(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/plugin/src/PluginModel.cpp": (
                        "void PluginModel::dragCustomFile() { hba::host::dragExternalFile(f, c); }\n"
                    ),
                    "products/a/ui/src/stage.cpp": (
                        "void mouseDrag(const MouseEvent& e) override { model.dragCustomFile(); }\n"
                    ),
                    "products/a/ui/src/theme.h": (
                        "constexpr uint64_t bad = 1469598103934665603ull;\n"
                        "constexpr uint64_t ok = 14695981039346656037ull;\n"
                    ),
                },
            )
            self.assertEqual(len(repo_rules.x11_drag_release_hits(files, root)), 1)
            self.assertEqual(len(repo_rules.mangled_fnv_hits(files, root)), 1)

    def test_pad_midi_range_precision(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/cutline/core/include/cl/pattern.h": (
                        'inline constexpr std::array<std::string_view, 3> kPerfPadHints{"C4", "C#4", "D4"};\n'
                    ),
                    "products/cutline/README.md": "Pad MIDI keys C4 to D4.\nThe pad plays C3 to G3 in 2.0.\n",
                    "products/cutline/docs/releases/3.0.0.md": "- Pad MIDI keys `C3`–`D3`.\n- Pad MIDI is off.\n",
                    "products/cutline/docs/releases/3.0.1.md": "- Pad MIDI from C4.\n",
                },
            )
            self.assertEqual(
                repo_rules.pad_midi_range_hits(files, root),
                [
                    "products/cutline/docs/releases/3.0.0.md:1: names C3, D3; Pad MIDI is C4 to D4",
                    "products/cutline/docs/releases/3.0.1.md:1: names C4; Pad MIDI is C4 to D4",
                ],
            )

    def test_alert_hue_and_quality_label_precision(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "products/a/ui/src/theme.h": "inline constexpr float kHue = 24.0f;\n",
                    "products/a/docs/parameters.json": '{"parameters":[{"id":"quality","name":"Quality","choices":["Live","HQ"]}]}',
                },
            )
            self.assertEqual(len(repo_rules.alert_hue_hits(["a"], set(files), root)), 1)
            self.assertEqual(len(repo_rules.quality_label_hits(["a"], root)), 2)

    def test_motion_swing_and_hz_ranges_match_lane_math(self):
        gaps = repo_rules.motion_parameter_range_gaps(repo_rules.studio_products())
        if gaps:
            self.fail(
                "hba::dsp::laneSwingWarp clamps Swing to [50%, 75%] (kLaneSwingMin..kLaneSwingMax) and clamps "
                "Free-mode Hz to 20 Hz (kLaneMaxHz). Ranges outside those bounds leave dead knob travel:\n"
                + "\n".join(gaps)
            )

    def test_motion_parameter_range_rule_catches_dead_travel(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(
                root,
                {
                    "products/a/docs/parameters.json": (
                        '{"parameters":['
                        '{"id":"mod1Swing","min":"0%","max":"100%"},'
                        '{"id":"mod1Hz","min":"0.05 Hz","max":"40 Hz"},'
                        '{"id":"mod2Swing","min":"50 %","max":"75 %"},'
                        '{"id":"mod2Hz","min":"0.05 Hz","max":"20 Hz"}]}'
                    ),
                },
            )
            gaps = repo_rules.motion_parameter_range_gaps(["a"], root)
            self.assertEqual(len(gaps), 2)
            self.assertIn("mod1Swing", gaps[0])
            self.assertIn("mod1Hz", gaps[1])

    def test_a_press_on_the_stage_plays_only_with_touch_play_on(self):
        gaps = repo_rules.touch_play_gaps(repo_rules.studio_products())
        if gaps:
            self.fail(
                "A player shaping the sound of a keyboard or a clip must not get an extra note from the pad: Touch "
                "Play starts Off, stays off the host's list, and sits beside every pad press (padTouch). Fix each:\n"
                + "\n".join(gaps)
            )

    def test_touch_play_rule_names_each_gap_and_stale_exception(self):
        def ref(*params: str) -> str:
            return '{"parameters":[' + ",".join(params) + "]}"

        touch_on = '{"id":"touchPlay","default":"On","automatable":false}'
        touch_off = '{"id":"touchPlay","default":"Off","automatable":false}'
        pad = '{"id":"padTouch","default":"Off","automatable":false}'
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(
                root,
                {
                    "products/a/docs/parameters.json": ref(touch_on),
                    "products/b/docs/parameters.json": ref(pad),
                    "products/c/docs/parameters.json": ref(
                        '{"id":"touchPlay","default":"Off","automatable":true}', pad
                    ),
                    "products/d/docs/parameters.json": ref(touch_off, pad),
                    "products/e/docs/parameters.json": ref(),
                    "products/e/ui/include/e/ui/model.h": "virtual void setTouchPlay(bool active) = 0;\n",
                    "products/kymogram/docs/parameters.json": ref(touch_off),
                    "products/cutline/docs/parameters.json": ref(pad, touch_off),
                },
            )
            gaps = repo_rules.touch_play_gaps(["a", "b", "c", "d", "e", "kymogram", "cutline"], root)
        self.assertEqual(
            [g.split(":")[0] for g in gaps],
            [
                "products/a/docs/parameters.json",
                "products/b/docs/parameters.json",
                "products/c/docs/parameters.json",
                "products/e/docs/parameters.json",
                "products/kymogram/docs/parameters.json",
                "products/cutline/docs/parameters.json",
            ],
        )
        self.assertIn("starts 'On'", gaps[0])
        self.assertIn("there is no touchPlay", gaps[1])
        self.assertIn("automatable", gaps[2])
        self.assertIn("there is no touchPlay", gaps[3])
        self.assertIn("TOUCH_PLAY_ON_AT_START but starts Off", gaps[4])
        self.assertIn("PAD_WITHOUT_TOUCH_PLAY but no longer needs", gaps[5])

    def test_a_stage_keeps_its_touch_in_the_kit(self):
        gaps = repo_rules.touch_audition_gaps(repo_rules.studio_products())
        if gaps:
            self.fail(
                "A stage keeps Touch Play's press, HOLD and chord in hba::kit::TouchAudition, so a fix to how a press "
                "ends reaches every stage. Fix each:\n" + "\n".join(gaps)
            )

    def test_touch_audition_rule_names_a_stage_without_the_kit_and_its_own_state(self):
        def ref(*params: str) -> str:
            return '{"parameters":[' + ",".join(params) + "]}"

        touch = '{"id":"touchPlay","default":"Off","automatable":false}'
        pad = '{"id":"padTouch","default":"Off","automatable":false}'
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(
                root,
                {
                    "products/a/docs/parameters.json": ref(touch),
                    "products/a/ui/src/stage.cpp": "hba::kit::TouchAudition touch_;\n",
                    "products/b/docs/parameters.json": ref(touch),
                    "products/b/ui/src/stage.cpp": "bool touching_ = false;\nint touchChord_ = 1;  // TouchAudition\n",
                    "products/b/ui/src/deck.cpp": "// was heldTouch_\n",
                    "products/c/docs/parameters.json": ref(touch, pad),
                    "products/c/ui/src/stage.cpp": "bool touching_ = false;\n",
                    "products/d/docs/parameters.json": ref(),
                    "products/d/ui/src/stage.cpp": "bool heldTouch_ = false;\n",
                },
            )
            gaps = repo_rules.touch_audition_gaps(["a", "b", "c", "d"], root)
        self.assertEqual(len(gaps), 5)
        self.assertIn("products/b/ui/src: the stage plays", gaps[0])
        self.assertIn("products/b/ui/src/stage.cpp:1: touching_", gaps[1])
        self.assertIn("products/b/ui/src/stage.cpp:2: touchChord_", gaps[2])
        self.assertIn("products/c/ui/src: the stage plays", gaps[3])
        self.assertIn("products/c/ui/src/stage.cpp:1: touching_", gaps[4])


class CacheSaveTests(unittest.TestCase):
    def test_only_main_saves_caches_in_the_workflows_that_run_before_merge(self):
        gaps = repo_rules.cache_save_gaps()
        if gaps:
            self.fail(
                "A cache saved from a pull request or a merge-queue branch is one later runs cannot read, and it "
                "counts towards the 10 GB past which GitHub evicts main's (4.6 GB of such copies, 2026-12-07). "
                "Restore with `actions/cache/restore` and an `id`, and save in a later step with "
                "`if: github.ref == 'refs/heads/main' && steps.<id>.outputs.cache-hit != 'true'`, "
                "`uses: actions/cache/save` and `key: ${{ steps.<id>.outputs.cache-primary-key }}`:\n" + "\n".join(gaps)
            )

    def test_cache_save_rule_names_the_step_that_saves_from_every_branch(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(
                root,
                {
                    ".github/workflows/a.yml": (
                        "jobs:\n  a:\n    steps:\n"
                        "      - uses: actions/cache/restore@v6\n        id: cpm\n"
                        "      - uses: actions/cache@v6\n        with:\n          path: .tools\n"
                        "      - if: github.ref == 'refs/heads/main' && steps.cpm.outputs.cache-hit != 'true'\n"
                        "        uses: actions/cache/save@v6\n"
                        "      - name: Save\n        uses: actions/cache/save@v6\n        if: always()\n"
                        "      - uses: actions/cache/save@v6\n"
                        "      - if: github.ref == 'refs/heads/main'\n        run: echo main\n"
                    )
                },
            )
            self.assertEqual(
                repo_rules.cache_save_gaps(root, (".github/workflows/a.yml",)),
                [
                    ".github/workflows/a.yml:6: `actions/cache` saves from every branch",
                    ".github/workflows/a.yml:12: this save is not limited to main",
                    ".github/workflows/a.yml:14: this save is not limited to main",
                ],
            )

    def test_cache_save_rule_reads_the_local_actions_a_workflow_runs(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(
                root,
                {
                    ".github/workflows/a.yml": (
                        "jobs:\n  a:\n    steps:\n"
                        "      - uses: ./.github/actions/build\n"
                        "      - uses: ./.github/actions/unused/  # not an action\n"
                    ),
                    ".github/actions/build/action.yml": (
                        "runs:\n  using: composite\n  steps:\n"
                        "    - uses: actions/cache/restore@v6\n      id: ccache\n"
                        "    - uses: actions/cache/save@v6\n"
                    ),
                    ".github/actions/other/action.yml": "runs:\n  using: composite\n  steps:\n    - uses: actions/cache@v6\n",
                },
            )
            self.assertEqual(
                repo_rules.local_actions(root, (".github/workflows/a.yml",)), [".github/actions/build/action.yml"]
            )
            self.assertEqual(
                repo_rules.cache_save_gaps(root, (".github/workflows/a.yml",)),
                [
                    ".github/actions/build/action.yml:6: this save is not limited to main",
                ],
            )
        self.assertIn(
            ".github/actions/macos-plugin/action.yml",
            repo_rules.local_actions(repo_rules.ROOT, repo_rules.BEFORE_MERGE_WORKFLOWS),
        )


class CcacheTrimTests(unittest.TestCase):
    def test_main_saves_only_the_ccache_entries_its_build_used(self):
        gaps = repo_rules.ccache_trim_gaps()
        if gaps:
            self.fail(
                "A saved ccache that keeps every entry it restored grows to CCACHE_MAXSIZE with entries no build "
                "reads, and the products' caches then overflow the repository's 10 GB, so GitHub evicts whole "
                "products' caches (on 2026-12-10, 17 of 23 macOS caches were gone and their builds hit 10 to "
                "77 %). Write `HBA_CCACHE_SINCE=$(date +%s)` to $GITHUB_ENV in a step before the ccache's "
                "restore (where a batch clears the previous product's ccache), and run "
                "`python3 factory/quality/ci_summary.py ccache` after the build and before the save: it evicts "
                "every entry older than HBA_CCACHE_SINCE:\n" + "\n".join(gaps)
            )

    def test_the_trim_rule_reads_each_job_and_action_on_its_own(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            restore = (
                "      - uses: actions/cache/restore@v6\n        id: ccache\n        with:\n          path: .ccache\n"
            )
            save = (
                "      - if: github.ref == 'refs/heads/main'\n        uses: actions/cache/save@v6\n"
                "        with:\n          path: .ccache\n"
            )
            since = '      - run: echo "HBA_CCACHE_SINCE=$(date +%s)" >> "$GITHUB_ENV"\n'
            report = "      - run: python3 factory/quality/ci_summary.py ccache\n"
            _write_tree(
                root,
                {
                    ".github/workflows/a.yml": (
                        "jobs:\n"
                        "  good:\n    steps:\n"
                        + since
                        + restore
                        + report
                        + save
                        + "  late:\n    steps:\n"
                        + restore
                        + since
                        + report
                        + save
                        + "  unreported:\n    steps:\n"
                        + since
                        + restore
                        + save
                        + report
                        + "  other:\n    steps:\n"
                        + restore.replace(".ccache", ".tools")
                        + save.replace(".ccache", ".tools")
                        + "  batch:\n    steps:\n      - uses: ./.github/actions/build\n"
                    ),
                    ".github/actions/build/action.yml": (
                        "runs:\n  using: composite\n  steps:\n"
                        + (
                            since
                            + restore
                            + "    - run: cmake --build x\n"
                            + '    - run: python3 "$W/factory/quality/ci_summary.py" ccache\n'
                            + save
                        ).replace("      ", "    ")
                    ),
                },
            )
            self.assertEqual(
                repo_rules.ccache_trim_gaps(root, (".github/workflows/a.yml",)),
                [
                    (
                        ".github/workflows/a.yml job `late`: HBA_CCACHE_SINCE is not written to $GITHUB_ENV before the ccache "
                        "is restored"
                    ),
                    (
                        ".github/workflows/a.yml job `unreported`: no `ci_summary.py ccache` step between the ccache's "
                        "restore and its save"
                    ),
                ],
            )


class PrecompiledHeaderTests(unittest.TestCase):
    def test_no_compilation_uses_a_precompiled_header_ccache_cannot_cache(self):
        gaps = repo_rules.precompiled_header_gaps()
        if gaps:
            self.fail(
                "ccache cannot cache a compilation that uses a precompiled header: glslang's 42 compiled in "
                "every build of every product on every platform, however warm its cache. Keep "
                "`set(CMAKE_DISABLE_PRECOMPILE_HEADERS ON)` in hba_enable_ccache (cmake/StudioHelpers.cmake) "
                "and call no target_precompile_headers in studio CMake:\n" + "\n".join(gaps)
            )

    def test_the_rule_names_a_precompiled_header_and_a_setup_that_allows_one(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _write_tree(
                root,
                {
                    "cmake/StudioHelpers.cmake": "macro(hba_enable_ccache)\n    find_program(HBA_CCACHE ccache)\nendmacro()\n",
                    "products/p/CMakeLists.txt": "# target_precompile_headers(p) is not used\ntarget_precompile_headers(p PRIVATE a.h)\n",
                    "products/p/build/_deps/x/CMakeLists.txt": "target_precompile_headers(x PRIVATE b.h)\n",
                },
            )
            self.assertEqual(
                repo_rules.precompiled_header_gaps(root),
                [
                    "cmake/StudioHelpers.cmake: hba_enable_ccache does not set(CMAKE_DISABLE_PRECOMPILE_HEADERS ON)",
                    "products/p/CMakeLists.txt:2: target_precompile_headers(p PRIVATE a.h)",
                ],
            )


class QueueGuardTests(unittest.TestCase):
    def test_a_queue_build_the_queue_dropped_ends_itself(self):
        self.assertEqual(repo_rules.queue_guard_gaps(), [])

    def test_queue_guard_rule_names_the_job_and_what_it_lacks(self):
        native = repo_rules.QUEUE_GUARD_WORKFLOW
        guard = "      - uses: ./.github/actions/queue-guard"
        action = ".github/actions/queue-guard/action.yml"
        macos = ".github/workflows/macos-product.yml"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            shutil.copytree(repo_rules.ROOT / ".github", root / ".github")
            for path, old, new, diagnostic in (
                (native, guard, guard + "\n        if: github.event_name == 'pull_request'", "job `plan` must run"),
                (native, guard, "      - run: make\n" + guard, "job `plan` must run"),
                (native, guard, "      # " + guard, "job `plan` must run"),
                (native, "actions: write", "actions: read", "job `plan` needs `actions: write`"),
                (
                    native,
                    "      actions: write\n      contents: read\n    uses: ./.github/workflows/livecut.yml",
                    "      contents: read\n    uses: ./.github/workflows/livecut.yml",
                    "job `livecut` must pass",
                ),
                (macos, "  plugin:\n", "  plugin:\n    permissions: {}\n", "job `plugin` needs `actions: write`"),
                (macos, guard, "      - run: true", "job `plugin` must run"),
                (action, "'merge_group'", "'pull_request'", "if: github.event_name == 'merge_group'"),
                (action, "GH_TOKEN:", "# GH_TOKEN:", "GH_TOKEN"),
                (action, "run: bash", "run: echo bash", "run: bash"),
                (".github/actions/ubuntu-product/action.yml", guard.strip(), "- run: echo ok", "first step"),
            ):
                with self.subTest(path=path, change=new):
                    target = root / path
                    before = repo_rules.read(target)
                    after = before.replace(old, new, 1)
                    self.assertNotEqual(before, after)
                    target.write_text(after, encoding="utf-8")
                    gaps = repo_rules.queue_guard_gaps(root)
                    target.write_text(before, encoding="utf-8")
                    self.assertEqual(len(gaps), 1, gaps)
                    self.assertIn(diagnostic, gaps[0])

    @unittest.skipUnless(shutil.which("bash"), "queue guard runs in Bash")
    def test_only_a_confirmed_missing_queue_branch_cancels_the_run(self):
        for event, response, status, cancel in (
            ("merge_group", "0", 1, True),
            ("merge_group", "1", 0, False),
            ("merge_group", "failure", 0, False),
            ("pull_request", "0", 0, False),
        ):
            with self.subTest(event=event, response=response):
                result = subprocess.run(
                    [
                        "bash",
                        "-c",
                        """
                    gh() {
                        echo "$*" >&2
                        if [[ $1 == api ]]; then
                            [[ $RESPONSE != failure ]] || return 1
                            echo "$RESPONSE"
                        fi
                    }
                    source cmake/queue-guard.sh
                    """,
                    ],
                    cwd=repo_rules.ROOT,
                    env={
                        "GITHUB_EVENT_NAME": event,
                        "GITHUB_REPOSITORY": "sample/repo",
                        "GITHUB_REF": "refs/heads/candidate",
                        "GITHUB_RUN_ID": "123",
                        "RESPONSE": response,
                    },
                    capture_output=True,
                    text=True,
                    check=False,
                )
                self.assertEqual(result.returncode, status, result.stderr)
                calls = (
                    ["api repos/sample/repo/git/matching-refs/heads/candidate --jq length"]
                    if event == "merge_group"
                    else []
                )
                if cancel:
                    calls.append("run cancel 123 --repo sample/repo")
                self.assertEqual(result.stderr.splitlines(), calls)


class SweepDepthTests(unittest.TestCase):
    def test_shards_preserve_the_sampled_sounds(self):
        hits = repo_rules.local_sweep_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Sampling within a shard misses factory sounds. Use hba::core::test::sweepSlice to partition "
                "the global sample instead:\n" + "\n".join(hits)
            )

    def test_shard_rule_allows_global_sweeps_and_tempo_steps(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            path = "products/tract-form/tests/engine/DryAuditionTests.cpp"
            files = _write_tree(
                root,
                {
                    path: (
                        "const std::size_t stride = kAuditionSlices * static_cast<std::size_t>(hba::core::test::sweepStep(25));\n"
                        "for (std::size_t idx = begin; idx < end; idx += static_cast<std::size_t>(hba::core::test::sweepStep(4))) {}\n"
                        "for (int bpm = 80; bpm <= 180; bpm += 7 * sweepStep(5)) {}\n"
                        "for (int i = 0; i < n; i += sweepStep(4)) {}\n"
                        "// slices * sweepStep(25)\n"
                    )
                },
            )
            self.assertEqual(repo_rules.local_sweep_hits(files, root), [f"{path}:1", f"{path}:2"])

    def test_the_merge_queue_and_main_always_play_full_sweeps(self):
        self.assertEqual(
            repo_rules.TEST_DEPTH_LINE,
            "HBA_TEST_DEPTH: ${{ github.event_name == 'pull_request' && 'quick' || 'full' }}",
            "Only a pull request can abbreviate a sweep. Keep the merge queue at full depth.",
        )

        gaps = repo_rules.sweep_depth_gaps(repo_rules.tracked_files())
        if gaps:
            self.fail(
                "A test sweep is sampled (`hba/core/test/sweep.h`, `HBA_TEST_DEPTH=quick`) only on Windows and "
                "macOS, and only on pull requests. Both the queue and main run every sweep "
                "on every platform. Set the depth with "
                f"exactly `{repo_rules.TEST_DEPTH_LINE}` in the `env:` of native.yml's `windows` job, of "
                "macos-product.yml and of livecut.yml, and nowhere in product builds or other CI steps. To change "
                "which builds sample, change the rule (`TEST_DEPTH_JOBS`) with the owner's word:\n" + "\n".join(gaps)
            )

    def test_products_cannot_shorten_sweeps_through_ctest_or_presets(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sources = {
                "products/tract-form/tests/CMakeLists.txt": (
                    "catch_discover_tests(tf_engine_tests DISCOVERY_MODE PRE_TEST "
                    'PROPERTIES ENVIRONMENT "HBA_TEST_DEPTH=quick")'
                ),
                "products/new/suite.cmake": 'set_tests_properties(audio PROPERTIES ENVIRONMENT_MODIFICATION "HBA_TEST_DEPTH=set:quick")',
                "products/new/CMakePresets.json": '{"testPresets":[{"environment":{"HBA_TEST_DEPTH":"quick"}}]}',
            }
            files = _write_tree(
                root,
                {
                    **sources,
                    "products/new/tests/CMakeLists.txt": '# HBA_TEST_DEPTH\nset_tests_properties(audio PROPERTIES ENVIRONMENT "OTHER=value")',
                },
            )
            gaps = repo_rules.sweep_depth_gaps(files, root)
            self.assertEqual([gap.split(":")[0] for gap in gaps], sorted(sources))
            for gap in gaps:
                self.assertIn("HBA_TEST_DEPTH", gap)

    def test_depth_rule_names_a_job_that_lacks_the_line_and_a_file_that_sets_it_elsewhere(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            line = repo_rules.TEST_DEPTH_LINE
            files = _write_tree(
                root,
                {
                    ".github/workflows/native.yml": (
                        "name: Studio checks\njobs:\n"
                        f"  ubuntu:\n    env:\n      {line}\n    steps:\n      - run: ctest\n"
                        "  windows:\n    env:\n      HBA_TEST_DEPTH: quick\n    steps:\n      - run: ctest\n"
                    ),
                    ".github/workflows/macos-product.yml": (
                        f"name: macOS\nenv:\n  # {line}\n  CCACHE_COMPRESS: 'true'\njobs:\n  plugin:\n"
                        "    steps:\n      - run: ctest\n"
                    ),
                    ".github/workflows/livecut.yml": (
                        f"name: Livecut Redux\nenv:\n  {line}\njobs:\n  build:\n    steps:\n      - run: ctest\n"
                    ),
                    ".github/actions/ubuntu-product/action.yml": "runs:\n  steps:\n    - run: HBA_TEST_DEPTH=quick ctest\n",
                    "cmake/native-test-presets.json": '{"environment": {"HBA_TEST_DEPTH": "quick"}}\n',
                    "cmake/StudioQuality.cmake": "# HBA_TEST_DEPTH is CI's to set\n",
                },
            )
            self.assertEqual(
                repo_rules.sweep_depth_gaps(files, root),
                [
                    f".github/workflows/native.yml: job `windows`'s `env:` does not set `{line}`",
                    f".github/workflows/macos-product.yml: the workflow's `env:` does not set `{line}`",
                    ".github/actions/ubuntu-product/action.yml: sets or reads HBA_TEST_DEPTH outside the agreed `env:` line",
                    ".github/workflows/native.yml: sets or reads HBA_TEST_DEPTH outside the agreed `env:` line",
                    "cmake/native-test-presets.json: sets or reads HBA_TEST_DEPTH outside the agreed `env:` line",
                ],
            )


class JobTimeoutTests(unittest.TestCase):
    def test_every_job_has_its_own_timeout(self):
        gaps = repo_rules.job_timeout_gaps(repo_rules.tracked_files())
        if gaps:
            self.fail(
                "GitHub lets a job without `timeout-minutes` hang for six hours, holding a runner. Give it a limit "
                "a few times its longest run (`gh run view <id> --json jobs`):\n" + "\n".join(gaps)
            )

    def test_job_timeout_gaps_name_each_job(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    ".github/workflows/a.yml": "on: push\n\njobs:\n"
                    "  hangs:\n"
                    "    runs-on: ubuntu-26.04\n"
                    "    steps:\n"
                    "      - timeout-minutes: 5\n"
                    "        run: a step's limit is not the job's\n\n"
                    "  limited:\n"
                    "    runs-on: ubuntu-26.04\n"
                    "    timeout-minutes: 10\n"
                    "    steps:\n"
                    "      - run: true\n\n"
                    "  called:\n"
                    "    uses: ./.github/workflows/b.yml\n",
                    ".github/actions/b/action.yml": "runs:\n  using: composite\n  steps:\n    - run: true\n",
                },
            )
            self.assertEqual(repo_rules.job_timeout_gaps(files, root), [".github/workflows/a.yml: hangs"])


class ClonePinTests(unittest.TestCase):
    def test_every_clone_checks_the_commit_it_got(self):
        hits = repo_rules.unchecked_clone_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "A tag or a branch can be moved to other code. After `git clone`, compare `git rev-parse HEAD` with "
                "the commit pinned beside the tag, and stop when they differ, as livecut.yml does for the VST3 "
                "SDK:\n" + "\n".join(hits)
            )

    def test_unchecked_clone_hits_name_each_step(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            clone = "git clone --depth 1 --branch v1 https://example.com/sdk"
            files = _write_tree(
                root,
                {
                    ".github/workflows/a.yml": "jobs:\n  a:\n    steps:\n"
                    f"      - name: By tag\n        run: {clone}\n"
                    f"      - name: Checked\n        run: |\n          {clone}\n"
                    '          test "$(git -C sdk rev-parse HEAD)" = "$COMMIT"\n'
                    f"      # {clone}\n",
                },
            )
            self.assertEqual(
                repo_rules.unchecked_clone_hits(files, root), [".github/workflows/a.yml:4: - name: By tag"]
            )


class AptStepTests(unittest.TestCase):
    def test_every_step_that_installs_with_apt_has_its_own_timeout(self):
        gaps = repo_rules.apt_step_timeout_gaps(repo_rules.tracked_files())
        if gaps:
            self.fail(
                "A step that installs with apt-get takes half a minute, and one that hung on a mirror held a "
                "pull request's checks to the job's 45-minute limit (2026-12-07). Give the step its own "
                "`timeout-minutes`, and install with `bash cmake/apt-install.sh <packages>` (or "
                "`xargs -a <list> bash cmake/apt-install.sh`), never apt-get itself: the script cuts a hung "
                "download off, and starts again from fresh package lists when an update leaves none. A job "
                "that installs on every product's run uses `./.github/actions/apt-packages`, which installs "
                "through the script from main's cache of the packages:\n" + "\n".join(gaps)
            )

    def test_apt_step_timeout_gaps_name_each_step(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    ".github/workflows/a.yml": "jobs:\n"
                    "  build:\n"
                    "    timeout-minutes: 45\n"
                    "    strategy:\n"
                    "      matrix:\n"
                    "        os:\n"
                    "          - ubuntu\n"
                    "    steps:\n"
                    "      - uses: actions/checkout@v7\n"
                    "      - name: Install\n"
                    "        run: |\n"
                    "          sudo apt-get update -qq\n"
                    "          - not a step\n"
                    "      - run: bash cmake/apt-install.sh clang-22\n"
                    "      - name: Install in time\n"
                    "        timeout-minutes: 5\n"
                    "        run: sudo apt-get install -y clang-22\n"
                    "      - timeout-minutes: 5\n"
                    "        run: bash cmake/apt-install.sh clang-22\n"
                    "      # apt-get is not run here\n"
                    "      - run: cmake --preset ci\n"
                    "      - run: bash scripts/playwright-deps.sh chromium\n"
                    "      - uses: ./.github/actions/apt-packages\n"
                    "        with:\n"
                    "          cache: engine\n"
                    "      - name: Cached in time\n"
                    "        timeout-minutes: 20\n"
                    "        uses: ./.github/actions/apt-packages\n",
                    ".github/workflows/release.yml": "    steps:\n      - timeout-minutes: 20\n"
                    "        run: xargs -a cmake/p.txt bash cmake/apt-install.sh\n",
                    "cmake/a.yml": "    steps:\n      - run: sudo apt-get update\n",
                },
            )
            self.assertEqual(
                repo_rules.apt_step_timeout_gaps(files, root),
                [
                    ".github/workflows/a.yml:10: - name: Install",
                    ".github/workflows/a.yml:10: - name: Install calls apt-get itself",
                    ".github/workflows/a.yml:14: - run: bash cmake/apt-install.sh clang-22",
                    ".github/workflows/a.yml:15: - name: Install in time calls apt-get itself",
                    ".github/workflows/a.yml:22: - run: bash scripts/playwright-deps.sh chromium",
                    ".github/workflows/a.yml:23: - uses: ./.github/actions/apt-packages",
                ],
            )

    def test_no_workflow_has_playwright_install_its_own_ubuntu_packages(self):
        hits = repo_rules.playwright_apt_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Playwright's `install --with-deps` and `install-deps` run a bare `apt-get update && apt-get "
                "install`, which put a website pull request out of the merge queue when a runner's update "
                "returned no Ubuntu package lists (2026-12-10, https://github.com/human-being-audio/"
                "human-being-audio/actions/runs/48562187747). Install the browser with `npx playwright install "
                "--only-shell chromium`, and its packages, from web/ in a step with its own `timeout-minutes`, "
                "with `bash scripts/playwright-deps.sh chromium`: it reads Playwright's own list and installs "
                "it through cmake/apt-install.sh:\n" + "\n".join(hits)
            )

    def test_playwright_apt_hits_name_each_step(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    ".github/workflows/a.yml": "jobs:\n"
                    "  e2e:\n"
                    "    steps:\n"
                    "      - run: npx playwright install --with-deps --only-shell chromium\n"
                    "      - name: Deps on a cache hit\n"
                    "        run: |\n"
                    "          npx playwright install-deps chromium\n"
                    "      - run: |\n"
                    "          npx playwright install \\\n"
                    "            --with-deps chromium\n"
                    "      - run: npx playwright install --only-shell chromium\n"
                    "      - timeout-minutes: 15\n"
                    "        run: bash scripts/playwright-deps.sh chromium\n"
                    "      # npx playwright install-deps chromium is not run here\n"
                    "      - run: npx playwright install chromium && apt-get --with-deps x\n"
                    "      - run: npm run test:e2e\n",
                    "web/scripts/a.sh": "npx playwright install-deps chromium\n",
                },
            )
            self.assertEqual(
                repo_rules.playwright_apt_hits(files, root),
                [
                    ".github/workflows/a.yml:4: - run: npx playwright install --with-deps --only-shell chromium",
                    ".github/workflows/a.yml:5: - name: Deps on a cache hit",
                    ".github/workflows/a.yml:8: - run: |",
                ],
            )


class PluginvalTests(unittest.TestCase):
    def test_every_pluginval_run_is_at_strictness_10(self):
        hits = repo_rules.pluginval_strictness_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Releases and CI validate every plug-in with pluginval at --strictness-level 10. Do not lower "
                "it, or leave it to pluginval's default of 5, to get a pass: fix what the failing test found in "
                "the product or the shared code, with a test that pins it. The log pluginval prints names the "
                "failing test:\n" + "\n".join(hits)
            )

    def test_pluginval_strictness_hits_name_each_command(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "a.sh": '"$pluginval" --strictness-level 10 --validate "$1"\n'
                    '"$pluginval" --strictness-level 5 --validate "$1"\n'
                    '# "$pluginval" --validate "$1"\n'
                    'bash pluginval.sh --fetch "$dir"\n'
                    '"$pluginval" --validate "$1"\n'
                    '"$pluginval" --validate x  # --strictness-level 10\n'
                    "pluginval --strictness-level=10 --validate x && pluginval --validate y\n",
                    "b.yml": '  "$PLUGINVAL" --strictness-level 10 --validate-in-process \\\n'
                    '    --skip-gui-tests --validate "$x"\n'
                    '  "$PLUGINVAL" --validate-in-process \\\n'
                    '    --validate "$x"\n'
                    "  STRICTNESS_LEVEL: 7\n",
                    "c.ps1": '& $pluginval --strictness-level `\n  "$level" --validate $plugin\n',
                    "d.txt": '"$pluginval" --strictness-level 1 --validate "$1"\n',
                },
            )
            self.assertEqual(
                repo_rules.pluginval_strictness_hits(files, root),
                [
                    'a.sh:2: "$pluginval" --strictness-level 5 --validate "$1"',
                    'a.sh:5: "$pluginval" --validate "$1"',
                    'a.sh:6: "$pluginval" --validate x # --strictness-level 10',
                    "a.sh:7: pluginval --strictness-level=10 --validate x && pluginval --validate y",
                    'b.yml:3: "$PLUGINVAL" --validate-in-process --validate "$x"',
                    "b.yml:5: STRICTNESS_LEVEL: 7",
                    'c.ps1:1: & $pluginval --strictness-level "$level" --validate $plugin',
                ],
            )


class UnzipTests(unittest.TestCase):
    def test_no_runner_script_calls_unzip_unasked(self):
        hits = repo_rules.bare_unzip_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "A Windows runner may carry no unzip: main's build of 2026-12-09 failed at 'unzip: command not "
                "found' in factory/release/pluginval.sh, which every release's Windows test also runs. Unpack "
                "through that script's unpack(), which falls back to Windows' own tar, or guard the call with "
                "'command -v unzip' on the same line:\n" + "\n".join(hits)
            )

    def test_bare_unzip_hits_name_each_call(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "factory/release/a.sh": 'unzip -q "$zip" -d "$dir"\n'
                    "# unzip is missing on Windows\n"
                    'if command -v unzip >/dev/null; then unzip -q "$1"; return; fi\n'
                    'curl -o x.zip "$url" && unzip x.zip\n'
                    "echo gunzip funzip\n",
                    ".github/workflows/b.yml": "        run: unzip tools.zip\n",
                    "cmake/c.ps1": "unzip tools.zip\n",
                    "web/d.sh": "unzip tools.zip\n",
                },
            )
            self.assertEqual(
                repo_rules.bare_unzip_hits(files, root),
                [
                    ".github/workflows/b.yml:1: run: unzip tools.zip",
                    'factory/release/a.sh:1: unzip -q "$zip" -d "$dir"',
                    'factory/release/a.sh:4: curl -o x.zip "$url" && unzip x.zip',
                ],
            )


class HiddenListFailureTests(unittest.TestCase):
    def test_no_loop_reads_a_command_whose_failure_it_hides(self):
        hits = repo_rules.hidden_list_failure_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Take the list first (`list=$(command)`, which `set -e` sees fail), then loop with "
                '`done <<< "$list"`. When the command in `done < <(command)` fails, the loop runs zero times and '
                "the step passes with nothing checked:\n" + "\n".join(hits)
            )

    def test_the_rule_finds_loops_and_spares_comments_and_taken_lists(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "factory/release/a.sh": "while read -r x; do echo; done 3< <(list)\n# done < <(list)\n",
                    "factory/release/b.sh": 'list=$(cmd)\nwhile read -r x; do echo; done <<< "$list"\ndiff <(a) <(b)\n',
                    ".github/workflows/c.yml": "          done < <(python3 list.py)\n",
                    "web/scripts/d.sh": "done < <(list)\n",
                },
            )
            self.assertEqual(
                repo_rules.hidden_list_failure_hits(files, root),
                [
                    ".github/workflows/c.yml:1: done < <(python3 list.py)",
                    "factory/release/a.sh:1: while read -r x; do echo; done 3< <(list)",
                ],
            )


class TestParallelismTests(unittest.TestCase):
    def test_workflows_leave_test_parallelism_to_the_presets(self):
        hits = repo_rules.ctest_parallel_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "A workflow sets CTEST_PARALLEL_LEVEL. How many of a product's tests run at once belongs to "
                "the product: cmake/native-test-presets.json sets execution.jobs for every product that includes "
                "it, and a product can set its own in products/<product>/CMakePresets.json. Mark a test that "
                "must run alone RUN_SERIAL or RESOURCE_LOCK in its CMake:\n" + "\n".join(hits)
            )

    def test_every_product_offers_the_shared_presets_and_says_how_many_tests_run_at_once(self):
        gaps = repo_rules.product_test_preset_gaps(repo_rules.studio_products())
        if gaps:
            self.fail(
                "CI runs every product's ci, dev and rtsan test presets, developers its engine, check and "
                "rtsan presets, and release.yml its release preset. Include cmake/native-test-presets.json, "
                "or define the same presets (inheriting tests-<name> from cmake/native-presets.json) with "
                "execution.jobs set:\n" + "\n".join(gaps)
            )

    def test_a_test_that_measures_elapsed_time_runs_alone(self):
        gaps = repo_rules.clock_test_gaps(repo_rules.studio_products(), repo_rules.tracked_files())
        if gaps:
            self.fail(
                "A product's tests run four at a time, so a test that holds the engine to a wall-clock budget "
                "measures the machine's load unless it runs alone. Tag it `[timing]` or `[benchmark]`, discover "
                'the rest with `catch_discover_tests(<target> TEST_SPEC "~[timing]" DISCOVERY_MODE PRE_TEST)` '
                'and it with `catch_discover_tests(<target> TEST_SPEC "[timing]" DISCOVERY_MODE PRE_TEST '
                "PROPERTIES RUN_SERIAL TRUE)`, as products/kick-stencil/tests/CMakeLists.txt does, and leave the tag "
                "out of `hba_realtime_suite`, where a clock means nothing:\n" + "\n".join(gaps)
            )

    def test_clock_test_gaps_catch_an_unserialized_budget_and_a_tag_discovered_twice(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            budget = (
                'TEST_CASE("%s", "%s") {\n'
                "    const auto t0 = std::chrono::steady_clock::now();\n"
                "    CHECK(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < 1.0);\n"
                "}\n"
            )
            files = _write_tree(
                root,
                {
                    "products/a/tests/CMakeLists.txt": (
                        "if(HBA_RTSAN)\n"
                        '    hba_realtime_suite(a_engine_tests "~[timing]")\n'
                        "else()\n"
                        'catch_discover_tests(a_engine_tests TEST_SPEC "~[timing]" DISCOVERY_MODE PRE_TEST)\n'
                        'catch_discover_tests(a_engine_tests TEST_SPEC "[timing]" DISCOVERY_MODE PRE_TEST\n'
                        "    PROPERTIES RUN_SERIAL TRUE)\n"
                        "endif()\n"
                        "catch_discover_tests(a_plugin_tests DISCOVERY_MODE PRE_TEST)\n"
                    ),
                    "products/a/tests/EngineTests.cpp": (
                        budget
                        % ("fast enough", "[engine][timing]")
                        + 'TEST_CASE("a deadline is not a budget", "[engine]") {\n'
                        "    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);\n}\n"
                        + budget
                        % ("not alone", "[engine][benchmark]")
                    ),
                    "products/b/tests/CMakeLists.txt": (
                        "hba_realtime_suite(b_engine_tests)\n"
                        "catch_discover_tests(b_engine_tests DISCOVERY_MODE PRE_TEST)\n"
                        '# catch_discover_tests(b_engine_tests TEST_SPEC "[perf]" PROPERTIES RUN_SERIAL TRUE)\n'
                        'catch_discover_tests(b_engine_tests TEST_SPEC "[benchmark]" PROPERTIES RUN_SERIAL TRUE)\n'
                    ),
                    "products/b/tests/engine/TruthTests.cpp": budget % ("fast", "[benchmark]")
                    + budget % ("slow", "[perf]"),
                },
            )
            self.assertEqual(
                repo_rules.clock_test_gaps(["a", "b"], files, root),
                [
                    (
                        "products/a/tests/EngineTests.cpp:8: `not alone` measures elapsed time and no RUN_SERIAL discovery "
                        "takes it"
                    ),
                    (
                        "products/b/tests/CMakeLists.txt: `b_engine_tests` runs [benchmark] alone and also with the rest: its "
                        'other catch_discover_tests needs TEST_SPEC "~[benchmark]"'
                    ),
                    (
                        "products/b/tests/CMakeLists.txt: `b_engine_tests` runs [benchmark] alone and also under "
                        'RealtimeSanitizer: its hba_realtime_suite needs "~[benchmark]"'
                    ),
                    (
                        "products/b/tests/engine/TruthTests.cpp:5: `slow` measures elapsed time and no RUN_SERIAL discovery "
                        "takes it"
                    ),
                ],
            )

    def test_a_test_names_its_scratch_files_without_asking_which_name_is_free(self):
        gaps = repo_rules.shared_scratch_names(repo_rules.tracked_files())
        if gaps:
            self.fail(
                "A product's tests run four at a time, and getNonexistentChildFile gives two tests started "
                "together the same name: one then fails to create it, or deletes the other's files. Name the "
                "file or folder with `juce::Uuid().toString()`, as modules/plugin-host/tests/"
                "AudioFileLoaderTests.cpp does:\n" + "\n".join(gaps)
            )

    def test_shared_scratch_names_read_tests_only_and_skip_comments(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            call = 'const auto folder = temp.getNonexistentChildFile("bounces", "");\n'
            files = _write_tree(
                root,
                {
                    "products/a/tests/plugin/PluginTests.cpp": "// getNonexistentChildFile races\n\n" + call,
                    "modules/host/testing/include/hba/host/probe.h": "auto next = file.getNonexistentSibling();\n",
                    "modules/host/tests/BankTests.cpp": 'temp.getChildFile("bank-" + juce::Uuid().toString());\n',
                    "products/a/src/plugin/Export.cpp": call,
                },
            )
            self.assertEqual(
                repo_rules.shared_scratch_names(files, root),
                [
                    "modules/host/testing/include/hba/host/probe.h:1: getNonexistentSibling",
                    "products/a/tests/plugin/PluginTests.cpp:3: getNonexistentChildFile",
                ],
            )

    def test_parallelism_gaps_name_each_problem(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    ".github/workflows/a.yml": "env:\n  # CTEST_PARALLEL_LEVEL lives in presets\n  CTEST_PARALLEL_LEVEL: 4\n",
                    ".github/workflows/release.yml": "  CTEST_PARALLEL_LEVEL: 1\n",
                    "cmake/native-presets.json": json.dumps(
                        {"testPresets": [{"name": "tests-dev", "hidden": True, "configurePreset": "dev"}]}
                    ),
                    "cmake/native-test-presets.json": json.dumps(
                        {
                            "include": ["native-presets.json"],
                            "testPresets": [{"name": "dev", "inherits": "tests-dev", "execution": {"jobs": 1}}],
                            "workflowPresets": [{"name": "check"}],
                        }
                    ),
                    "products/shared/CMakePresets.json": json.dumps(
                        {"include": ["../../cmake/native-test-presets.json"]}
                    ),
                    "products/own/CMakePresets.json": json.dumps(
                        {
                            "include": ["../../cmake/native-presets.json"],
                            "testPresets": [
                                {"name": "four", "hidden": True, "execution": {"jobs": 4}},
                                {"name": "dev", "inherits": ["tests-dev", "four"]},
                            ],
                            "workflowPresets": [{"name": "check"}],
                        }
                    ),
                    "products/loose/CMakePresets.json": json.dumps(
                        {
                            "include": ["../../cmake/native-presets.json"],
                            "testPresets": [{"name": "ci", "inherits": "tests-dev"}],
                        }
                    ),
                },
            )
            self.assertEqual(
                repo_rules.ctest_parallel_hits(files, root), [".github/workflows/a.yml:3: CTEST_PARALLEL_LEVEL: 4"]
            )
            self.assertEqual(
                repo_rules.product_test_preset_gaps(["shared", "own", "loose"], root),
                [
                    "products/loose/CMakePresets.json: no `dev` test preset",
                    "products/loose/CMakePresets.json: no `check` workflow preset",
                    "products/loose/CMakePresets.json: test preset `ci` does not set execution.jobs",
                ],
            )


class TestBudgetTests(unittest.TestCase):
    def test_every_test_fits_the_budget_or_its_allowance(self):
        gaps = repo_rules.test_budget_gaps(repo_rules.studio_products(), repo_rules.tracked_files())
        if gaps:
            self.fail(
                "A test may run for the seconds the `tests` preset in cmake/native-presets.json gives every "
                "test; CTest stops it there and ci_summary.py says so. A test that needs longer is listed in "
                "cmake/test-budget/allowance.json with its product, its exact name, the seconds it may run "
                f"(twice its slowest CI time, at most {repo_rules.MAX_TEST_SECONDS}) and the reason. Rename or "
                "remove an entry when its test is renamed, removed or made cheaper, and keep the budget in that "
                "one preset:\n" + "\n".join(gaps)
            )

    def test_every_product_reads_the_allowance_after_its_tests(self):
        macro = repo_rules.read(repo_rules.ROOT / "cmake/StudioProject.cmake")
        body = macro[macro.index("macro(hba_product_tests") :]
        body = body[: body.index("endmacro()")]
        self.assertTrue(
            body.rstrip()
            .removesuffix("endif()")
            .rstrip()
            .endswith('add_subdirectory("${HBA_STUDIO_ROOT}/cmake/test-budget" "${PROJECT_BINARY_DIR}/test-budget")'),
            "hba_product_tests adds cmake/test-budget last: its include sets each allowed test's TIMEOUT, so it "
            "must run after every test is defined",
        )

    def test_test_budget_gaps_name_each_problem(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            allowance = [
                {"product": "a", "test": "renders every preset", "seconds": 120, "reason": "every preset"},
                {"product": "a", "test": "a split name", "seconds": 90, "reason": "split"},
                {"product": "a", "test": "ui.script.long", "seconds": 90, "reason": "a script"},
                {"product": "a", "test": "renamed since", "seconds": 90, "reason": "stale"},
                {"product": "a", "test": "renders every preset", "seconds": 60, "reason": " "},
                {"product": "gone", "test": "x", "seconds": 90, "reason": "retired"},
                {"product": "a", "test": "a split name", "seconds": 900, "reason": "too long", "lane": "rtsan"},
            ]
            files = _write_tree(
                root,
                {
                    "cmake/native-presets.json": json.dumps(
                        {
                            "testPresets": [
                                {"name": "tests", "hidden": True, "execution": {"timeout": 60}},
                                {"name": "tests-ci", "hidden": True, "inherits": "tests"},
                            ]
                        }
                    ),
                    "cmake/native-test-presets.json": json.dumps(
                        {
                            "testPresets": [
                                {"name": "ci", "inherits": "tests-ci", "execution": {"jobs": 4, "timeout": 300}}
                            ]
                        }
                    ),
                    "cmake/test-budget/allowance.json": json.dumps({"allowance": allowance}),
                    "products/a/CMakePresets.json": json.dumps({"include": ["../../cmake/native-test-presets.json"]}),
                    "products/a/tests/EngineTests.cpp": (
                        'TEST_CASE("renders every preset", "[engine]") {}\n'
                        'TEST_CASE ("a split "\n          "name") {}\n'
                        '// TEST_CASE("renamed since") {}\n'
                    ),
                    "products/a/tests/CMakeLists.txt": "add_test(NAME ui.script.long COMMAND run)\n",
                },
            )
            self.assertEqual(
                repo_rules.test_budget_gaps(["a"], files, root),
                [
                    "cmake/native-test-presets.json: test preset `ci` sets its own execution.timeout",
                    f"{repo_rules.TEST_ALLOWANCE} entry 4: a has no test named `renamed since`",
                    f"{repo_rules.TEST_ALLOWANCE} entry 5: `renders every preset` is listed twice",
                    (
                        f"{repo_rules.TEST_ALLOWANCE} entry 5: `renders every preset` is allowed 60 s, not over the 60 s "
                        "budget and at most 600 s"
                    ),
                    f"{repo_rules.TEST_ALLOWANCE} entry 5: `renders every preset` gives no reason",
                    f"{repo_rules.TEST_ALLOWANCE} entry 6: `gone` is not a product",
                    f"{repo_rules.TEST_ALLOWANCE} entry 7: needs exactly product, test, seconds and reason",
                ],
            )
            (root / "cmake/native-presets.json").write_text(json.dumps({"testPresets": [{"name": "tests"}]}))
            self.assertIn(
                "cmake/native-presets.json: the `tests` preset sets no execution.timeout in whole seconds",
                repo_rules.test_budget_gaps(["a"], files, root),
            )


class WorkflowPinTests(unittest.TestCase):
    def test_release_workflows_take_every_action_by_commit(self):
        files = repo_rules.tracked_files()
        self.assertIn(".github/workflows/release.yml", repo_rules.release_workflows(files))
        self.assertIn(".github/workflows/bundle.yml", repo_rules.release_workflows(files))
        hits = repo_rules.unpinned_release_actions(files)
        if hits:
            self.fail(
                "A workflow with a job in the release environment, or one it calls, holds the signing, store "
                "and archive secrets, so it takes each action by a commit that cannot move. Pin it to the "
                "full SHA of the tag you mean, with that tag's exact version after it, as "
                "`uses: actions/checkout@<40-hex sha> # v7.0.1`; Dependabot keeps both up to date. "
                "`gh api repos/<owner>/<repo>/git/ref/tags/<tag>` gives the SHA (for an annotated tag, "
                "follow its object to the commit):\n" + "\n".join(hits)
            )

    def test_every_workflow_and_action_takes_every_action_by_commit(self):
        hits = repo_rules.unpinned_workflow_actions(repo_rules.tracked_files())
        if hits:
            self.fail(
                "Every workflow and composite action pins external actions to a 40-hex commit SHA with its "
                "version comment (`uses: actions/checkout@<sha> # v7.0.1`), which Dependabot keeps updated:\n"
                + "\n".join(hits)
            )

    def test_workflows_take_the_windows_toolchain_versions_from_the_pin_script(self):
        hits = repo_rules.windows_pin_hits(repo_rules.tracked_files())
        if hits:
            self.fail(
                "cmake/windows-release.ps1 pins the Windows LLVM and ccache, with their digests, so a bump "
                "is one edit there. A workflow names their caches by its output: run "
                "`./cmake/windows-release.ps1 -Pins >> $env:GITHUB_OUTPUT` in a step with `id: pins` and "
                "key the caches `llvm-win64-${{ steps.pins.outputs.llvm }}` and "
                "`ccache-win64-${{ steps.pins.outputs.ccache }}`:\n" + "\n".join(hits)
            )

    def test_every_copy_of_the_ruff_and_ty_versions_is_the_one_ci_runs(self):
        drift = repo_rules.python_tool_drift(repo_rules.tracked_files())
        if drift:
            self.fail(
                f"The Python job in {repo_rules.PYTHON_PINS} pins Ruff and ty, and ready.py runs what it names. "
                "The agent evals fetch those versions before a run goes offline. Give these lines the "
                "workflow's version:\n" + "\n".join(drift)
            )

    def test_python_tool_drift_names_each_stale_copy(self):
        # Spelled in pieces, or the rule would read this file's examples as copies.
        ruff, ty = "ruff", "ty"
        workflow = f"run: |\n  uvx {ruff}==0.17.8 check\n  uvx {ty}==1.5.0 check\n  uv run --with {ty}==1.4.0 ty\n"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            tree = {
                ".github/workflows/native.yml": workflow,
                "docs/audit.md": f"{ruff}==0.17.7 was behind\n",
                "pyproject.toml": f"# {ruff}==0.17.8, {ty}==1.4.0\n",
                "run.py": f"uvx {ruff}@0.17.7 check\nuvx {ruff}@0.17.8 check\nproperty==1.2.3\n",
            }
            files = [*_write_tree(root, tree), "web/AGENTS.md"]  # CI's plan and Python jobs leave most of web/ out.
            self.assertEqual(
                repo_rules.python_tool_drift(files, root),
                [
                    f".github/workflows/native.yml:4: uv run --with {ty}==1.4.0 ty",
                    f"pyproject.toml:1: # {ruff}==0.17.8, {ty}==1.4.0",
                    f"run.py:1: uvx {ruff}@0.17.7 check",
                ],
            )
            _write_tree(root, {".github/workflows/native.yml": f"run: uvx {ruff}==0.17.8 check\n"})
            self.assertEqual(len(repo_rules.python_tool_drift(files, root)), 1)

    def test_pin_rules_name_each_problem(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sha = "3d3c42e5aac5ba805825da76410c181273ba90b1"
            files = _write_tree(
                root,
                {
                    ".github/workflows/release.yml": (
                        "jobs:\n  package:\n    environment: release\n    steps:\n"
                        f"      - uses: actions/checkout@{sha} # v7.0.1\n"
                        "      - uses: actions/cache@v6\n"
                        f"      - uses: actions/setup-node@{sha}\n"
                        "      - uses: actions/setup-python@main # v7.1.0\n"
                        "      - uses: ./.github/actions/local\n"
                        "  publish:\n    uses: ./.github/workflows/publish.yml\n"
                    ),
                    ".github/workflows/publish.yml": "jobs:\n  p:\n    steps:\n      - uses: actions/attest@v4\n",
                    ".github/workflows/store.yml": (
                        "jobs:\n  s:\n    environment:\n      name: release\n    steps:\n"
                        "      - uses: 'actions/checkout@v7'\n"
                    ),
                    ".github/workflows/native.yml": (
                        "jobs:\n  w:\n    steps:\n      - uses: actions/checkout@v7\n"
                        "          key: llvm-win64-${{ steps.pins.outputs.llvm }}\n"
                        "          key: llvm-win64-23.1.6\n"
                        "          key: ccache-win64-4.14.4\n"
                        "        run: echo LLVM 23.1.7 or 23.1.70\n"
                        "        run: curl -O .../llvmorg-24.1.0/LLVM-24.1.0-win64.msi\n"
                        # bundle.yml reads an older release tag's pins out of its script's download names.
                        "          $llvm = [regex]::Match($text, 'LLVM-(\\d+\\.\\d+\\.\\d+)-win64')\n"
                        "          $ccache = [regex]::Match($text, 'ccache-(\\d+\\.\\d+(?:\\.\\d+)?)-windows-x86_64')\n"
                    ),
                    "cmake/windows-release.ps1": "$llvmVersion = '23.1.7'\n$ccacheVersion = '4.14.4'\n",
                },
            )
            self.assertEqual(
                repo_rules.release_workflows(files, root),
                [".github/workflows/publish.yml", ".github/workflows/release.yml", ".github/workflows/store.yml"],
            )
            self.assertEqual(
                repo_rules.unpinned_release_actions(files, root),
                [
                    ".github/workflows/publish.yml:4: - uses: actions/attest@v4",
                    ".github/workflows/release.yml:6: - uses: actions/cache@v6",
                    f".github/workflows/release.yml:7: - uses: actions/setup-node@{sha}",
                    ".github/workflows/release.yml:8: - uses: actions/setup-python@main # v7.1.0",
                    ".github/workflows/store.yml:6: - uses: 'actions/checkout@v7'",
                ],
            )
            self.assertIn(
                ".github/workflows/native.yml:4: - uses: actions/checkout@v7",
                repo_rules.unpinned_workflow_actions(files, root),
            )
            self.assertEqual(
                repo_rules.windows_pin_hits(files, root),
                [
                    ".github/workflows/native.yml:6: key: llvm-win64-23.1.6",
                    ".github/workflows/native.yml:7: key: ccache-win64-4.14.4",
                    ".github/workflows/native.yml:8: run: echo LLVM 23.1.7 or 23.1.70",
                    ".github/workflows/native.yml:9: run: curl -O .../llvmorg-24.1.0/LLVM-24.1.0-win64.msi",
                ],
            )
            (root / "cmake/windows-release.ps1").write_text("$llvm = '23.1.7'\n")
            self.assertEqual(
                repo_rules.windows_pin_hits(files, root),
                ["cmake/windows-release.ps1: no $llvmVersion = '<version>' or $ccacheVersion = '<version>' line"],
            )


class CacheKeyTests(unittest.TestCase):
    def test_the_workflows_spell_a_shared_cache_key_one_way(self):
        hits = repo_rules.cache_key_drift(repo_rules.tracked_files())
        if hits:
            self.fail(
                "A cache two workflows name is one cache only while they spell its key alike: a copy that "
                "drifts misses what the others saved, saves its own, and both count towards the "
                "repository's 10 GB. Copy the key from the place named (or, where two keys are meant to "
                "differ, start them with different names):\n" + "\n".join(hits)
            )

    def test_cache_key_drift_names_the_odd_spelling(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            key = "cpm-v3-${{ runner.os }}-${{ hashFiles('cmake/CPM.cmake') }}"
            files = _write_tree(
                root,
                {
                    ".github/workflows/a.yml": f"jobs:\n  a:\n    steps:\n      - with:\n          key: {key}\n",
                    ".github/workflows/b.yml": (
                        f"jobs:\n  b:\n    steps:\n      - with:\n          key: {key}\n"
                        "      - with:\n          key: ${{ steps.cpm.outputs.cache-primary-key }}\n"
                        "      - with:\n          key: ccache-universal-release-v1-${{ inputs.product }}\n"
                    ),
                    ".github/workflows/c.yml": (
                        "jobs:\n  c:\n    steps:\n"
                        "      - with:\n          key: cpm-v3-${{ runner.os }}-${{ hashFiles('cmake/CPM.cmake', 'x') }}\n"
                        "      - with:\n          key: ccache-universal-release-v1-${{ matrix.product.slug }}\n"
                        "      - with:\n          key: pluginval-v1\n"
                    ),
                },
            )
            self.assertEqual(
                repo_rules.cache_key_drift(files, root),
                [".github/workflows/c.yml:5: `cpm-v3` is not spelled as at .github/workflows/a.yml:5"],
            )


class ModuleLicenseTests(unittest.TestCase):
    def test_every_shared_module_source_carries_gpl_3_spdx(self):
        gaps = repo_rules.module_spdx_gaps(repo_rules.tracked_files())
        if gaps:
            self.fail(
                "Every shared source under modules/ must carry `// SPDX-License-Identifier: GPL-3.0-or-later` "
                "on its first line so GPL-3.0 products can link it cleanly:\n" + "\n".join(gaps)
            )

    def test_the_module_licence_rule_reads_the_first_line_and_spares_third_party(self):
        gpl = "// SPDX-License-Identifier: GPL-3.0-or-later\n"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = _write_tree(
                root,
                {
                    "modules/dsp/good.h": gpl,
                    "modules/dsp/late.h": "#pragma once\n" + gpl,
                    "modules/dsp/empty.cpp": "",
                    "modules/dsp/third_party/theirs.h": "// MIT\n",
                    "products/a/engine/ours.h": "// other\n",
                },
            )
            self.assertEqual(
                [gap.split(":")[0] for gap in repo_rules.module_spdx_gaps(files, root)],
                ["modules/dsp/empty.cpp", "modules/dsp/late.h"],
            )

    def test_every_product_source_names_its_products_licence(self):
        gaps = repo_rules.product_spdx_gaps(repo_rules.tracked_files())
        if gaps:
            self.fail(
                "A product is distributed under the one licence studio.json gives it. Make each file's SPDX "
                "line say that licence, or change the product's `license` there:\n" + "\n".join(gaps)
            )

    def test_the_repository_says_what_licence_each_path_is_under_and_who_holds_the_copyright(self):
        gaps = repo_rules.licence_map_gaps()
        if gaps:
            self.fail(
                "A public repository without a licence at its root gives nobody the right to use what no "
                "product's LICENSE covers, and a licence nobody is named as holding is hard to enforce. Keep "
                "LICENSE (PolyForm-Noncommercial-1.0.0), modules/LICENSE (GPL-3.0), README.md's Copyright and licenses section, "
                "and the same holder in README.md, web/lib/legal.ts and factory/release/notices.py (then run "
                "it to rewrite THIRD-PARTY-NOTICES.txt):\n" + "\n".join(gaps)
            )

    def test_a_missing_licence_text_or_a_second_copyright_holder_is_named(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "modules").mkdir()
            (root / "web/lib").mkdir(parents=True)
            (root / "LICENSE").write_text("# PolyForm Noncommercial License 1.0.0\n", encoding="utf-8")
            (root / "modules/LICENSE").write_text("MIT License\n", encoding="utf-8")
            (root / "README.md").write_text(
                "Copyright © 2026 A Person, founder. [a](LICENSE) [b](modules/LICENSE) [c](TRADEMARKS.md)\n",
                encoding="utf-8",
            )
            (root / "THIRD-PARTY-NOTICES.txt").write_text("Copyright (C) 2026 A Person.\n", encoding="utf-8")
            (root / "web/lib/legal.ts").write_text(
                'export const COPYRIGHT = "© 2026 Someone Else";\n', encoding="utf-8"
            )
            self.assertEqual(
                repo_rules.licence_map_gaps(root),
                [
                    "modules/LICENSE: must be the licence's own text, which begins GNU GENERAL PUBLIC LICENSE",
                    "README.md: its Copyright and licenses section no longer links THIRD-PARTY-NOTICES.txt",
                    (
                        "the copyright holder differs: README.md says 2026 A Person, THIRD-PARTY-NOTICES.txt says "
                        "2026 A Person, web/lib/legal.ts says 2026 Someone Else"
                    ),
                ],
            )

    def test_a_product_source_under_another_licence_is_named(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "studio.json").write_text(
                json.dumps({"products": {"one": {"license": "PolyForm-Noncommercial-1.0.0"}}, "archive": {}}),
                encoding="utf-8",
            )
            (root / "products/one").mkdir(parents=True)
            (root / "products/one/a.h").write_text("// SPDX-License-Identifier: GPL-3.0-or-later\n", encoding="utf-8")
            (root / "products/one/b.cpp").write_text(
                "// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0\n", encoding="utf-8"
            )
            (root / "products/one/c.py").write_text("print()\n", encoding="utf-8")
            self.assertEqual(
                repo_rules.product_spdx_gaps(["products/one/a.h", "products/one/b.cpp", "products/one/c.py"], root),
                ["products/one/a.h: says GPL-3.0-or-later, studio.json says PolyForm-Noncommercial-1.0.0"],
            )


if __name__ == "__main__":
    unittest.main()
