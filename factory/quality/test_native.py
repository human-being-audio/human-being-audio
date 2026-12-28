from __future__ import annotations

import ast
import contextlib
import functools
import io
import json
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
import unittest.mock
from collections.abc import Sequence
from datetime import datetime, timedelta, timezone
from pathlib import Path
from typing import Any, ClassVar

import native
import repo_rules

CATALOGUE = list(native.catalog.products())


class NativeQualityTests(unittest.TestCase):
    products: ClassVar[list[str]] = ["livecut-redux", "tract-form", "pole-field", "future-instrument"]

    def test_new_product_inherits_checks_and_shared_changes_reach_every_consumer(self):
        self.assertEqual(
            native.affected(self.products, ["products/future-instrument/engine/new.cpp"]), ["future-instrument"]
        )
        self.assertEqual(native.affected(self.products, ["modules/dsp/include/hba/dsp/gain.h"]), self.products)
        self.assertEqual(native.affected(self.products, ["web/src/example.ts"]), [])
        self.assertEqual(native.affected(self.products, ["studio.json"]), self.products)
        self.assertEqual(native.affected(self.products, [".github/actions/queue-guard/action.yml"]), self.products)

    def test_tool_settings_start_only_the_job_that_reads_them(self):
        for path in (".clang-format", ".clang-format-ignore"):
            with self.subTest(path=path):
                plan = native.plan_checks(self.products, [path])
                self.assertEqual(plan["jobs"], ["format"])
                self.assertEqual((plan["products"], plan["macos"], plan["windows"]), ([], [], []))
        plan = native.plan_checks(self.products, [".clang-tidy"])
        self.assertEqual(plan["jobs"], ["ubuntu"])
        self.assertEqual(plan["products"], self.products)
        self.assertEqual((plan["macos"], plan["windows"]), ([], []))
        # Every product's clang-tidy check then reads all of its translation units, not only changed ones.
        sources = {"products/p/src/a.cpp", "products/p/src/b.cpp"}
        self.assertEqual(native.lint_inputs("p", sources, [".clang-tidy"]), sources)
        self.assertEqual(native.lint_inputs("p", sources, [".clang-format"]), set())
        # Beside a product change, the other platforms still build only that product.
        combined = native.plan_checks(
            self.products, [".clang-tidy", ".clang-format", "products/tract-form/engine/a.cpp"]
        )
        self.assertEqual(combined["products"], self.products)
        self.assertEqual((combined["macos"], combined["windows"]), (["tract-form"], ["tract-form"]))
        self.assertIn("format", combined["jobs"])

    def test_editor_probe_and_research_formats_trigger_their_consumers(self):
        probe = native.plan_checks(self.products, ["factory/release/standalone-linux.py"])
        self.assertEqual(probe["jobs"], ["ubuntu", "python", "factory"])
        self.assertEqual(probe["products"], self.products)
        self.assertEqual((probe["macos"], probe["windows"]), ([], []))
        self.assertEqual(native.plan_checks(self.products, ["research/idea.cpp"])["jobs"], ["format"])
        self.assertEqual(
            native.plan_checks(self.products, ["factory/showcase/clips_cutline.cpp"])["jobs"], ["format", "factory"]
        )
        self.assertEqual(
            native.plan_checks(self.products, ["factory/showcase/build_showcase.py"])["jobs"], ["python", "factory"]
        )
        for path in ("factory/showcase/showcase_sources.cpp", "factory/showcase/showcase_common.h"):
            plan = native.plan_checks(self.products, [path])
            self.assertEqual(plan["products"], ["livecut-redux"])
            self.assertIn("factory", plan["jobs"])
            self.assertIn("livecut", plan["jobs"])

    def test_gain_study_compiles_when_it_or_the_engine_apis_it_calls_change(self):
        for path in (
            "research/gain/render.cpp",
            "research/gain/CMakeLists.txt",
            "products/livecut-redux/src/engine/Cutter.h",
            "products/livecut-redux/tests/engine/DrumLoop.h",
            "products/tract-form/engine/include/tf/engine.h",
            "cmake/StudioDependencies.cmake",
        ):
            with self.subTest(path=path):
                plan = native.plan_checks(CATALOGUE, [path])
                self.assertTrue(plan["research_gain"])
                self.assertIn("factory", plan["jobs"])
        for path in (
            "research/README.md",
            "products/livecut-redux/src/PluginEditor.cpp",
            "products/tract-form/ui/src/editor.cpp",
            "products/pole-field/engine/src/engine.cpp",
        ):
            with self.subTest(path=path):
                self.assertFalse(native.plan_checks(CATALOGUE, [path])["research_gain"])
        self.assertEqual(native.plan_checks(CATALOGUE, ["research/gain/README.md"])["jobs"], ["factory"])
        version_bump = "products/tract-form/CMakeLists.txt"
        self.assertFalse(native.plan_checks(CATALOGUE, [version_bump], {version_bump})["research_gain"])

    def test_factory_runs_the_gain_study_in_the_queue_whenever_main_would(self):
        workflow = (native.ROOT / ".github/workflows/factory.yml").read_text()
        self.assertIn("        if: inputs.research_gain || github.event_name != 'pull_request'\n", workflow)

    def test_the_films_hosts_compile_when_they_or_an_engines_interface_change(self):
        for path in (
            "film/music/perform.cpp",
            "film/learn/audio/CMakeLists.txt",
            "products/hitglide/engine/include/rc/engine.h",
            "products/kymogram/core/include/vn/params.h",
        ):
            with self.subTest(path=path):
                self.assertIn("factory", native.plan_checks(CATALOGUE, [path], event="merge_group")["jobs"])
        for path in ("film/music/score.py", "products/hitglide/engine/src/engine.cpp"):
            with self.subTest(path=path):
                self.assertNotIn("factory", native.plan_checks(CATALOGUE, [path], event="merge_group")["jobs"])
        workflow = (native.ROOT / ".github/workflows/factory.yml").read_text()
        hosts = (native.ROOT / "film/learn/audio/CMakeLists.txt").read_text()
        self.assertIn("--target film-hosts", workflow)
        for source in sorted((native.ROOT / "film").glob("*/*.cpp")) + sorted((native.ROOT / "film").glob("*/*/*.cpp")):
            name = source.relative_to(native.ROOT / "film").as_posix()
            with self.subTest(host=name):
                self.assertIn(f'"${{FILM}}/{name}"', hosts.split("add_library(film-hosts", 1)[1])

    def test_released_name_inputs_run_the_factory_compatibility_tests(self):
        for path in (
            "products/hba-2x9/docs/parameters.json",
            "products/kick-stencil/presets/Kick.json",
            "products/kick-stencil/core/include/dt/renamed.h",
        ):
            with self.subTest(path=path):
                self.assertIn(
                    "factory",
                    native.plan_checks(CATALOGUE, [path], event="merge_group")["jobs"],
                    "Run test_released_names.py whenever a shipped name could stop loading",
                )

    def test_recall_fixtures_run_the_native_session_reader(self):
        fixtures = native.ROOT / "factory/release/fixtures"
        keys = json.loads((fixtures / "parameters.json").read_text())
        earlier = json.loads((fixtures / "earlier.json").read_text())
        owners = {f"{key}.vststate": key for key in keys}
        owners.update({f"{key}-{version}.vststate": key for key, versions in earlier.items() for version in versions})
        self.assertEqual(set(owners), {p.name for p in fixtures.glob("*.vststate")})
        for name, owner in owners.items():
            for event in native.EVENTS:
                with self.subTest(name=name, event=event):
                    plan = native.plan_checks(CATALOGUE, [f"factory/release/fixtures/{name}"], event=event)
                    self.assertEqual(plan["products"], [owner], "Run the processor that opens this session")
                    self.assertIn("factory", plan["jobs"])
                    self.assertFalse(plan["realtime"])
                    if event != "pull_request":
                        if owner == "livecut-redux":
                            self.assertIn("livecut", plan["jobs"])
                        else:
                            self.assertEqual(plan["macos"], [owner])
                            self.assertEqual(plan["windows"], [owner])

    def test_recall_expectations_select_their_readers_alongside_other_changes(self):
        fixtures = "factory/release/fixtures/"
        for table, owner, old, new in [
            ("parameters.json", "diptych", {"balance": 0.68}, {"balance": 0.58}),
            ("earlier.json", "tract-form", {}, {"4.0.0": {"jaw": 0.39}}),
        ]:
            path = fixtures + table
            root = self.record_fixture(path, {owner: old}, {owner: new})
            for event in native.EVENTS:
                plan = native.plan_checks(
                    CATALOGUE, [path, "products/afterbar/tests/AboutTests.cpp"], root=root, event=event, base="HEAD"
                )
                self.assertEqual(set(plan["products"]), {owner, "afterbar"})
                self.assertIn("factory", plan["jobs"])
        path = fixtures + "parameters.json"
        root = self.record_fixture(path, {"unknown": {}}, {})
        self.assertEqual(native.plan_checks(CATALOGUE, [path], root=root, base="HEAD")["products"], CATALOGUE)
        for name in ("earlier.json", "parameters.json", "unknown.vststate"):
            self.assertEqual(native.plan_checks(CATALOGUE, [fixtures + name])["products"], CATALOGUE)
        self.assertFalse(native.plan_checks(CATALOGUE, [fixtures + "bundle-choices.plist"])["products"])

    def test_lesson_sources_run_the_websites_line_checks(self):
        for path in (
            "products/tract-form/tests/engine/TruthTests.cpp",
            "modules/dsp/tests/CurveTests.cpp",
            "products/lumenverb/engine/src/engine.cpp",
        ):
            for event in native.EVENTS:
                with self.subTest(path=path, event=event):
                    self.assertIn(
                        "website",
                        native.plan_checks(CATALOGUE, [path], event=event)["jobs"],
                        "Run web/tests/learn.test.ts when a source quoted by a lesson changes",
                    )

    def test_website_checks_every_lesson_engine_and_shared_test_macro(self):
        for event in native.EVENTS:
            for path in (
                "products/pole-field/engine/src/engine.cpp",
                "products/tract-form/engine/src/engine.cpp",
                "products/cutline/engine/src/engine.cpp",
                "products/lumenverb/engine/src/engine.cpp",
                "modules/core/testing/include/hba/core/test/parameter_reference.h",
                "modules/plugin-host/testing/include/hba/host/mutate_probe.h",
            ):
                with self.subTest(path=path, event=event):
                    self.assertIn(
                        "website",
                        native.plan_checks(CATALOGUE, [path], event=event)["jobs"],
                        "Run the website tests that read this native source",
                    )
            unrelated = native.plan_checks(CATALOGUE, ["products/kindred/engine/src/engine.cpp"], event=event)
            self.assertNotIn("website", unrelated["jobs"])

    def test_showcase_product_lists_agree(self):
        showcase = native.ROOT / "factory/showcase"
        built = re.findall(
            r'add_subdirectory\("\$\{STUDIO_ROOT\}/products/([^"/]+)"', (showcase / "CMakeLists.txt").read_text()
        )
        rendered = re.findall(r'\{"([^"]+)", render\w+Clips\}', (showcase / "render_showcase.cpp").read_text())
        script = ast.parse((showcase / "build_showcase.py").read_text())
        imported = [
            alias.name
            for node in script.body
            if isinstance(node, ast.ImportFrom) and node.module == "native"
            for alias in node.names
        ]
        self.assertEqual(tuple(built), native.SHOWCASE_PRODUCTS)
        self.assertEqual(tuple(rendered), native.SHOWCASE_PRODUCTS)
        self.assertIn("SHOWCASE_PRODUCTS", imported)
        self.assertLessEqual(set(native.SHOWCASE_PRODUCTS), set(CATALOGUE))
        for source in native.SHOWCASE_SOURCES:
            self.assertTrue((native.ROOT / source).is_dir(), source)

    def test_format_job_checks_the_trees_native_formats(self):
        workflow = (native.ROOT / ".github/workflows/native.yml").read_text()
        match = re.search(r"git-clang-format(?:-\d+)? .*? -- (.*?) \\$", workflow, re.M)
        self.assertIsNotNone(
            match,
            "native.yml's format job no longer has a 'git-clang-format ... -- <trees> \\' line; "
            "update this test to read its pathspec",
        )
        assert match is not None
        pathspec = match.group(1).split()
        self.assertEqual(
            pathspec,
            [tree.rstrip("/") for tree in native.FORMATTED],
            ".github/workflows/native.yml's git-clang-format pathspec and FORMATTED in factory/quality/native.py "
            "must list the same trees; edit one to match the other",
        )

    def test_a_pull_requests_run_ends_after_studio_pr_checks(self):
        workflow = (native.ROOT / ".github/workflows/native.yml").read_text()
        jobs = dict(
            re.findall(r"\n  ([\w-]+):\n(.*?)(?=\n  [\w-]+:\n|\Z)", workflow[workflow.index("\njobs:\n") :], re.S)
        )
        (required,) = [job for job, body in jobs.items() if re.search(r"^    name: Studio PR checks$", body, re.M)]
        after = [
            job
            for job, body in jobs.items()
            if re.search(rf"^    needs: (?:{required}|\[[^\]]*\b{required}\b[^\]]*\])$", body, re.M)
            and not re.search(
                r"^    if: .*event_name != 'pull_request'|^    if: .*event_name == '(?!pull_request)", jobs[job], re.M
            )
        ]
        self.assertTrue(
            after,
            "GitHub decides whether to auto-merge as a pull request's checks finish, and can read "
            "Studio PR checks as still running for seconds after it passes, then never tries "
            "again. Keep a job in native.yml that needs it and runs on pull_request, so the run "
            "ends after its result has settled.",
        )

    def test_linux_only_inputs_rebuild_every_product_on_ubuntu_alone(self):
        for path in sorted(native.LINUX_TOOLCHAIN):
            with self.subTest(path=path):
                plan = native.plan_checks(self.products, [path])
                expected = ["ubuntu"]
                if path.endswith(".py"):
                    expected.append("python")
                if path.startswith("factory/"):
                    expected.append("factory")
                self.assertEqual(plan["jobs"], expected)
                self.assertEqual(plan["products"], self.products)
                self.assertEqual((plan["macos"], plan["windows"]), ([], []))
        for path in ("cmake/apt-install.sh", ".github/actions/apt-packages/action.yml"):
            with self.subTest(path=path):
                apt = native.plan_checks(self.products, [path])
                self.assertEqual(
                    apt["jobs"], ["ubuntu", "format", "realtime", "modules", "stage-app", "website", "factory"]
                )
                self.assertEqual((apt["macos"], apt["windows"]), ([], []))
                self.assertEqual(
                    native.refresh_checks(self.products, [path])["jobs"], ["ubuntu", "realtime", "modules"]
                )

    def test_header_checks_consumers_and_source_change_only_checks_its_translation_unit(self):
        sources = {"products/p/src/a.cpp", "products/p/src/b.cpp", "modules/dsp/tests/Gain.cpp"}
        self.assertEqual(native.lint_inputs("p", sources, ["products/p/src/a.cpp"]), {"products/p/src/a.cpp"})
        # Without Ninja's record of what each unit read, a header checks every unit that could read it.
        self.assertEqual(native.lint_inputs("p", sources, ["products/p/src/a.h"]), sources)
        self.assertEqual(native.lint_inputs("p", sources, ["modules/dsp/include/gain.h"]), sources)
        self.assertEqual(native.lint_inputs("p", sources, ["products/other/src/a.h"]), set())

    def test_on_a_pull_request_a_header_checks_only_the_units_that_read_it(self):
        sources = {"products/p/src/a.cpp", "products/p/src/b.cpp", "modules/dsp/tests/Gain.cpp"}
        depends = {
            "products/p/src/a.cpp": {"products/p/src/a.cpp", "products/p/src/a.h", "modules/dsp/include/gain.h"},
            "products/p/src/b.cpp": {"products/p/src/b.cpp", "modules/dsp/third_party/hiir/x.h"},
            "modules/dsp/tests/Gain.cpp": {"modules/dsp/tests/Gain.cpp", "modules/dsp/include/gain.h"},
        }

        def check(*changes):
            return native.lint_inputs("p", sources, list(changes), depends)

        self.assertEqual(check("products/p/src/a.h"), {"products/p/src/a.cpp"})
        self.assertEqual(check("modules/dsp/include/gain.h"), {"products/p/src/a.cpp", "modules/dsp/tests/Gain.cpp"})
        self.assertEqual(check("modules/dsp/third_party/hiir/x.h"), {"products/p/src/b.cpp"})
        self.assertEqual(
            check("products/p/src/b.cpp", "web/a.ts", "studio.json", "products/p/presets/A.json"),
            {"products/p/src/b.cpp"},
        )
        # The lint driver's selection is native.py's own tests' to check.
        self.assertEqual(check("factory/quality/native.py"), set())
        # What sets every unit's flags, or what every check reads, checks them all: native.yml names the clang and
        # clang-tidy, so a version bump is checked before it reaches main.
        for path in (
            "products/p/CMakeLists.txt",
            "cmake/StudioProject.cmake",
            "cmake/Product.cpp.in",
            "cmake/native-presets.json",
            "modules/dsp/CMakeLists.txt",
            ".clang-tidy",
            "cmake/RunTidy.cmake",
            "cmake/ubuntu-26.04-packages.txt",
            ".github/workflows/native.yml",
            ".github/actions/ubuntu-product/action.yml",
        ):
            with self.subTest(path=path):
                self.assertEqual(check(path), sources)
        self.assertEqual(check("products/other/CMakeLists.txt"), set())
        # A unit Ninja has no record of is checked when any header changes.
        partial = {s: d for s, d in depends.items() if s != "products/p/src/b.cpp"}
        self.assertEqual(
            native.lint_inputs("p", sources, ["products/p/src/a.h"], partial),
            {"products/p/src/a.cpp", "products/p/src/b.cpp"},
        )

    def test_build_depends_reads_ninjas_deps_log_into_repository_paths(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            build = root / "products/p/build/ci"
            build.mkdir(parents=True)
            listing = (
                "src/CMakeFiles/a.dir/a.cpp.o: #deps 3, deps mtime 1 (VALID)\n"
                "    ../../src/a.cpp\n    ../../../../modules/dsp/include/gain.h\n    /usr/include/stdio.h\n\n"
                "src/CMakeFiles/t.dir/a.cpp.o: #deps 1, deps mtime 1 (VALID)\n    ../../src/a.h\n\n"
            )
            ran = []

            def fake(command, **kwargs):
                ran.append(command)
                return subprocess.CompletedProcess(command, 0, listing, "")

            outputs = {
                "products/p/src/a.cpp": {
                    str(build / "src/CMakeFiles/a.dir/a.cpp.o"),
                    str(build / "src/CMakeFiles/t.dir/a.cpp.o"),
                },
                "products/p/src/b.cpp": {str(build / "src/CMakeFiles/b.dir/b.cpp.o")},
            }
            with unittest.mock.patch("subprocess.run", fake):
                depends = native.build_depends(build, outputs, root=root, ninja="ninja")
            self.assertEqual(ran, [["ninja", "-C", str(build), "-t", "deps"]])
            self.assertEqual(
                depends,
                {"products/p/src/a.cpp": {"products/p/src/a.cpp", "products/p/src/a.h", "modules/dsp/include/gain.h"}},
            )
            with unittest.mock.patch("subprocess.run", side_effect=OSError("no ninja")):
                self.assertIsNone(native.build_depends(build, outputs, root=root, ninja="ninja"))

    def test_one_product_of_a_run_checks_the_shared_modules_units(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            cmake = {
                "editor": "hba_product_setup(ED)\nhba_product_plugin(ED ui plugin)\n",
                "filter": "hba_product_setup(FL)\nhba_product_plugin(FL ui plugin)\n",
                "tool": "hba_product_setup(TL)\nadd_subdirectory(app)\n",
            }
            for product, text in cmake.items():
                (root / "products" / product).mkdir(parents=True)
                (root / "products" / product / "CMakeLists.txt").write_text(text)
            # The last product of the last batch, which has the fewest, unless it builds no editor.
            self.assertEqual(native.shared_lint_product(["editor tool", "filter"], root), "filter")
            self.assertEqual(native.shared_lint_product(["filter", "editor tool"], root), "editor")
            self.assertEqual(native.shared_lint_product(["tool"], root), "")
            self.assertEqual(native.shared_lint_product([], root), "")
            # A product with a saved session comes first: only its build compiles the recall tests.
            fixtures = root / "factory/release/fixtures"
            fixtures.mkdir(parents=True)
            (fixtures / "filter.vststate").touch()
            self.assertEqual(native.shared_lint_product(["filter", "editor tool"], root), "filter")
            self.assertEqual(native.shared_lint_product(["editor"], root), "editor")
        build = "/work/products/filter/build/ci"
        kit = f"{build}/studio-visage-ui/CMakeFiles/hba_studio_kit.dir"
        ui = f"{build}/studio-visage-ui/CMakeFiles/hba_visage_ui.dir"
        outputs = {
            "products/filter/src/a.cpp": {f"{build}/plugin/CMakeFiles/Filter.dir/src/a.cpp.o"},
            "modules/visage-ui/src/kit/tip.cpp": {f"{kit}/src/kit/tip.cpp.o"},
            "modules/visage-ui/src/movement_edit.cpp": {f"{ui}/src/movement_edit.cpp.o"},
            "modules/plugin-host/testing/clap_probe.cpp": {f"{build}/CMakeFiles/hba_clap_probe.dir/clap_probe.cpp.o"},
            # The product's own targets compile the host's sources and tests, from the same text in every product.
            "modules/plugin-host/src/system_trash.cpp": {f"{build}/plugin/CMakeFiles/Filter.dir/system_trash.cpp.o"},
            "modules/plugin-host/tests/UndoTests.cpp": {
                f"{build}/tests/CMakeFiles/hba_program_tests.dir/UndoTests.cpp.o"
            },
            native.RECALL_TESTS: {f"{build}/tests/CMakeFiles/hba_program_tests.dir/RecallTests.cpp.o"},
            # One product's tests alone compile this one, so no other product's check reads it.
            "modules/plugin-host/tests/JuceMenuTests.cpp": {
                f"{build}/tests/CMakeFiles/filter-tests.dir/JuceMenuTests.cpp.o"
            },
            "modules/dsp/tests/FilterTests.cpp": {f"{build}/tests/CMakeFiles/filter-tests.dir/FilterTests.cpp.o"},
            # One file in two compile contexts: the shared one and the product's.
            "modules/visage-ui/src/kit/text.cpp": {
                f"{kit}/src/kit/text.cpp.o",
                f"{build}/plugin/CMakeFiles/Filter.dir/text.cpp.o",
            },
            "modules/visage-ui/src/kit/hit.cpp": {f"{kit}/src/kit/hit.cpp.o"},
            "modules/visage-ui/src/kit/play.cpp": set(),
        }
        units = set(outputs) | {"modules/visage-ui/src/kit/shell.cpp"}
        depends = {
            unit: {unit, "products/filter/build/ci/_deps/visage-build/include/visage/ui.h"}
            for unit in units
            if unit != "modules/visage-ui/src/kit/tip.cpp"
        }
        depends["modules/visage-ui/src/kit/hit.cpp"].add("products/filter/build/ci/plugin/FilterPresets.h")
        depends["modules/visage-ui/src/kit/tip.cpp"] = {"modules/visage-ui/src/kit/tip.cpp"}
        depends["modules/plugin-host/tests/UndoTests.cpp"] |= {
            "cmake/include/studio/Product.h",
            "products/filter/build/ci/plugin/juce_binarydata_hba_studio_art/JuceLibraryCode/HbaStudioArt.h",
            "products/filter/build/ci/studio-visage-ui/hba_inter_fonts_generated/embedded/hba_fonts.h",
        }
        # The shared product checks only what every product compiles from the same text. A unit some products alone
        # compile, one that read a file of the product's own, and one with no recorded object or dependencies stay the
        # product's.
        kit_units = {
            "modules/visage-ui/src/kit/tip.cpp",
            "modules/visage-ui/src/movement_edit.cpp",
            "modules/plugin-host/testing/clap_probe.cpp",
        }
        host_units = {"modules/plugin-host/src/system_trash.cpp", "modules/plugin-host/tests/UndoTests.cpp"}
        shared = kit_units | host_units
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for slug, text in (("editor", "hba_product_plugin(ED)\n"), ("filter", "add_executable(filter-tests)\n")):
                (root / "products" / slug).mkdir(parents=True)
                (root / "products" / slug / "CMakeLists.txt").write_text(text)
            (root / "factory/release/fixtures").mkdir(parents=True)
            (root / "factory/release/fixtures/filter.vststate").touch()
            elsewhere = functools.partial(native.checked_elsewhere, "filter", units, "editor", outputs, root=root)
            # A product without the plug-in modules compiles the host's units against JUCE settings of its own.
            self.assertEqual(elsewhere(depends), kit_units)
            (root / "products/filter/CMakeLists.txt").write_text("hba_product_plugin(FL)\n")
            native.cmake_text.cache_clear()
            # The shared product has no saved session, so its build compiles no recall tests and nobody else would
            # check them.
            self.assertEqual(elsewhere(depends), shared)
            (root / "factory/release/fixtures/editor.vststate").touch()
            self.assertEqual(elsewhere(depends), shared | {native.RECALL_TESTS})
            # A header of the product's own keeps the unit with the one product that reads it.
            for own in ("products/filter/ui/src/theme.h", "products/filter/build/ci/plugin/studio/Product.h"):
                read = {**depends, "modules/plugin-host/tests/UndoTests.cpp": {own}}
                self.assertNotIn("modules/plugin-host/tests/UndoTests.cpp", elsewhere(read), own)
            # So does a change to its own compile settings, whose definitions the shared product's check never sees.
            for changed, expected in (
                (["products/filter/tests/CMakeLists.txt"], kit_units),
                (["products/editor/tests/CMakeLists.txt"], shared | {native.RECALL_TESTS}),
                (["products/filter/src/a.cpp"], shared | {native.RECALL_TESTS}),
                (["cmake/StudioProject.cmake"], shared | {native.RECALL_TESTS}),
            ):
                self.assertEqual(elsewhere(depends, changed), expected, changed)
        # A plan of one product names that product, which then checks every unit itself.
        alone = native.plan_checks(CATALOGUE, ["products/diptych/ui/src/deck.cpp"], event="merge_group")
        self.assertEqual((alone["products"], alone["lint_shared"]), (["diptych"], "diptych"))
        self.assertEqual(native.checked_elsewhere("diptych", units, alone["lint_shared"], outputs, depends), set())
        self.assertEqual(native.checked_elsewhere("filter", units, "editor", outputs, {}), set())
        self.assertEqual(native.checked_elsewhere("filter", units, "editor", {}, depends), set())
        self.assertEqual(native.checked_elsewhere("editor", units, "editor", outputs, depends), set())
        self.assertEqual(native.checked_elsewhere("filter", units, "", outputs, depends), set())
        self.assertEqual(native.checked_elsewhere("filter", units, None, outputs, depends), set())
        plan = native.plan_checks(CATALOGUE, ["modules/dsp/include/hba/dsp/gain.h"], event="pull_request")
        self.assertIn(plan["lint_shared"], plan["ubuntu_batches"][-1].split())
        self.assertTrue(native.builds_plugin_modules(plan["lint_shared"]))
        workflow = (native.ROOT / ".github/workflows/native.yml").read_text()
        self.assertIn("      lint_shared: ${{ steps.plan.outputs.lint_shared }}\n", workflow)
        ubuntu = workflow[workflow.index("\n  ubuntu:\n") : workflow.index("\n  realtime:\n")]
        self.assertIn(
            "      HBA_LINT_SHARED: ${{ fromJSON(needs.plan.outputs.lint_shared) }}\n",
            ubuntu,
            "Name the plan's lint_shared to every product of the Ubuntu job, or each checks the shared "
            "modules' units again",
        )

    def test_product_flags_cannot_change_a_target_linted_by_another_product(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            shutil.copy(native.ROOT / "cmake/StudioHelpers.cmake", root)
            (root / "kit.cpp").touch()
            (root / "CMakeLists.txt").write_text(
                "cmake_minimum_required(VERSION 3.25)\n"
                "project(probe LANGUAGES CXX)\n"
                "include(StudioHelpers.cmake)\n"
                "add_library(hba_studio_kit STATIC kit.cpp)\n"
                "add_library(product STATIC kit.cpp)\n"
                "hba_share_lint(hba_studio_kit)\n"
                "add_subdirectory(tests)\n"
            )
            (root / "tests").mkdir()
            for target in ("product", "hba_studio_kit"):
                with self.subTest(target=target):
                    (root / "tests/CMakeLists.txt").write_text(
                        f"target_compile_definitions({target} PRIVATE HBA_AUDIT_ONLY=1)\n"
                    )
                    run = subprocess.run(
                        ["cmake", "-S", ".", "-B", "build"], cwd=root, capture_output=True, text=True, check=False
                    )
                    if target == "product":
                        self.assertEqual(run.returncode, 0, run.stderr)
                    else:
                        self.assertNotEqual(run.returncode, 0)
                        self.assertIn("hba_studio_kit", run.stderr)
                        self.assertIn("COMPILE_DEFINITIONS", run.stderr)

    def test_the_shared_lint_product_builds_every_studio_wide_target(self):
        # A unit leaves a product's clang-tidy check only for a target the run's shared lint product builds too: one
        # the studio's own CMake defines, and the product's for nothing it links.
        studio = native.cmake_text(native.ROOT / "modules") + native.cmake_text(native.ROOT / "cmake")
        self.assertEqual(
            set(re.findall(r"\bhba_share_lint\((\w+)\)", studio)),
            native.SHARED_LINT_TARGETS,
            "Protect each shared lint target at its definition with hba_share_lint",
        )
        for target in sorted(native.SHARED_LINT_TARGETS):
            with self.subTest(target=target):
                self.assertRegex(
                    studio,
                    rf"add_(?:library|executable)\(\s*{target}\b",
                    f"{target} is in native.SHARED_LINT_TARGETS but no CMake under modules/ or cmake/ defines "
                    "it: list only targets every product that builds the plug-in modules compiles alike",
                )
                links = re.findall(rf"target_link_libraries\(\s*{target}\b([^)]*)\)", studio)
                self.assertFalse(
                    [line for line in links if "hba_studio_ui" in line],
                    f"{target} links hba_studio_ui, whose compiled identity is each product's own: take it "
                    "out of native.SHARED_LINT_TARGETS",
                )

    def test_every_plug_in_product_compiles_each_shared_lint_unit(self):
        # One product's clang-tidy check reads these for all, so they are what the studio's own CMake gives every product
        # that builds the plug-in modules, and nothing a single product adds.
        given = set()
        for path in ("cmake/StudioProject.cmake", "modules/plugin-host/CMakeLists.txt"):
            text = (native.ROOT / path).read_text().replace("${HBA_STUDIO_ROOT}/", "")
            text = text.replace("${CMAKE_CURRENT_SOURCE_DIR}/", "modules/plugin-host/")
            given |= set(re.findall(r'"(modules/plugin-host/[^"$]+\.cpp)"', text))
        given.discard("modules/plugin-host/testing/clap_probe.cpp")  # hba_clap_probe, in SHARED_LINT_TARGETS
        self.assertEqual(
            given,
            native.SHARED_LINT_UNITS,
            "List in native.SHARED_LINT_UNITS exactly the plug-in host units the studio's CMake adds to every product",
        )

    def test_products_on_one_runner_hold_their_shared_units_to_the_same_text(self):
        unit = "modules/plugin-host/tests/UndoTests.cpp"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "unit.cpp").write_text(
                "extern const char* const name;\n#ifdef PRODUCT_NAME\nconst char* shown = PRODUCT_NAME;\n"
                "#else\nconst char* shown = name;\n#endif\n"
            )

            def hold(product, *definitions):
                command = f"c++ {' '.join(definitions)} -I products/{product} -o {product}.o -c unit.cpp"
                native.same_text(product, {unit: [{"command": command, "directory": tmp}]}, root / "text")

            # A definition the unit never reads, such as JUCE's JucePlugin_ ones, does not change its text.
            hold("filter", "-DJucePlugin_Name=Filter")
            hold("editor", "-DJucePlugin_Name=Editor")
            with self.assertRaises(SystemExit) as refused:
                hold("editor", "-DPRODUCT_NAME='\"Editor\"'")
            self.assertIn(unit, str(refused.exception))
            self.assertIn('editor: const char* shown = "Editor";', str(refused.exception))
            self.assertIn("filter: const char* shown = name;", str(refused.exception))
        workflow = (native.ROOT / ".github/workflows/native.yml").read_text()
        ubuntu = workflow[workflow.index("\n  ubuntu:\n") : workflow.index("\n  realtime:\n")]
        self.assertIn(
            'echo "HBA_SAME_TEXT=$RUNNER_TEMP/same-text" >> "$GITHUB_ENV"\n',
            ubuntu,
            "Give the Ubuntu job's products one HBA_SAME_TEXT folder, or a per-product value can reach a unit that "
            "only one product's clang-tidy check reads",
        )

    def test_only_main_runs_full_clang_tidy(self):
        workflow = (native.ROOT / ".github/workflows/native.yml").read_text()
        self.assertEqual(
            [line.strip() for line in workflow.splitlines() if "lint_base=" in line],
            [
                'if [ "$EVENT" = pull_request ] || [ "$EVENT" = merge_group ]; then echo "lint_base=$BASE" >> "$GITHUB_OUTPUT"; fi'
            ],
            "Pass lint_base on pull requests and merge_group (Ninja deps lints every changed unit and header "
            "consumer), and leave lint_base empty on main so main checks every translation unit",
        )
        self.assertIn("      lint_base: ${{ steps.plan.outputs.lint_base }}\n", workflow)
        self.assertNotIn("quality-base: ${{ needs.plan.outputs.base }}", workflow)

    def test_docs_only_and_web_changes_do_not_wait_for_an_unselected_plugin(self):
        self.assertEqual(native.plan_checks(self.products, ["README.md"])["jobs"], [])
        self.assertEqual(native.plan_checks(self.products, ["web/src/index.ts"])["jobs"], ["website"])
        # The website's tests read these files from outside web/.
        for path in (
            "products/cutline/presets/99 New.json",
            "products/cutline/fills/new.json",
            "products/pole-field/core/src/factory_cubes_data.cpp",
            "products/pole-field/engine/src/pole_zero.h",
            "modules/dsp/include/hba/dsp/adaa.h",
            "products/kick-stencil/ui/src/theme.h",
            "products/kick-stencil/LICENSE",
            "factory/release/store.py",
            "factory/release/linux.sh",
            "factory/release/linux-bundle.sh",
            "factory/release/fixtures/store/answer.json",
            "modules/core/include/hba/core/history.h",
            "cmake/Product.cpp.in",
            "factory/catalog.py",
            "modules/core/include/hba/core/mutate.h",
            "products/kick-stencil/plugin/src/PluginProcessor.h",
            "products/kick-stencil/plugin/src/Presets.cpp",
            "products/kick-stencil/core/include/dt/params.h",
        ):
            self.assertIn("website", native.plan_checks(self.products, [path])["jobs"], path)
        self.assertEqual(
            native.plan_checks(self.products, ["products/kick-stencil/LICENSE"])["jobs"], ["website", "factory"]
        )
        self.assertEqual(
            native.plan_checks(self.products, ["factory/release/release.py"])["jobs"], ["python", "website", "factory"]
        )
        self.assertEqual(
            native.plan_checks(self.products, ["products/pole-field/docs/releases/2.md"])["jobs"],
            ["website", "factory"],
        )
        plan = native.plan_checks(self.products, ["products/future-instrument/core/new.cpp"])
        self.assertEqual(plan["products"], ["future-instrument"])
        self.assertEqual(plan["macos"], ["future-instrument"])
        self.assertEqual(plan["windows"], ["future-instrument"])
        self.assertEqual(set(plan["jobs"]), {"ubuntu", "format", "realtime", "windows", "macos"})

    def test_a_change_to_the_stage_screen_runs_its_own_job_and_builds_no_plug_in(self):
        app = [
            "products/stage/app/main/hub.mjs",
            "products/stage/app/src/App.tsx",
            "products/stage/app/skill/SCENE.md",
            "products/stage/app/package-lock.json",
            "products/stage/app/tests/boundary.mjs",
        ]
        for event in native.EVENTS:
            for changes in (*([path] for path in app), app):
                with self.subTest(event=event, changes=changes):
                    plan = native.plan_checks(CATALOGUE, changes, event=event)
                    self.assertEqual(plan["jobs"], ["stage-app"])
                    self.assertEqual((plan["products"], plan["realtime"], plan["windows"], plan["macos"]), ([],) * 4)
            with self.subTest(event=event, changes="the plug-in's own code, alone and with the app's"):
                link = "products/stage/plugin/src/ScreenLink.cpp"
                alone = native.plan_checks(CATALOGUE, [link], event=event)
                self.assertNotIn("stage-app", alone["jobs"])
                self.assertEqual(alone["products"], ["stage"])
                both = native.plan_checks(CATALOGUE, [link, app[0]], event=event)
                expected = [job for job in native.JOB_ORDER if job in {*alone["jobs"], "stage-app"}]
                self.assertEqual(both, {**alone, "jobs": expected})
            with self.subTest(event=event, changes="the job itself"):
                workflow = ".github/workflows/stage-app.yml"
                self.assertEqual(
                    native.plan_checks(CATALOGUE, [workflow], event=event)["jobs"], ["stage-app", "factory"]
                )

    def test_no_plug_in_build_reads_the_stage_screen(self):
        folder = native.ROOT / native.STAGE_APP
        self.assertTrue((folder / "package.json").is_file(), "STAGE_APP in native.py names the Stage Screen's folder")
        for path in (native.ROOT / "cmake", folder.parent):
            for line in re.sub(r"#.*", "", native.cmake_text(path)).splitlines():
                self.assertNotRegex(
                    line,
                    r"(?<![\w-])app/",
                    "A plug-in's build or test reads the Stage Screen. A change there builds no plug-in "
                    "(STAGE_APP in native.py), so take the file from somewhere else, or select the product for it",
                )

    def test_a_parameter_reference_change_runs_the_manual_and_the_product_test_that_writes_it(self):
        for slug in CATALOGUE:
            path = f"products/{slug}/docs/parameters.json"
            with self.subTest(path=path):
                plan = native.plan_checks(CATALOGUE, [path])
                self.assertIn("website", plan["jobs"])
                self.assertEqual(plan["products"], [slug])
        # The website's changelog and digest are read from release notes.
        self.assertIn(
            "website", native.plan_checks(CATALOGUE, ["products/kick-stencil/docs/releases/1.0.0.md"])["jobs"]
        )

    def test_manual_edits_run_the_native_tests_that_read_them(self):
        for product, engine in (("kindred", True), ("afterbar", False)):
            for event in native.EVENTS:
                with self.subTest(product=product, event=event):
                    plan = native.plan_checks(CATALOGUE, [f"products/{product}/README.md"], event=event)
                    self.assertEqual(plan["products"], [product], "Run the native test that opens this manual")
                    self.assertIn("website", plan["jobs"])
                    if event != "pull_request":
                        self.assertEqual(plan["realtime"], [product] if engine else [])
                        self.assertEqual(plan["macos"], [product])
                        self.assertEqual(plan["windows"], [product])
        self.assertEqual(native.plan_checks(CATALOGUE, ["products/diptych/README.md"])["jobs"], ["website"])
        mixed = native.plan_checks(CATALOGUE, ["products/kindred/README.md", "products/afterbar/README.md"])
        self.assertEqual(set(mixed["products"]), {"afterbar", "kindred"})
        self.assertEqual(mixed["realtime"], ["kindred"])

    def test_a_change_to_a_manual_or_requirements_input_runs_the_website(self):
        for path in (
            "products/kick-stencil/README.md",
            "products/kick-stencil/plugin/src/PluginModel.cpp",
            "products/livecut-redux/src/PluginModel.cpp",
            "products/afterbar/Transport.h",
            "products/afterbar/tests/WordsTests.cpp",
            "products/cutline/plugin/src/Presets.h",
            "products/livecut-redux/src/Presets.h",
            "modules/plugin-host/include/hba/host/studio_preset_bank.h",
            "factory/release/pluginval.sh",
            "factory/release/clap-validator.sh",
            "factory/release/former-names.json",
            "factory/release/installer-history.json",
            "products/kindred/plugin/src/Processor.h",
            "products/diptych/plugin/CMakeLists.txt",
            "products/diptych/ui/CMakeLists.txt",
            "film/series/direction.json",
            "film/series/effects/chapters.json",
            "film/series/listening.json",
            "film/series/takes/cuts.json",
            "film/src/Root.tsx",
            "film/src/Sessions.tsx",
            ".claude/skills/hba-product-media/scripts/profiles.json",
        ):
            with self.subTest(path=path):
                self.assertTrue((native.ROOT / path).is_file(), f"{path} has moved: name a file the website reads")
                plan = native.plan_checks(CATALOGUE, [path], event="pull_request")
                self.assertIn("website", plan["jobs"], f"Add {path} to WEBSITE_INPUTS in native.py")
        self.assertEqual(native.plan_checks(CATALOGUE, ["products/kick-stencil/README.md"])["jobs"], ["website"])

    def test_a_change_to_code_the_course_quotes_runs_the_website(self):
        course = (native.ROOT / "web/lib/blind-corner.ts").read_text(encoding="utf-8")
        quoted = set(re.findall(r'source: \[\s*"((?:modules|products)/[^"]+)"', course))
        self.assertGreaterEqual(len(quoted), 4, "The course quotes its sources another way: read them here as it does")
        for path in sorted(quoted):
            for event in native.EVENTS:
                with self.subTest(path=path, event=event):
                    self.assertIn("website", native.plan_checks(CATALOGUE, [path], event=event)["jobs"])

    def test_the_sparse_checkouts_that_plan_hold_every_website_file_the_planner_reads(self):
        text = (native.ROOT / ".github/workflows/native.yml").read_text(encoding="utf-8")
        lists = [
            [line.strip() for line in block.splitlines()]
            for block in re.findall(r"sparse-checkout: \|\n((?: {12}\S.*\n)+)", text)
        ]
        planning = [paths for paths in lists if "/web/lib/" in paths]
        self.assertEqual(len(planning), 2, "The plan and python jobs run these tests from a sparse checkout")
        for paths in planning:
            for path in ("web/lib/native-sources.json", *native.QUOTING_LESSONS):
                with self.subTest(path=path):
                    self.assertIn(f"/{path}", paths, f"Add /{path} to native.yml's sparse checkouts")

    def test_a_change_to_what_the_film_tests_read_runs_them(self):
        # From git's list: the planning job's sparse checkout holds none of the website's lessons.
        tracked = set(repo_rules.tracked_files(vendored=True))
        for path in (
            "film/YouTube.txt",
            "film/edit.json",
            "film/footage/cuts.json",
            "film/learn/edits.json",
            "film/learn/track/cuts.json",
            "film/series/direction.json",
            "film/series/screening/layout.html",
            "film/series/screening/screen.js",
            "film/series/screening/style.css",
            ".claude/skills/hba-product-media/scripts/profiles.json",
            "factory/release/former-names.json",
            "web/lib/practice-charts.json",
            "web/public/learn/cutline/part.mid",
            "web/public/learn/cutline/audio/backing.flac",
            "web/public/learn/lumenverb/audio/x.flac",
            "web/public/learn/lumenverb/audio/y.flac",
            "web/public/learn/lumenverb/audio/z.flac",
        ):
            for event in native.EVENTS:
                with self.subTest(path=path, event=event):
                    self.assertIn(path, tracked, f"{path} has moved: name a file the film tests read")
                    self.assertIn("python", native.plan_checks(CATALOGUE, [path], event=event)["jobs"])
        self.assertNotIn("python", native.plan_checks(CATALOGUE, ["film/series/README.md"])["jobs"])

    def test_a_suite_that_finds_no_tests_fails(self):
        presets = json.loads((native.ROOT / "cmake/native-presets.json").read_text(encoding="utf-8"))["testPresets"]
        shared = next(preset for preset in presets if preset["name"] == "tests")
        self.assertEqual(
            shared["execution"].get("noTestsAction"), "error", "A build that loses its tests must not pass"
        )
        for preset in presets:
            with self.subTest(preset=preset["name"]):
                self.assertEqual(preset.get("execution", {}).get("noTestsAction", "error"), "error")
        for path in (*sorted((native.ROOT / ".github").rglob("*.yml")), native.ROOT / "cmake/windows-release.ps1"):
            for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
                if "ctest --test-dir" in line:
                    with self.subTest(path=path.name, line=number):
                        self.assertIn("--no-tests=error", line, "ctest passes on an empty build folder without it")

    def test_the_automation_guide_runs_the_test_that_holds_it_to_the_parameters(self):
        for event in native.EVENTS:
            self.assertIn("factory", native.plan_checks(CATALOGUE, ["docs/Host-Automation.md"], event=event)["jobs"])

    def record_fixture(self, path, before, after):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        root = Path(directory.name)
        file = root / path
        file.parent.mkdir(exist_ok=True, parents=True)
        file.write_text(json.dumps(before))
        for args in (
            ["init", "-q"],
            ["add", path],
            ["-c", "user.name=test", "-c", "user.email=test@example.com", "commit", "-qm", "base"],
        ):
            subprocess.run(["git", *args], cwd=root, check=True)
        file.write_text(json.dumps(after))
        return root

    def test_catalogue_records_select_the_active_owners_alongside_other_changes(self):
        studio = native.catalog.studio()
        previous = native.catalog.studio()
        previous["products"]["afterbar"]["stage"] = "experiment"
        identity = native.catalog.studio()
        identity["products"]["kick-stencil"]["bundle"] += ".new"
        added = native.catalog.studio()
        added["products"]["new-synth"] = {
            **studio["products"]["kick-stencil"],
            "name": "New Synth",
            "bundle": "studio.new",
            "pluginCode": "Nsyn",
        }
        retired = native.catalog.studio()
        kick_stencil_old = retired["products"].pop("kick-stencil")
        retired["archive"]["kick-stencil"] = {
            "name": kick_stencil_old["name"],
            "bundle": kick_stencil_old["bundle"],
            "manufacturerCode": kick_stencil_old["manufacturerCode"],
            "pluginCode": kick_stencil_old["pluginCode"],
            "license": kick_stencil_old["license"],
            "finalRelease": "datum/v1.0.0",
            "retired": "2026-12-14",
        }
        pair = native.catalog.studio()
        pair["products"]["kick-stencil"]["name"] = "New Kick Stencil"
        pair["products"]["afterbar"]["companions"] = {
            "Link": {"name": "Link", "bundle": "a.link", "pluginCode": "Link"}
        }
        for before, after, more, selected in (
            (previous, studio, [], ["afterbar"]),
            (studio, identity, [], ["kick-stencil"]),
            (studio, added, [], ["new-synth"]),
            (studio, retired, [], []),
            (studio, pair, [], ["kick-stencil", "afterbar"]),
            (previous, studio, ["products/kick-stencil/tests/test.cpp"], ["kick-stencil", "afterbar"]),
            (previous, studio, ["products/kymogram/core/include/vn/filter.h"], ["diptych", "kymogram", "afterbar"]),
        ):
            root = self.record_fixture("studio.json", before, after)
            plans = {}
            for event in native.EVENTS:
                with self.subTest(event=event, selected=selected):
                    plan = native.plan_checks(
                        list(native.catalog.products(root)), ["studio.json", *more], root=root, event=event, base="HEAD"
                    )
                    plans[event] = plan
                    self.assertCountEqual(plan["products"], selected)
                    platforms = event != "pull_request" and selected
                    self.assertCountEqual(plan["macos"], selected if platforms else [])
                    self.assertCountEqual(plan["windows"], selected if selected else [])
                    self.assertEqual(plan["windows_skip_tests"], event == "pull_request" and bool(selected))
                    jobs = ["ubuntu", "format"] if selected else []
                    if platforms:
                        jobs += ["realtime", "windows", "macos"]
                    elif selected:
                        jobs.append("windows")
                    self.assertEqual(set(plan["jobs"]), {*jobs, "python", "website", "factory"})
            self.assertEqual(plans["merge_group"], plans["main"])

    def test_catalogue_needs_complete_comparable_records(self):
        studio = native.catalog.studio()
        for old in (
            dict(studio, publisher="Other"),
            dict(studio, unknown=True),
            dict(studio, products=[]),
            dict(studio, products={"afterbar": {}}),
            dict(studio, archive={"ligature": None}),
            None,
        ):
            root = self.record_fixture("studio.json", old, studio)
            plan = native.plan_checks(CATALOGUE, ["studio.json"], root=root, base="HEAD")
            self.assertEqual(plan["products"], CATALOGUE)
        broken = {
            **studio,
            "products": {
                **studio["products"],
                "kick-stencil": {
                    **studio["products"]["kick-stencil"],
                    "companions": {"Link": {"name": "", "bundle": None, "pluginCode": "Link"}},
                },
            },
        }
        root = self.record_fixture("studio.json", studio, broken)
        self.assertEqual(native.plan_checks(CATALOGUE, ["studio.json"], root=root, base="HEAD")["products"], CATALOGUE)
        plan = native.plan_checks(CATALOGUE, ["studio.json"], root=root, base="missing")
        self.assertEqual(plan["products"], CATALOGUE)
        root = self.record_fixture("studio.json", studio, studio)
        (root / "studio.json").write_text("{")
        with unittest.mock.patch("sys.stderr") as warning:
            plan = native.plan_checks(CATALOGUE, ["studio.json"], root=root, base="HEAD")
        self.assertEqual(plan, native.plan_checks(CATALOGUE, None))
        warning.write.assert_called()
        with self.assertRaises(ValueError):
            native.catalog.products(root)

    def test_allowances_select_both_sides_of_changed_tests_in_catalogue_order(self):
        path = "cmake/test-budget/allowance.json"
        strike = {"product": "strike-body", "test": "hit", "seconds": 150, "reason": "Full bank"}
        tract = dict(strike, product="tract-form", test="sweep", seconds=120)
        pair = [strike, tract]
        for before, after, extra, selected in (
            ([strike], pair, [], ["tract-form"]),
            (pair, [tract], [], ["strike-body"]),
            (pair, [dict(strike, seconds=210), dict(tract, seconds=300)], [], ["tract-form", "strike-body"]),
            (pair, [dict(strike, product="kick-stencil"), tract], [], ["strike-body", "kick-stencil"]),
            (pair, [strike, dict(tract, test="another sweep")], [], ["tract-form"]),
            (pair, [dict(strike, reason="Every preset"), tract], [], ["strike-body"]),
            (pair, [tract, strike], [], []),
            (pair, [tract], ["products/kick-stencil/engine/src/Voice.cpp"], ["strike-body", "kick-stencil"]),
        ):
            root = self.record_fixture(path, {"allowance": before}, {"allowance": after})
            plans = {}
            for event in native.EVENTS:
                with self.subTest(event=event, after=after, extra=extra):
                    plan = native.plan_checks(CATALOGUE, [path, *extra], root=root, event=event, base="HEAD")
                    plans[event] = plan
                    self.assertEqual(plan["products"], selected)
                    platforms = event != "pull_request" and selected
                    self.assertEqual(plan["macos"], native.longest_first(selected) if platforms else [])
                    pr_windows = ["kick-stencil"] if event == "pull_request" and extra else []
                    self.assertEqual(plan["windows"], selected if platforms else pr_windows)
                    self.assertEqual(plan["windows_skip_tests"], bool(pr_windows))
                    jobs = ["ubuntu", "format"] if selected else []
                    if platforms:
                        jobs += ["realtime", "windows", "macos"]
                    elif pr_windows:
                        jobs.append("windows")
                    self.assertEqual(plan["jobs"], jobs)
                    self.assertFalse(plan["research_gain"])
            self.assertEqual(plans["merge_group"], plans["main"])

    def test_catalogue_and_budget_selections_add_up_and_both_need_a_readable_base(self):
        path = "cmake/test-budget/allowance.json"
        root = self.record_fixture(
            path,
            {"allowance": []},
            {"allowance": [{"product": "kick-stencil", "test": "hit", "seconds": 90, "reason": "Full bank"}]},
        )
        studio = native.catalog.studio()
        file = root / "studio.json"
        file.write_text(json.dumps(studio))
        subprocess.run(["git", "add", "studio.json"], cwd=root, check=True)
        subprocess.run(
            ["git", "-c", "user.name=test", "-c", "user.email=test@example.com", "commit", "-qm", "catalogue"],
            cwd=root,
            check=True,
        )
        studio["products"]["afterbar"]["bundle"] += ".new"
        file.write_text(json.dumps(studio))
        for event in native.EVENTS:
            paths = ["studio.json", path]
            plan = native.plan_checks(CATALOGUE, paths, root=root, event=event, base="HEAD")
            self.assertEqual(plan["products"], ["kick-stencil", "afterbar"])
            self.assertEqual(plan["jobs"][-2:], ["website", "factory"])
            with unittest.mock.patch("sys.stderr"):
                plan = native.plan_checks(CATALOGUE, paths, root=root, event=event, base="HEAD^")
            self.assertEqual(plan, native.plan_checks(CATALOGUE, None, event=event))

    def test_budget_interpreter_and_presets_stay_shared(self):
        path = "cmake/test-budget/allowance.json"
        root = self.record_fixture(path, {"allowance": []}, {"allowance": []})
        for shared in (
            "cmake/test-budget/CMakeLists.txt",
            "cmake/native-test-presets.json",
            "cmake/native-presets.json",
        ):
            for event in native.EVENTS:
                plan = native.plan_checks(CATALOGUE, [path, shared], root=root, event=event, base="HEAD")
                self.assertEqual(plan, native.plan_checks(CATALOGUE, [shared], event=event))
                self.assertEqual(plan["products"], CATALOGUE)

    def test_unknown_or_invalid_allowances_report_the_problem_and_request_full_checks(self):
        path = "cmake/test-budget/allowance.json"
        row = {"product": "kick-stencil", "test": "hit", "seconds": 90, "reason": "Full bank"}
        good = {"allowance": [row]}
        for bad in (
            None,
            {},
            {"allowance": {}},
            dict(good, unknown=[]),
            {"allowance": [row, row]},
            *(
                {"allowance": [value]}
                for value in (
                    None,
                    {},
                    dict(row, extra=True),
                    dict(row, product="gone"),
                    dict(row, test=""),
                    dict(row, reason=" "),
                    dict(row, seconds=True),
                    dict(row, seconds=-1),
                )
            ),
        ):
            root = self.record_fixture(path, good, bad)
            with self.subTest(bad=bad), unittest.mock.patch("sys.stderr") as warning:
                plan = native.plan_checks(CATALOGUE, [path], root=root, base="HEAD")
                self.assertEqual(plan, native.plan_checks(CATALOGUE, None))
                warning.write.assert_called()
        root = self.record_fixture(path, {"allowance": [dict(row, product="unknown")]}, good)
        for base in ("HEAD", "missing"):
            for event in native.EVENTS:
                with self.subTest(base=base, event=event), unittest.mock.patch("sys.stderr") as warning:
                    plan = native.plan_checks(CATALOGUE, [path], root=root, event=event, base=base)
                    self.assertEqual(plan, native.plan_checks(CATALOGUE, None, event=event))
                    warning.write.assert_called()

    def test_version_only_changes_keep_release_checks_and_real_native_changes(self):
        product = "products/tract-form/CMakeLists.txt"
        paths = [product, "products/tract-form/docs/releases/1.1.2.md"]
        self.assertEqual(native.plan_checks(self.products, paths, {product})["jobs"], ["website", "factory"])
        mixed = native.plan_checks(self.products, [*paths, "products/pole-field/engine.cpp"], {product})
        self.assertEqual(mixed["products"], ["pole-field"])
        self.assertIn("factory", mixed["jobs"])

    def test_only_the_numeric_project_version_may_change(self):
        old = b"project(Synth VERSION 1.0.0 LANGUAGES C CXX)\nset(SIZE 8)\n"
        new = old.replace(b"1.0.0", b"1.1.2")
        self.assertTrue(native.only_project_version_changed(old, new))
        for other in (
            old,
            b"",
            new + b"# comment\n",
            new.replace(b"Synth", b"Synth2"),
            new.replace(b"C CXX", b"C"),
            new.replace(b"SIZE 8", b"SIZE 9"),
            new.replace(b"1.1.2", b"1.1"),
            new + new,
        ):
            self.assertFalse(native.only_project_version_changed(old, other))

    def test_windows_patch_and_test_select_only_their_native_consumers(self):
        products = ["livecut-redux", "cutline", "torus-glide", "pole-field"]
        patch = "cmake/patches/windows/visage.cmake"
        regression = "modules/plugin-host/tests/windows/WindowsGlyphLifetimeTests.cpp"
        plan = native.plan_checks(products, [patch, regression])
        self.assertEqual(set(plan["jobs"]), {"format", "windows", "livecut"})
        self.assertEqual(plan["windows"], products[1:])
        self.assertFalse(plan["windows_editor_only"])
        self.assertTrue(plan["livecut_windows_only"])
        combined = native.plan_checks(products, [patch, "products/livecut-redux/core/audio.cpp"])
        self.assertFalse(combined["livecut_windows_only"])
        self.assertEqual(combined["products"], ["livecut-redux"])
        self.assertIn("realtime", combined["jobs"])

    def test_windows_editor_target_is_selected_without_replacing_product_coverage(self):
        products = CATALOGUE
        directory = "modules/plugin-host/tests/windows/"
        for name in ("WindowsEditorLifetimeTests.cpp", "WindowsGlyphLifetimeTests.cpp", "CMakeLists.txt"):
            with self.subTest(name=name):
                plan = native.plan_checks(products, [directory + name])
                self.assertEqual(set(plan["jobs"]), {"format", "windows"})
                self.assertEqual(plan["windows"], ["torus-glide"])
                self.assertTrue(plan["windows_editor_only"])

        test = directory + "WindowsEditorLifetimeTests.cpp"
        other = native.plan_checks(products, [test, "products/cutline/ui/src/Grid.cpp"])
        self.assertEqual(set(other["windows"]), {"cutline", "torus-glide"})
        self.assertTrue(other["windows_editor_only"])
        adapter = native.plan_checks(products, [test, "products/torus-glide/plugin/src/PluginEditor.cpp"])
        self.assertFalse(adapter["windows_editor_only"])
        shared = native.plan_checks(products, [test, "modules/plugin-host/include/hba/host/plugin_editor.h"])
        visage = [p for p in products if p != "afterbar"]
        self.assertEqual(shared["products"], visage)
        self.assertEqual(shared["windows"], [p for p in visage if p != "livecut-redux"])
        self.assertIn("livecut", shared["jobs"])
        self.assertFalse(shared["windows_editor_only"])

    def test_modules_and_macos_workflow_changes_trigger_dedicated_jobs(self):
        mod_plan = native.plan_checks(self.products, ["modules/core/include/hba/core/preset_json.h"])
        self.assertIn("modules", mod_plan["jobs"])
        self.assertIn("macos", mod_plan["jobs"])
        self.assertIn("livecut", mod_plan["jobs"])

        ranked = sorted(["tract-form", "pole-field"], key=native.MACOS_LONGEST_FIRST.index)
        for path in (
            ".github/workflows/macos-product.yml",
            ".github/actions/macos-plugin/action.yml",
            "factory/release/auval.sh",
        ):
            with self.subTest(path=path):
                mac_plan = native.plan_checks(self.products, [path])
                # The release tests scan every workflow, not the local actions.
                scanned = path.startswith((".github/workflows/", "factory/release/"))
                self.assertEqual(mac_plan["jobs"], ["macos"] + ["factory"] * scanned)
                self.assertEqual(mac_plan["macos"], ["future-instrument", *ranked])
                self.assertEqual(mac_plan["macos_batches"], [" ".join(["future-instrument", *ranked])])

    def test_merge_queue_runs_the_same_checks_as_main_for_the_same_changes(self):
        version = "products/kick-stencil/CMakeLists.txt"
        paths = (
            "README.md",
            "web/src/index.ts",
            "products/livecut-redux/core/audio.cpp",
            "products/cutline/tests/plugin/MacAboutTests.mm",
            "modules/dsp/include/hba/dsp/gain.h",
            "modules/plugin-host/src/MacSurface.mm",
            "modules/plugin-host/tests/windows/CMakeLists.txt",
            "modules/plugin-host/tests/MacFileDropTests.mm",
            "cmake/StudioDependencies.cmake",
            "cmake/native-presets.json",
            "cmake/patches/juce/a.cmake",
            "cmake/patches/macos/a.patch",
            "cmake/patches/windows/a.patch",
            "cmake/macos-build-tools.sh",
            ".github/workflows/native.yml",
            ".github/workflows/macos-product.yml",
            "factory/quality/native.py",
            ".github/workflows/livecut.yml",
            "factory/release/pluginval.sh",
            "factory/release/clap-validator.sh",
        )
        cases = (None, [], [version], [version, "products/kick-stencil/ui/src/deck.cpp"], *([p] for p in paths))
        for changes in cases:
            with self.subTest(changes=changes):
                versions = {version} if changes and version in changes else set()
                main = native.main_checks(CATALOGUE, changes, versions)
                self.assertEqual(
                    native.plan_checks(CATALOGUE, changes, versions, event="merge_group"),
                    main,
                    "Run every job, product, test and cache refresh selected on main in the merge queue",
                )
                self.assertEqual(native.plan_checks(CATALOGUE, changes, versions), main)

    def test_a_shared_change_builds_every_product_on_windows_and_macos_in_the_queue(self):
        plugins = [p for p in CATALOGUE if p != "livecut-redux"]
        visage_plugins = [p for p in plugins if p != "afterbar"]
        engines = ["phase-weld", "resolvent", "lumenverb", "sendust", "peak-mantle"]
        shared = "modules/plugin-host/include/hba/host/plugin_editor.h"
        for changes, expected_plugins, expects_realtime in (
            (["modules/dsp/include/hba/dsp/gain.h"], plugins, True),
            ([shared], visage_plugins, False),
            ([shared, *(f"products/{p}/engine/a.h" for p in engines)], visage_plugins, True),
            ([f"products/{p}/plugin/src/PluginEditor.cpp" for p in CATALOGUE], plugins, False),
            (None, plugins, True),
        ):
            with self.subTest(changes=changes):
                queue = native.plan_checks(CATALOGUE, changes, event="merge_group")
                self.assertEqual(queue["windows"], expected_plugins)
                self.assertEqual(queue["macos"], native.longest_first(expected_plugins))
                expected_jobs = {"ubuntu", "macos", "windows", "livecut"} | (
                    {"realtime"} if expects_realtime else set()
                )
                self.assertLessEqual(expected_jobs, set(queue["jobs"]))
                if not expects_realtime:
                    self.assertNotIn("realtime", queue["jobs"])
                self.assertFalse(queue["windows_editor_only"] or queue["livecut_windows_only"])

    def test_queue_and_main_include_jobs_needed_only_to_refresh_stale_caches(self):
        # A cache key whose workflow has no other consumers makes a missing refresh visible.
        path = ".github/actions/new-tool/action.yml"
        with unittest.mock.patch.dict(native.CACHE_INPUTS, {path: ("macos",)}):
            for event in native.EVENTS:
                for changed in (False, True):
                    with self.subTest(event=event, changed=changed):
                        plan = native.plan_checks(
                            CATALOGUE, [path], event=event, keys_changed=lambda p, c=changed: p == path and c
                        )
                        self.assertEqual(plan["jobs"], ["macos"] if changed and event != "pull_request" else [])

    def test_main_includes_every_job_whose_cache_is_stale(self):
        cases = (
            ["modules/dsp/include/hba/dsp/svf.h"],
            ["cmake/native-presets.json"],
            ["cmake/windows-release.ps1"],
            ["cmake/macos-build-tools.sh"],
            ["web/package-lock.json", "products/kick-stencil/engine/a.cpp"],
            ["modules/plugin-host/tests/windows/CMakeLists.txt"],
            ["cmake/patches/windows/a.patch"],
            ["products/livecut-redux/core/audio.cpp", "cmake/windows-release.ps1"],
            ["README.md"],
            None,
        )
        for changes in cases:
            with self.subTest(changes=changes):
                whole = native.main_checks(CATALOGUE, changes)
                stale = native.refresh_checks(CATALOGUE, changes)
                for key in ("products", "macos", "windows", "jobs"):
                    self.assertLessEqual(set(stale[key]), set(whole[key]), key)
                if "livecut" in stale["jobs"] and not stale["livecut_windows_only"]:
                    self.assertFalse(whole["livecut_windows_only"])
        self.assertEqual(native.main_checks(CATALOGUE, ["README.md"])["jobs"], [])
        everything = native.main_checks(CATALOGUE, None)
        plugins = [p for p in CATALOGUE if p != "livecut-redux"]
        self.assertEqual(
            (everything["products"], everything["windows"], everything["macos"]),
            (CATALOGUE, plugins, native.longest_first(plugins)),
            "With no green build to start from, main's build builds every product on every platform",
        )
        self.assertEqual(
            everything["jobs"],
            [
                "ubuntu",
                "format",
                "python",
                "realtime",
                "modules",
                "windows-modules",
                "windows",
                "macos",
                "livecut",
                "stage-app",
                "website",
                "factory",
            ],
        )
        self.assertFalse(everything["livecut_windows_only"])
        self.assertFalse(everything["windows_skip_tests"] or everything["livecut_build_only"])
        self.assertFalse(everything["cache_only"])
        editor = ["modules/plugin-host/tests/windows/CMakeLists.txt"]
        self.assertTrue(native.main_checks(CATALOGUE, editor)["windows_editor_only"])
        self.assertFalse(
            native.main_checks(CATALOGUE, [*editor, "cmake/native-presets.json"])["windows_editor_only"],
            "A build that refreshes every Windows cache builds Torus Glide whole, shared target included",
        )

    def test_main_only_refreshes_its_caches_once_the_queue_passed_every_commit(self):
        with tempfile.TemporaryDirectory() as root:

            def git(*args: str) -> str:
                identity = ["-c", "user.name=t", "-c", "user.email=t@t.invalid", "-c", "commit.gpgsign=false"]
                return subprocess.check_output(["git", *identity, *args], cwd=root, text=True).strip()

            git("init", "-q")
            commits = []
            for n in range(3):
                git("commit", "-q", "--allow-empty", "-m", str(n))
                commits.append(git("rev-parse", "HEAD"))
            base, first, head = commits
            for name, since, green, expected in (
                ("every commit passed", base, [first, head, "unrelated"], True),
                ("an earlier commit has no green run", base, [head], False),
                ("the newest commit has no green run", base, [first], False),
                ("the lookup failed", base, [], False),
                ("main has no green build", "", [first, head], False),
                ("the base is not in this history", "0" * 40, [first, head], False),
                ("nothing landed since", head, [head], False),
            ):
                with self.subTest(name):
                    self.assertIs(native.passed_by_queue(since, green, Path(root)), expected)

    def test_a_cache_only_main_build_still_builds_whatever_main_saves(self):
        for changes in (
            ["products/kick-stencil/core/include/ks/engine.h"],
            ["modules/dsp/include/hba/dsp/svf.h"],
            ["web/app/page.tsx"],
            [".github/workflows/native.yml"],
            None,
        ):
            with self.subTest(changes=changes):
                full = native.plan_checks(CATALOGUE, changes, event="main")
                caches = native.plan_checks(CATALOGUE, changes, event="main", queue_passed=True)
                self.assertFalse(full["cache_only"] or full["windows_skip_tests"])
                self.assertTrue(caches["cache_only"] and caches["windows_skip_tests"])
                for lane in ("products", "realtime", "macos", "windows"):
                    self.assertEqual(caches[lane], full[lane], "Pull requests restore only the caches main saves")
                dropped = set(full["jobs"]) - set(caches["jobs"])
                self.assertLessEqual(dropped, native.CHECKS_WITHOUT_A_CACHE)
                stale = native.refresh_checks(CATALOGUE, changes, lambda path: True)["jobs"]
                self.assertFalse(dropped.intersection(stale), "A job whose saved cache is stale still runs")
        for event in ("pull_request", "merge_group"):
            with self.subTest(event=event):
                changes = ["modules/dsp/include/hba/dsp/svf.h"]
                self.assertEqual(
                    native.plan_checks(CATALOGUE, changes, event=event, queue_passed=True),
                    native.plan_checks(CATALOGUE, changes, event=event),
                    "Only main's build may skip what the queue passed",
                )

    def test_a_cache_only_build_skips_every_check_and_no_build(self):
        guard = "inputs.cache-only != 'true'"
        for action, checks, kept in (
            (
                "ubuntu-product",
                (
                    "ctest --preset ci",
                    "ctest --preset assertions\n",
                    "assertions-2x",
                    "linux-distros.sh",
                    "studio-lint",
                ),
                ("cmake --build --preset ci", "cmake --build --preset assertions"),
            ),
            ("realtime-product", ("cmake --workflow --preset rtsan",), ("cmake --build --preset rtsan",)),
            (
                "macos-plugin",
                ("ctest --preset ci", "pluginval.sh", "clap-validator.sh", "auval.sh"),
                ("cmake --build --preset ci",),
            ),
        ):
            text = (native.ROOT / f".github/actions/{action}/action.yml").read_text()
            steps = re.split(r"(?m)^    - ", text[text.index("  steps:\n") :])
            for command in checks:
                with self.subTest(action=action, command=command):
                    found = [step for step in steps if command in step]
                    self.assertTrue(found)
                    self.assertTrue(all(guard in step for step in found), "Main would run what the queue passed")
            for command in kept:
                with self.subTest(action=action, command=command):
                    self.assertTrue(
                        any(command in step and guard not in step for step in steps),
                        "Main must build whatever its ccache serves, or pull requests compile it again",
                    )

    def test_main_trusts_the_queue_only_while_main_is_green_and_github_answers(self):
        def answers(*outputs: str | Exception) -> set[str]:
            results = [o if isinstance(o, Exception) else unittest.mock.Mock(stdout=o) for o in outputs]
            with unittest.mock.patch.object(native.subprocess, "run", side_effect=results) as run:
                heads = native.queue_heads()
            self.assertEqual(run.call_count, len(outputs))
            self.assertTrue(all(call.kwargs["check"] for call in run.call_args_list))
            return heads

        refused = subprocess.CalledProcessError(1, "gh")
        self.assertEqual(answers("success\n", "a1\nb2\n"), {"a1", "b2"})
        self.assertEqual(answers("failure\n"), set(), "A red main is tested whole until it passes")
        self.assertEqual(answers("cancelled\n"), set())
        self.assertEqual(answers(""), set())
        with contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(answers(refused), set())
            self.assertEqual(answers("success\n", refused), set())
            self.assertEqual(answers(FileNotFoundError("gh")), set())
        workflow = (native.ROOT / ".github/workflows/native.yml").read_text()
        self.assertIn(
            "          TRUST: ${{ github.event_name == 'merge_group' && '--trust-pull-request' || "
            "github.event_name == 'workflow_dispatch' && !inputs.full && '--trust-queue' || '' }}\n"
            "          GH_TOKEN: ${{ github.token }}\n",
            workflow,
        )
        self.assertIn(
            '--event "$EVENT" ${TRUST:+"$TRUST"} > "$RUNNER_TEMP/plan.txt"\n'
            '          cat "$RUNNER_TEMP/plan.txt" >> "$GITHUB_OUTPUT"\n',
            workflow,
        )

    PASSED_RUN = "https://github.com/studio/repo/actions/runs/7"

    def queue_plan(
        self,
        plan: native.Plan,
        *,
        jobs: list[dict] | None = None,
        records: list[dict] | None = None,
        answers: list[str | Exception] | None = None,
        env: dict[str, str] | None = None,
        events: Sequence[str] = ("labeled", "added_to_merge_queue"),
        caches: int = 0,
        pulls: Sequence[tuple[int, str]] = ((12, "main"),),
        **run: object,
    ) -> tuple[native.Plan, str, str]:
        """`plan` as a queue run leaves it when GitHub reports this pull request run, with the log and job summary."""
        jobs = self.passed_jobs(plan) if jobs is None else jobs
        found = {
            "id": 7,
            "html_url": self.PASSED_RUN,
            "event": "pull_request",
            "path": ".github/workflows/native.yml",
            "head_repository": {"full_name": "studio/repo"},
            "head_sha": "a1",
            "head_branch": "feat/one",
            "pull_requests": [{"number": 12, "head": {"sha": "a1"}}],
            "run_attempt": 1,
            "created_at": (datetime.now(timezone.utc) - timedelta(minutes=20)).strftime("%Y-%m-%dT%H:%M:%SZ"),
            "total_count": len(jobs),
            **run,
        }
        results = answers or [
            json.dumps({"artifacts": [{"id": 1, "workflow_run": {"id": 7}}] if records is None else records}),
            json.dumps(found),
            json.dumps({"total_count": found["total_count"], "jobs": jobs}),
            json.dumps({"events": list(events)}),
            json.dumps({"total_count": caches, "actions_caches": []}),
            json.dumps({"pulls": pulls}),
        ]
        with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stderr(io.StringIO()) as log:
            summary = Path(folder) / "summary.md"
            summary.touch()
            ci = {
                "GITHUB_REPOSITORY": "studio/repo",
                "GITHUB_REF": "refs/heads/gh-readonly-queue/main/pr-12-" + "b" * 40,
                "GITHUB_STEP_SUMMARY": str(summary),
                **(env or {}),
            }
            with (
                unittest.mock.patch.dict(native.os.environ, ci, clear=True),
                unittest.mock.patch.object(
                    native.subprocess,
                    "run",
                    side_effect=[r if isinstance(r, Exception) else unittest.mock.Mock(stdout=r) for r in results],
                ) as gh,
            ):
                left = native.without_passed_lanes(plan, "studio-tree-t-b")
            self.calls = [" ".join(call.args[0]) for call in gh.call_args_list]
            self.assertTrue(all(call.kwargs["check"] for call in gh.call_args_list))
            return left, log.getvalue(), summary.read_text()

    @staticmethod
    def passed_jobs(plan: native.Plan) -> list[dict]:
        """The jobs GitHub lists for a green pull request run of every job in `plan`."""

        def job(name: str, steps: Sequence[str] = (), conclusion: str = "success") -> dict:
            return {
                "name": name,
                "conclusion": conclusion,
                "steps": [{"name": step, "conclusion": conclusion} for step in steps],
            }

        jobs = [job("plan"), job("Studio PR checks"), job("macos", conclusion="skipped")]
        for lane, suffix, batches in (
            ("ubuntu", "Ubuntu x64", plan["ubuntu_batches"]),
            ("realtime", "RealtimeSanitizer", plan["realtime_batches"]),
        ):
            if lane in plan["jobs"]:
                # GitHub cuts a job's name at 100 characters, so only the steps name every product.
                jobs += [
                    job(f"{suffix} ({batch})"[:100], [f"{p} · {suffix}" for p in batch.split()]) for batch in batches
                ]
            else:
                jobs.append(job(suffix, conclusion="skipped"))
        for lane, names in (
            ("format", ["format"]),
            ("python", ["Python checks"]),
            ("modules", ["Shared C++ modules"]),
            ("windows-modules", ["Shared C++ modules · Windows x64"]),
            ("stage-app", ["stage-app / checks"]),
            ("website", ["website / checks", "website / browser 1 of 2", "website / browser 2 of 2"]),
            ("factory", ["factory / release-metadata"]),
        ):
            jobs += [job(name, conclusion="success" if lane in plan["jobs"] else "skipped") for name in names]
        # Auto-merge queues the pull request while this one still waits.
        return [*jobs, {"name": "Settle for auto-merge", "conclusion": None, "steps": []}]

    def test_the_queue_leaves_out_only_linux_lanes_the_pull_request_passed_on_the_same_tree(self):
        everything = native.plan_checks(CATALOGUE, None, event="merge_group")
        left, log, summary = self.queue_plan(everything)
        self.assertEqual(left["jobs"], ["windows-modules", "windows", "macos", "livecut", "factory"])
        self.assertEqual(
            self.calls,
            [
                "gh api repos/studio/repo/actions/artifacts?name=studio-tree-t-b",
                "gh api repos/studio/repo/actions/runs/7",
                "gh api repos/studio/repo/actions/runs/7/jobs?per_page=100",
                "gh api repos/studio/repo/issues/12/events?per_page=100 --jq {events: [.[].event]}",
                "gh api repos/studio/repo/actions/caches?ref=refs/pull/12/merge",
                (
                    "gh api repos/studio/repo/pulls?state=all&head=studio%3Afeat%2Fone "
                    "--jq {pulls: [.[] | [.number, .base.ref]]}"
                ),
            ],
        )
        for told in (log, summary):
            self.assertIn(self.PASSED_RUN, told)
            self.assertIn("ubuntu, format, python, realtime, modules, stage-app, website", told)
        self.assertEqual({**left, "jobs": everything["jobs"]}, everything, "Leaving out a lane changes no other's plan")

    def test_a_lane_the_pull_request_did_not_pass_whole_runs_again(self):
        plan = native.plan_checks(CATALOGUE, None, event="merge_group")

        def change(name: str, step: str | None = None, conclusion: str | None = "failure") -> list[dict]:
            jobs = self.passed_jobs(plan)
            job = next(job for job in jobs if job["name"].startswith(name))
            for result in [job] if step is None else [s for s in job["steps"] if s["name"] == step]:
                result["conclusion"] = conclusion
            return jobs

        first = plan["ubuntu_batches"][0].split()[0]
        for name, jobs, lane in (
            ("one job of the lane failed", change("website / browser 2"), "website"),
            ("one job of the lane was cancelled", change("Ubuntu x64 (", conclusion="cancelled"), "ubuntu"),
            ("one job of the lane has not finished", change("RealtimeSanitizer (", conclusion=None), "realtime"),
            ("the lane was skipped", change("Shared C++ modules", conclusion="skipped"), "modules"),
            ("the lane is missing", [j for j in self.passed_jobs(plan) if j["name"] != "format"], "format"),
            ("a product was not built", change("Ubuntu x64 (", f"{first} · Ubuntu x64", "skipped"), "ubuntu"),
        ):
            with self.subTest(name):
                left, _, _ = self.queue_plan(plan, jobs=jobs)
                self.assertEqual(
                    [job for job in left["jobs"] if job in native.REUSABLE_LANES], [lane], "Only that lane runs again"
                )
        fewer = native.plan_checks(CATALOGUE, ["products/diptych/engine/src/engine.cpp"], event="merge_group")
        left, _, _ = self.queue_plan(plan, jobs=self.passed_jobs(fewer))
        self.assertIn("ubuntu", left["jobs"], "The pull request built one product of the queue's many")
        left, _, _ = self.queue_plan(fewer)
        self.assertNotIn("ubuntu", left["jobs"])
        untested: native.Plan = {
            **fewer,
            "jobs": [job for job in fewer["jobs"] if job != "realtime"],
            "realtime_batches": [],
        }
        left, _, _ = self.queue_plan(fewer, jobs=self.passed_jobs(untested))
        self.assertIn("realtime", left["jobs"], "Most pull requests leave RealtimeSanitizer to the queue")

    def test_any_doubt_about_the_pull_request_run_tests_everything(self):
        plan = native.plan_checks(CATALOGUE, None, event="merge_group")
        jobs = self.passed_jobs(plan)
        ungated = [{**j, "conclusion": "failure"} if j["name"] == native.GATE else j for j in jobs]
        refused = subprocess.CalledProcessError(1, "gh")
        found, run = json.dumps({"artifacts": [{"id": 1, "workflow_run": {"id": 7}}]}), json.dumps({"id": 7})
        none = json.dumps({"total_count": 0, "jobs": []})
        cases: list[tuple[str, dict[str, Any], str]] = [
            ("no run recorded this tree and base", {"records": []}, "no pull request's run tested this tree"),
            ("a queue or main run", {"event": "merge_group"}, "is not a pull request's"),
            ("another workflow", {"path": ".github/workflows/other.yml"}, "is another workflow's"),
            ("a fork", {"head_repository": {"full_name": "someone/repo"}}, "comes from a fork"),
            ("a deleted fork", {"head_repository": None}, "TypeError"),
            (
                "another pull request",
                {"pull_requests": [{"number": 1, "head": {"sha": "a1"}}]},
                "did not test the queued",
            ),
            ("a pull request into another branch", {"pulls": [(12, "other")]}, "another pull request of its branch"),
            (
                "a second pull request of the branch, closed or not",
                {"pulls": [(13, "other"), (12, "main")]},
                "another pull request of its branch",
            ),
            ("a branch the queued pull request is not from", {"pulls": []}, "another pull request of its branch"),
            ("a pull request pointed at main later", {"events": ["base_ref_changed"]}, "base changed"),
            ("more events than were read", {"events": ["labeled"] * 100}, "base changed"),
            ("a cache of the pull request's own", {"caches": 1}, "could read a cache"),
            ("an earlier commit of the pull request", {"head_sha": "a0"}, "did not test the queued"),
            ("a closed pull request", {"pull_requests": []}, "did not test the queued"),
            ("no queue branch", {"env": {"GITHUB_REF": "refs/heads/main"}}, "place in main's queue"),
            ("a run someone re-ran", {"run_attempt": 2}, "was run again"),
            ("an old run", {"created_at": "2026-12-01T00:00:00Z"}, "is over 3:00:00 old"),
            ("more jobs than a page", {"total_count": 101}, "has more jobs"),
            ("a failed run", {"jobs": ungated}, "has not passed Studio PR checks"),
            ("a run still going", {"jobs": [j for j in jobs if j["name"] != native.GATE]}, "has not passed"),
            ("GitHub refuses the record", {"answers": [refused]}, "CalledProcessError"),
            ("GitHub refuses the run", {"answers": [found, refused]}, "CalledProcessError"),
            ("GitHub refuses the jobs", {"answers": [found, run, refused]}, "CalledProcessError"),
            ("GitHub refuses the events", {"answers": [found, run, none, refused]}, "CalledProcessError"),
            (
                "GitHub refuses the caches",
                {"answers": [found, run, none, '{"events": []}', refused]},
                "CalledProcessError",
            ),
            ("GitHub hangs", {"answers": [subprocess.TimeoutExpired("gh", 60)]}, "TimeoutExpired"),
            ("no gh", {"answers": [FileNotFoundError("gh")]}, "FileNotFoundError"),
            ("an answer that is not JSON", {"answers": ["<html>"]}, "JSONDecodeError"),
            ("an answer without the fields", {"answers": [found, run, "{}"]}, "KeyError"),
        ]
        for name, answer, reason in cases:
            with self.subTest(name):
                left, log, summary = self.queue_plan(plan, **answer)
                self.assertEqual(left, plan)
                self.assertIn("Testing everything", log)
                self.assertIn(reason, log)
                self.assertEqual(summary, "")

    def test_the_newest_run_of_a_tree_answers_for_it(self):
        plan = native.plan_checks(CATALOGUE, None, event="merge_group")
        records = [{"id": n, "workflow_run": {"id": n * 10}} for n in (1, 3, 2)]
        self.queue_plan(plan, records=records)
        self.assertTrue(self.calls[1].endswith("/runs/30"), "An older pass must not hide a newer failure")

    def test_a_record_names_one_tree_on_one_base(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)

            def commit(text: str) -> None:
                (root / "file").write_text(text)
                identity = ["-c", "user.name=t", "-c", "user.email=t@t.invalid", "-c", "commit.gpgsign=false"]
                subprocess.check_output(["git", "add", "file"], cwd=root)
                subprocess.check_output(["git", *identity, "commit", "-q", "--allow-empty", "-m", text], cwd=root)

            subprocess.check_output(["git", "init", "-q"], cwd=root)
            commit("one")
            one = native.record_name("a" * 40, root)
            self.assertRegex(one, r"\Astudio-tree-[0-9a-f]{40}-a{40}\Z")
            commit("two")
            self.assertNotEqual(native.record_name("a" * 40, root), one)
            commit("one")
            self.assertEqual(native.record_name("a" * 40, root), one, "The merge commit differs, its tree does not")
            self.assertNotEqual(
                native.record_name("c" * 40, root), one, "Lint and format read the lines changed since the base"
            )

    def test_only_a_pull_request_run_records_its_tree_and_no_check_depends_on_it(self):
        workflow = (native.ROOT / ".github/workflows/native.yml").read_text()
        step = workflow[
            workflow.index("      - name: Record the tree this run tests\n") : workflow.index("\n  format:\n")
        ]
        for line in (
            "        if: github.event_name == 'pull_request'\n",
            "        continue-on-error: true\n",
            "          name: ${{ steps.plan.outputs.record }}\n",
            "          path: ${{ runner.temp }}/plan.txt\n",
            "          overwrite: true\n",
        ):
            self.assertIn(line, step)
        for event, records in (("pull_request", True), ("merge_group", False), ("main", False)):
            with self.subTest(event=event), contextlib.redirect_stdout(io.StringIO()) as out:
                with unittest.mock.patch.object(sys, "argv", ["native.py", "plan", "--base", "HEAD", "--event", event]):
                    native.main()
                self.assertEqual(f"record={native.record_name('HEAD')}\n" in out.getvalue(), records)

    def test_a_lane_the_queue_may_leave_out_runs_the_same_for_a_pull_request(self):
        workflow = (native.ROOT / ".github/workflows/native.yml").read_text()
        jobs: dict[str, str] = dict(
            re.findall(r"(?ms)^  ([\w-]+):\n(.*?)(?=^  [\w-]+:\n|\Z)", workflow[workflow.index("\njobs:\n") :])
        )
        self.assertIn(f"    name: {native.GATE}\n", jobs["required"])

        def runs(lane: str) -> str:
            called = re.findall(r"uses: \./(\.github/\S+)", jobs[lane])
            files = {native.ROOT / (path if path.endswith(".yml") else f"{path}/action.yml") for path in called}
            return jobs[lane] + "".join(f.read_text() for f in files if f.parent.name != "queue-guard")

        by_event = re.compile(r"github\.event|GITHUB_EVENT|HBA_TEST_DEPTH")
        # The same tree and base give both runs the same of these, but for the products: passed_lanes counts those.
        same = {"jobs", "base", "lint_base", "lint_shared", "cache_only", "ubuntu_batches", "realtime_batches"}
        for lane, name in native.REUSABLE_LANES.items():
            with self.subTest(lane=lane):
                text = runs(lane)
                self.assertNotRegex(
                    text,
                    by_event,
                    "Take the lane out of native.py's REUSABLE_LANES before a pull request may do less in it",
                )
                self.assertLessEqual(
                    set(re.findall(r"needs\.plan\.outputs\.(\w+)", text)),
                    same,
                    "Take the lane out of REUSABLE_LANES if the plan can ask less of it for a pull request",
                )
                self.assertEqual(set(re.findall(r"runs-on: (\S+)", text)), {"ubuntu-26.04"})
                if "uses: ./.github/workflows/" in jobs[lane]:
                    self.assertEqual(name, lane, "A called workflow's jobs are listed as `<job> / <its job>`")
                else:
                    self.assertEqual(re.findall(r"(?m)^    name: (.+)$", jobs[lane]) or [lane], [name])

    def test_every_selected_livecut_mac_build_runs_its_tests(self):
        workflow = (native.ROOT / ".github/workflows/livecut.yml").read_text()
        self.assertIn(
            "-DLC_BUILD_TESTS=ON\n          cmake --build --preset ci\n          ctest --preset ci\n",
            workflow,
            "Every Livecut build on macOS must run its tests, including cache refreshes",
        )
        self.assertIn("fromJSON(inputs.windows_only &&", workflow)

    def test_the_queue_keeps_product_changes_scoped_to_their_consumers(self):
        for own in (
            ["kick-stencil"],
            ["torus-glide"],
            ["phase-weld", "resolvent", "backplane", "cutline", "tract-form"],
        ):
            with self.subTest(own=own):
                changes = [f"products/{p}/engine/a.cpp" for p in own]
                plan = native.plan_checks(CATALOGUE, changes, event="merge_group")
                for key in ("products", "windows", "macos"):
                    self.assertCountEqual(plan[key], own)
                self.assertFalse(plan["windows_editor_only"])
        for path in (
            "products/livecut-redux/core/audio.cpp",
            ".github/workflows/livecut.yml",
            "factory/release/pluginval.sh",
            "factory/release/clap-validator.sh",
        ):
            with self.subTest(path=path):
                plan = native.plan_checks(CATALOGUE, [path], event="merge_group")
                self.assertIn("livecut", plan["jobs"])
                self.assertFalse(plan["livecut_windows_only"], "Exercise both legs of Livecut's build before merge")

    def pull_request(self, changes, products=CATALOGUE):
        plan = native.plan_checks(products, changes, event="pull_request")
        self.assertNotIn("macos", plan["jobs"])
        if "livecut" in plan["jobs"]:
            self.assertTrue(plan["livecut_windows_only"], "Livecut's macOS runner belongs to the merge queue")
        self.assertEqual((plan["macos"], plan["macos_batches"]), ([], []))
        self.assertEqual("windows" in plan["jobs"], bool(plan["windows"]))
        return plan

    def test_ordinary_pull_requests_run_linux_checks_and_windows_compile_checks_for_cpp(self):
        sample = set(native.PR_SAMPLE)
        for path, products, jobs, skip_tests, livecut_build_only in (
            (
                "products/kick-stencil/plugin/src/PluginEditor.cpp",
                ["kick-stencil"],
                ["ubuntu", "format", "windows"],
                True,
                False,
            ),
            (
                "products/kick-stencil/presets/init.json",
                ["kick-stencil"],
                ["ubuntu", "format", "website", "factory"],
                False,
                False,
            ),
            (
                "products/livecut-redux/src/engine/Loops.cpp",
                ["livecut-redux"],
                ["ubuntu", "format", "livecut", "factory"],
                False,
                True,
            ),
            (
                "modules/visage-ui/include/hba/kit/controls.h",
                [p for p in CATALOGUE if p != "afterbar"],
                ["ubuntu", "format", "modules", "windows-modules", "windows", "livecut"],
                True,
                True,
            ),
            ("README.md", [], [], False, False),
            ("web/src/index.ts", [], ["website"], False, False),
            (
                "factory/quality/native.py",
                CATALOGUE,
                ["ubuntu", "format", "python", "modules", "stage-app", "website", "factory"],
                False,
                False,
            ),
            (
                "modules/plugin-host/tests/PresetSaveTests.cpp",
                [],
                ["format", "modules", "windows-modules"],
                True,
                False,
            ),
            (
                "cmake/native-presets.json",
                CATALOGUE,
                ["ubuntu", "format", "modules", "windows-modules", "windows", "livecut", "factory"],
                True,
                True,
            ),
        ):
            with self.subTest(path=path):
                plan = self.pull_request([path])
                self.assertEqual(plan["jobs"], jobs)
                self.assertEqual(plan["products"], products)
                self.assertEqual(plan["windows_skip_tests"], skip_tests)
                self.assertEqual(plan["livecut_build_only"], livecut_build_only)
                if path in ("modules/visage-ui/include/hba/kit/controls.h", "cmake/native-presets.json"):
                    self.assertCountEqual(plan["windows"], sample | {"torus-glide"})
                    self.assertTrue(plan["windows_editor_only"] and plan["livecut_windows_only"])
                elif path == "products/kick-stencil/plugin/src/PluginEditor.cpp":
                    self.assertEqual(plan["windows"], ["kick-stencil"])
                    self.assertFalse(plan["windows_editor_only"] or plan["livecut_windows_only"])
                elif path == "products/livecut-redux/src/engine/Loops.cpp":
                    self.assertEqual(plan["windows"], [])
                    self.assertTrue(plan["livecut_windows_only"])
                else:
                    self.assertEqual(plan["windows"], [])
                    self.assertFalse(plan["windows_editor_only"] or plan["livecut_windows_only"])

    def test_native_workflow_pull_requests_sample_windows_and_keep_the_shared_editor_tests(self):
        workflow = ".github/workflows/native.yml"
        sample = set(native.PR_SAMPLE)
        self.assertLessEqual(sample, set(CATALOGUE) - {"livecut-redux"})
        actions = [f".github/actions/{lane}-product/action.yml" for lane in ("ubuntu", "realtime", "windows")]
        for changes in (None, [workflow], *([path] for path in actions)):
            with self.subTest(changes=changes):
                plan = self.pull_request(changes)
                self.assertEqual(set(native.PLATFORM_JOBS) - set(plan["jobs"]), {"macos"})
                self.assertEqual(plan["products"], CATALOGUE)
                self.assertCountEqual(plan["windows"], sample | {"torus-glide"})
                self.assertTrue(plan["windows_editor_only"] and plan["livecut_windows_only"])
                self.assertFalse(plan["windows_skip_tests"] or plan["livecut_build_only"])

        own = ["phase-weld", "resolvent", "lumenverb", "sendust", "peak-mantle", "torus-glide"]
        mixed = self.pull_request([workflow, *(f"products/{p}/engine/a.cpp" for p in own)])
        self.assertCountEqual(mixed["windows"], sample.union(own))
        self.assertFalse(mixed["windows_editor_only"], "A full Torus Glide build carries the shared editor tests")
        self.assertFalse(mixed["windows_skip_tests"] or mixed["livecut_build_only"])

        # Where only Pole Field is available, fill the sample from the longest builds first. The ranking is this case's
        # own, so a re-rank from new timings cannot change what it expects.
        products = ["torus-glide", "kick-stencil", "pole-field", "future-instrument", "backplane"]
        ranking = ("torus-glide", "pole-field", "kick-stencil", "backplane")
        with unittest.mock.patch.object(native, "MACOS_LONGEST_FIRST", ranking):
            small = self.pull_request([workflow], products)
        self.assertCountEqual(small["windows"], ["pole-field", "future-instrument", "torus-glide"])
        self.assertFalse(small["windows_editor_only"])

    def test_windows_sample_and_queue_cover_their_platform_suites(self):
        def text(product, path):
            return (native.ROOT / "products" / product / path).read_text()

        sample = native.PR_SAMPLE
        self.assertTrue(
            any("IS_SYNTH TRUE" in text(p, "plugin/CMakeLists.txt") for p in sample),
            "PR_SAMPLE must keep an instrument",
        )
        self.assertTrue(
            any(
                "IS_SYNTH FALSE" in text(p, "plugin/CMakeLists.txt")
                and '.withInput("Sidechain"' in text(p, "plugin/src/PluginProcessor.cpp")
                for p in sample
            ),
            "PR_SAMPLE must keep an effect with a sidechain bus",
        )
        queue = native.plan_checks(CATALOGUE, ["modules/plugin-host/src/MacSurface.mm"], event="merge_group")
        for suite in ("MacAboutTests.mm", "MacFileDropTests.mm"):
            self.assertTrue(
                any(suite in text(p, "tests/CMakeLists.txt") for p in queue["macos"]),
                f"Build a product that runs {suite} in the merge queue",
            )

    def test_windows_toolchains_and_platform_tests_keep_their_pull_request_checks(self):
        shared = "modules/dsp/include/hba/dsp/gain.h"
        for path in ("cmake/patches/windows/visage.cmake", "cmake/windows-release.ps1"):
            for changes in ([path], [path, shared]):
                with self.subTest(changes=changes):
                    plan = self.pull_request(changes)
                    self.assertEqual(plan["windows"], [p for p in CATALOGUE if p != "livecut-redux"])
                    self.assertFalse(plan["windows_editor_only"])
                    self.assertTrue(plan["livecut_windows_only"])
        editor = "modules/plugin-host/tests/windows/WindowsEditorLifetimeTests.cpp"
        alone = self.pull_request([editor])
        self.assertEqual(alone["windows"], ["torus-glide"])
        self.assertTrue(alone["windows_editor_only"])
        self.assertTrue(self.pull_request([editor, shared])["windows_editor_only"])
        for name in ("WindowsEditorSizeTests.cpp", "MacFileDropTests.mm"):
            path = f"modules/plugin-host/tests/{name}"
            plan = self.pull_request([path])
            self.assertIn("windows", plan["jobs"])
            self.assertNotIn("realtime", plan["jobs"])
            self.assertEqual(plan["products"], native.affected(CATALOGUE, [path]))
        for path in (
            ".github/workflows/macos-product.yml",
            ".github/actions/macos-plugin/action.yml",
            "cmake/patches/macos/visage.patch",
            "cmake/macos-build-tools.sh",
        ):
            self.assertTrue(path.startswith(native.PLATFORM_CI_INPUTS))
            scanned = ["factory"] if path.startswith(".github/workflows/") else []
            self.assertEqual(self.pull_request([path])["jobs"], scanned)
        for path in (
            ".github/workflows/livecut.yml",
            "factory/release/pluginval.sh",
            "factory/release/clap-validator.sh",
        ):
            self.assertIn("livecut", self.pull_request([path])["jobs"])

    @unittest.skipUnless(shutil.which("jq"), "the required check is a jq program")
    def test_the_required_check_passes_skipped_unselected_jobs_and_fails_anything_selected_that_did_not_succeed(self):
        workflow = (native.ROOT / ".github/workflows/native.yml").read_text()
        body = workflow[workflow.index("\n  required:\n") : workflow.index("\n  settle:\n")]
        self.assertIn(
            "    name: Studio PR checks\n    if: always()\n",
            body,
            "The protected check must run even after a dependency fails or is cancelled",
        )
        self.assertNotIn("continue-on-error", body)
        program = re.search(r"jq -e '\n(.*?)\n +' <<< \"\$RESULTS\"", body, re.S)
        self.assertIsNotNone(program, "Studio PR checks no longer runs a jq -e program over $RESULTS; update this test")
        assert program is not None
        needs_match = re.search(r"^    needs: \[(.*)\]$", body, re.M)
        assert needs_match is not None
        needs = needs_match.group(1).split(", ")

        def passes(plan, results=None, missing=None):
            results = results or {}
            run = {
                job: {"result": results.get(job, "success" if job in plan["jobs"] else "skipped"), "outputs": {}}
                for job in needs
            }
            run["plan"] = {"result": results.get("plan", "success"), "outputs": {"jobs": json.dumps(plan["jobs"])}}
            run.pop(missing, None)
            return (
                subprocess.run(
                    ["jq", "-e", program.group(1)],
                    input=json.dumps(run),
                    text=True,
                    check=False,
                    stdout=subprocess.DEVNULL,
                ).returncode
                == 0
            )

        tests = ["factory/quality/test_performance.py"]
        self.assertTrue(passes(self.pull_request(tests)))
        self.assertFalse(passes(self.pull_request(tests), {"plan": "failure"}))
        research = self.pull_request([*tests, "research/performance/probe.cpp"])
        self.assertTrue(passes(research))
        self.assertFalse(passes(research, {"format": "failure"}))

        shared = ["modules/visage-ui/include/hba/kit/controls.h"]
        pull_request = native.plan_checks(CATALOGUE, shared, event="pull_request")
        self.assertTrue({"macos", "realtime"} <= set(needs) - set(pull_request["jobs"]))
        self.assertTrue({"windows", "windows-modules", "livecut"} <= set(pull_request["jobs"]))
        self.assertTrue(passes(pull_request), "A pull request whose platform jobs are skipped must pass")
        non_cpp = native.plan_checks(CATALOGUE, ["products/kick-stencil/presets/init.json"], event="pull_request")
        self.assertTrue(
            {"macos", "windows", "windows-modules", "realtime", "livecut"} <= set(needs) - set(non_cpp["jobs"])
        )
        self.assertTrue(passes(non_cpp), "A non-C++ pull request whose platform jobs are skipped must pass")
        for job in pull_request["jobs"]:
            for result in ("failure", "cancelled", "skipped"):
                with self.subTest(job=job, result=result):
                    self.assertFalse(passes(pull_request, {job: result}))
        self.assertFalse(passes(pull_request, {"macos": "success"}), "A job the plan did not select must be skipped")
        merge_group = native.plan_checks(CATALOGUE, shared, event="merge_group")
        self.assertTrue(passes(merge_group))
        for job in merge_group["jobs"]:
            with self.subTest(job=job):
                self.assertFalse(passes(merge_group, missing=job))
                for result in ("failure", "skipped", "cancelled"):
                    self.assertFalse(passes(merge_group, {job: result}))
        left, _, _ = self.queue_plan(merge_group)
        self.assertTrue(passes(left))
        for job in merge_group["jobs"]:
            with self.subTest(left=job):
                if job in left["jobs"]:
                    self.assertFalse(passes(left, missing=job) or passes(left, {job: "skipped"}))
                else:
                    self.assertFalse(passes(left, {job: "failure"}), "A lane left out must not have run")
        macos = native.plan_checks(CATALOGUE, [".github/workflows/macos-product.yml"], event="merge_group")
        self.assertTrue(passes(macos))
        self.assertFalse(passes(macos, {"macos": "failure"}))
        self.assertFalse(passes(macos, {"macos": "skipped"}))

    def test_each_event_plans_as_itself(self):
        workflow = (native.ROOT / ".github/workflows/native.yml").read_text()
        event = (
            "          EVENT: ${{ (github.event_name == 'pull_request' || github.event_name == 'merge_group') "
            "&& github.event_name || 'main' }}\n"
        )
        self.assertIn(event, workflow)
        self.assertRegex(
            workflow[workflow.index(event) :],
            r'\A.*\n(?:.*\n){0,3}.*native\.py plan --base "\$BASE" '
            r'--event "\$EVENT"',
            "native.yml's plan step must pass native.py plan --event the pull request's or the merge "
            "queue's own event, and 'main' for every other run",
        )
        self.assertEqual(native.EVENTS, ("pull_request", "merge_group", "main"))
        triggers = workflow[workflow.index("\non:\n") : workflow.index("\npermissions:\n")]
        self.assertNotRegex(
            triggers,
            r"(?m)^  push:",
            "Main's build must not start on each merge: measured 2026-12-07, "
            "it held 14 of the 20 runners while the next pull request's "
            "checks waited. Keep it on `schedule` and `workflow_dispatch`",
        )
        self.assertRegex(
            triggers, r"(?m)^  workflow_dispatch:\n", "Queue watch starts main's build by workflow_dispatch"
        )
        self.assertNotRegex(
            triggers,
            r"(?m)^  schedule:",
            "Main's build must not run on GitHub's timer: a build it "
            "started took the account's macOS runners from the merge "
            "queue. Queue watch starts it (queue_status.py --build-main) "
            "when the queue is empty or six hours have passed",
        )
        concurrency = re.search(r"(?m)^concurrency:\n((?:  .*\n)+)", workflow)
        self.assertIsNotNone(concurrency, "native.yml no longer has a top-level concurrency block")
        assert concurrency is not None
        self.assertEqual(
            concurrency.group(1),
            "  group: studio-checks-${{ github.ref }}\n  cancel-in-progress: ${{ github.ref != 'refs/heads/main' }}\n",
            "Main's builds must share one concurrency group that is never cancelled, so main builds one "
            "range at a time and a waiting build is replaced, not run beside the others",
        )
        green = re.search(
            r"(?ms)^      - id: green\n        if: github\.event_name == 'workflow_dispatch'\n(.*?)^      - id: plan\n"
            r"        env:\n          BASE: \$\{\{ github\.event\.pull_request\.base\.sha \|\| "
            r"github\.event\.merge_group\.base_sha \|\| steps\.green\.outputs\.sha \}\}\n",
            workflow,
        )
        self.assertIsNotNone(
            green,
            "native.yml's plan job must resolve the base of main's build in a step 'green' and "
            "pass it as BASE: it plans from main's last green build, so a replaced or red "
            "range is built again",
        )
        assert green is not None
        self.assertNotIn(
            "--event",
            green.group(1),
            "Main's last green build may have been started by the timer, by hand "
            "or, before 2026-12-07, by a push: take any run on the branch main",
        )
        for part in (
            "gh run list",
            "--workflow native.yml",
            "--branch main",
            "--status success",
            'git merge-base --is-ancestor "$sha" HEAD',
            'echo "sha=$sha" >> "$GITHUB_OUTPUT"',
        ):
            self.assertIn(
                part,
                green.group(1),
                "The base of main's build must be the head of main's newest green build, "
                "and only when it is an ancestor of the commit",
            )
        self.assertRegex(
            green.group(1),
            r'\) \|\| sha=""\n',
            "A failed lookup must leave the base empty, so the plan builds every product rather than nothing",
        )
        plan_job = workflow[workflow.index("\n  plan:\n") : workflow.index("\n  format:\n")]
        self.assertIn(
            "      actions: write\n",
            plan_job,
            "The plan job reads past runs to find main's last green build, "
            "and cancels its own run when the merge queue has dropped the build",
        )
        self.assertIn("      windows_only: ${{ fromJSON(needs.plan.outputs.livecut_windows_only) }}\n", workflow)
        self.assertIn("      build_only: ${{ fromJSON(needs.plan.outputs.livecut_build_only) }}\n", workflow)
        self.assertIn("./cmake/windows-release.ps1 -Modules -NoTests:($env:SKIP_TESTS -eq 'true')", workflow)
        self.assertRegex(
            workflow,
            r"      matrix:\n        products: \$\{\{ fromJSON\(needs\.plan\.outputs\.macos_batches\) "
            r"\}\}\n    uses: \./\.github/workflows/macos-product\.yml\n    with:\n"
            r"      products: \$\{\{ matrix\.products \}\}\n",
            "native.yml's macos job must run macos-product.yml once for each of the plan's macos_batches",
        )

    def test_each_lane_asks_for_as_few_runners_as_its_products_fit(self):
        self.assertEqual(native.batches([], 8), [])
        self.assertEqual(native.batches(["a", "b"], 8), ["a b"])
        self.assertEqual(native.batches(list("abcdefghi"), 8), ["a c e g i", "b d f h"])
        # Greedy LPT balances total duration rather than stacking every round's heaviest product into batch 0.
        lpt = native.batches(
            ["p1", "p2", "p3", "p4", "p5", "p6"], 3, {"p1": 100, "p2": 90, "p3": 80, "p4": 70, "p5": 20, "p6": 10}
        )
        self.assertEqual(len(lpt), 2)
        loads = [sum({"p1": 100, "p2": 90, "p3": 80, "p4": 70, "p5": 20, "p6": 10}[p] for p in b.split()) for b in lpt]
        self.assertGreaterEqual(loads[0], loads[1], "Heaviest batch first, lightest batch last (for lint_shared)")
        self.assertLessEqual(loads[0] - loads[1], 20)
        # Capacity is respected even when weights are highly skewed.
        skewed = native.batches(
            ["huge", "a", "b", "c", "d", "e"], 3, {"huge": 1000, "a": 1, "b": 1, "c": 1, "d": 1, "e": 1}
        )
        self.assertTrue(all(len(b.split()) <= 3 for b in skewed))

        plugins = [p for p in CATALOGUE if p != "livecut-redux"]
        own = [f"products/{p}/engine/a.cpp" for p in plugins]
        message = (
            "Under GitHub Team the org gets 60 concurrent standard jobs and 5 macOS jobs: macOS stays <= 5 jobs "
            "(4 batches + Livecut) while Ubuntu runs 6 batches of 6, Windows 4 batches of 9, and RealtimeSanitizer "
            "3 batches of 12. Past these counts, add places to the lane's job and raise native.BATCH."
        )
        # (changes, event, the most jobs each lane may plan, the most jobs the whole build may plan)
        cases: tuple[tuple[list[str] | None, native.Event, dict[native.Lane, int], int], ...] = (
            (["modules/dsp/include/hba/dsp/gain.h"], "pull_request", {"ubuntu": 6, "windows": 1}, 14),
            (own[:8], "pull_request", {"ubuntu": 2, "windows": 1}, 7),
            (
                ["modules/dsp/include/hba/dsp/gain.h"],
                "merge_group",
                {"ubuntu": 6, "realtime": 3, "windows": 4, "macos": 4},
                25,
            ),
            (own[:8], "merge_group", {"ubuntu": 2, "realtime": 1, "windows": 1, "macos": 1}, 9),
            (own[:20], "merge_group", {"ubuntu": 4, "realtime": 2, "windows": 3, "macos": 3}, 16),
            (own, "merge_group", {"ubuntu": 6, "realtime": 3, "windows": 4, "macos": 4}, 22),
            (None, "main", {"ubuntu": 6, "realtime": 3, "windows": 4, "macos": 4}, 28),
        )
        for changes, event, lanes, total in cases:
            with self.subTest(changes=changes and len(changes), event=event):
                plan = native.plan_checks(CATALOGUE, changes, event=event)
                sizes = native.PULL_REQUEST_BATCH if event == "pull_request" else native.BATCH
                plan_batches: dict[native.Lane, list[str]] = {
                    "ubuntu": plan["ubuntu_batches"],
                    "realtime": plan["realtime_batches"],
                    "windows": plan["windows_batches"],
                    "macos": plan["macos_batches"],
                }
                self.assertEqual({lane for lane in native.BATCH if lane in plan["jobs"]}, set(lanes))
                for lane, runners in lanes.items():
                    batches = [batch.split() for batch in plan_batches[lane]]
                    products = plan[native.BATCHED[lane]]
                    weights = native.LANE_SECONDS[lane]
                    default_w = float(max(weights.values()))
                    self.assertLessEqual(len(batches), runners, f"{lane}: {message}")
                    self.assertEqual(len(batches), -(-len(products) // sizes[lane]))
                    self.assertEqual(
                        sorted(p for batch in batches for p in batch),
                        sorted(products),
                        f"Every product planned on {lane} is in exactly one of its batches",
                    )
                    self.assertTrue(all(0 < len(batch) <= sizes[lane] for batch in batches))
                    for batch in batches:
                        batch_weights = [float(weights.get(p, default_w)) for p in batch]
                        self.assertEqual(batch_weights, sorted(batch_weights, reverse=True))
                    batch_totals = [sum(float(weights.get(p, default_w)) for p in batch) for batch in batches]
                    self.assertEqual(batch_totals, sorted(batch_totals, reverse=True))
                jobs = 2 + sum(
                    len(plan_batches[job])
                    if job in plan_batches
                    else 1 + (job == "livecut" and not plan["livecut_windows_only"])
                    for job in plan["jobs"]
                )
                self.assertLessEqual(jobs, total, message)

    def test_batch_workflows_share_ccache_and_parallelize_modules_ctest(self):
        native_yml = (native.ROOT / ".github/workflows/native.yml").read_text()
        macos_yml = (native.ROOT / ".github/workflows/macos-product.yml").read_text()
        win_ps1 = (native.ROOT / "cmake/windows-release.ps1").read_text()
        self.assertEqual(native_yml.count("CCACHE_REMOTE_STORAGE=file://$RUNNER_TEMP/batch-ccache"), 2)
        self.assertIn("CCACHE_REMOTE_STORAGE=file:///", native_yml)
        self.assertIn("CCACHE_REMOTE_STORAGE=file://$RUNNER_TEMP/batch-ccache", macos_yml)
        self.assertIn("ctest --test-dir modules/build -j 4", native_yml)
        self.assertIn("ctest --test-dir modules/build-san -j 2", native_yml)
        self.assertIn("ctest --test-dir modules/build -j 4", win_ps1)
        self.assertIn("VCPKG_DEFAULT_BINARY_CACHE:", native_yml)
        self.assertIn("vcpkg-afterbar-win64-", native_yml)
        self.assertIn("llvm-win64-slim-", native_yml)

    def test_a_batch_numbers_its_products_for_its_lanes_steps(self):
        self.assertEqual(native.places("ubuntu", "kick-stencil cutline"), ["product1=kick-stencil", "product2=cutline"])
        for lane, size in native.BATCH.items():
            with self.subTest(lane=lane):
                self.assertLessEqual(
                    native.PULL_REQUEST_BATCH[lane],
                    size,
                    "A lane's job has a step for each of BATCH's places, a pull request's too",
                )
                self.assertEqual(len(native.places(lane, " ".join(["p"] * size))), size)
                for batch in ("", " ".join(["p"] * (size + 1))):
                    with self.assertRaisesRegex(ValueError, rf"BATCH\['{lane}'\]"):
                        native.places(lane, batch)
        script = native.ROOT / "factory/quality/native.py"
        numbered = subprocess.run(
            [sys.executable, script, "places", "realtime", "kick-stencil cutline"],
            check=False,
            capture_output=True,
            text=True,
        )
        self.assertEqual((numbered.returncode, numbered.stdout), (0, "product1=kick-stencil\nproduct2=cutline\n"))
        refused = subprocess.run(
            [sys.executable, script, "places", "macos"], check=False, capture_output=True, text=True
        )
        self.assertEqual(refused.returncode, 1)
        self.assertTrue(refused.stdout.startswith("::error title=macos batch::"), refused.stdout)

    def test_a_batch_builds_each_product_as_its_own_job_did(self):
        native_yml = (native.ROOT / ".github/workflows/native.yml").read_text()
        jobs = dict(
            re.findall(
                r"\n  ([\w-]+):\n(.*?)(?=\n  # .*\n|\n  [\w-]+:\n|\Z)",
                native_yml[native_yml.index("\njobs:\n") :],
                re.S,
            )
        )
        windows_name = (
            "${{ steps.batch.outputs.product{n} == 'torus-glide' && "
            "needs.plan.outputs.windows_editor_only == 'true' && 'Shared editor' || "
            "steps.batch.outputs.product{n} }} · Windows x64"
        )
        lanes: dict[native.Lane, tuple[str, str, str, str]] = {
            "ubuntu": (
                jobs["ubuntu"],
                "ubuntu-product",
                "${{ steps.batch.outputs.product{n} }} · Ubuntu x64",
                (
                    "          quality-base: ${{ needs.plan.outputs.lint_base }}\n"
                    "          cache-only: ${{ needs.plan.outputs.cache_only }}\n"
                ),
            ),
            "realtime": (
                jobs["realtime"],
                "realtime-product",
                "${{ steps.batch.outputs.product{n} }} · RealtimeSanitizer",
                "          cache-only: ${{ needs.plan.outputs.cache_only }}\n",
            ),
            "windows": (
                jobs["windows"],
                "windows-product",
                windows_name,
                (
                    "          editor-only: ${{ needs.plan.outputs.windows_editor_only }}\n"
                    "          skip-tests: ${{ needs.plan.outputs.windows_skip_tests }}\n"
                ),
            ),
            "macos": (
                (native.ROOT / ".github/workflows/macos-product.yml").read_text(),
                "macos-plugin",
                "${{ steps.batch.outputs.product{n} }} · macOS",
                "          cache-only: ${{ steps.batch.outputs.cache-only }}\n",
            ),
        }
        for lane, (job, action, name, extra) in lanes.items():
            with self.subTest(lane=lane):
                for n in range(1, native.BATCH[lane] + 1):
                    self.assertRegex(
                        job,
                        re.escape(
                            f"      - name: {name.replace('{n}', str(n))}\n"
                            f"        if: ${{{{ !cancelled() && steps.batch.outputs.product{n} "
                            f"!= '' }}}}\n"
                        )
                        + r"        timeout-minutes: \d+\n"
                        + re.escape(
                            f"        uses: ./.github/actions/{action}\n        with:\n"
                            f"          product: ${{{{ steps.batch.outputs.product{n} }}}}\n{extra}"
                        ),
                        f"The {lane} job needs a step for each place in a batch, product1 to "
                        f"product<native.BATCH['{lane}']>, each running `if: ${{{{ !cancelled() && ... }}}}` "
                        "so that one product's failure leaves the batch's other products built and tested",
                    )
                self.assertEqual(job.count(f"uses: ./.github/actions/{action}\n"), native.BATCH[lane])
                self.assertIn(f'factory/quality/native.py places {lane} "$PRODUCTS" >> "$GITHUB_OUTPUT"', job)
                if lane != "macos":
                    self.assertIn(
                        f"        products: ${{{{ fromJSON(needs.plan.outputs.{lane}_batches) }}}}\n",
                        job,
                        f"native.yml's {lane} job must run once for each of the plan's {lane}_batches",
                    )
                self.assertRegex(job, r"(?m)^    timeout-minutes: 180$")
        actions = {
            "macos-plugin": (
                "ccache-mac-${{ inputs.product }}-plugin-",
                "ccache-mac-",
                "junit-macos",
                ("ctest --preset ci", "pluginval.sh", "clap-validator.sh", "auval.sh"),
            ),
            "ubuntu-product": (
                "ccache-ubuntu-${{ inputs.product }}-",
                "ccache-ubuntu-",
                "junit-ubuntu",
                ("ctest --preset ci", "linux_runtime.py check", "linux-distros.sh", "studio-lint"),
            ),
            "realtime-product": (
                "ccache-rtsan-${{ inputs.product }}-",
                "ccache-rtsan-",
                "junit-rtsan",
                ("cmake --workflow --preset rtsan",),
            ),
            "windows-product": (
                "ccache-windows-${{ inputs.product }}-",
                "ccache-windows-",
                "junit-windows",
                ("./cmake/windows-release.ps1 -Product $env:PRODUCT -Preset $env:PRESET",),
            ),
        }
        for action, (own, fallback, junit, runs) in actions.items():
            text = (native.ROOT / ".github/actions" / action / "action.yml").read_text()
            for part in (
                f"        path: .ccache\n        key: {own}${{{{ github.sha }}}}\n",
                f"        restore-keys: |\n          {own}\n          {fallback}\n",
                f"        name: {junit}-${{{{ inputs.product }}}}\n",
                "    - name: Name the product that failed\n      if: failure()\n",
                *runs,
            ):
                with self.subTest(action=action, part=part):
                    self.assertIn(
                        part,
                        text,
                        "Each product of a batch restores the ccache main saved for it (the "
                        "same path and keys, or every product starts cold), runs what its own "
                        "job ran, names its failure, and keeps its own JUnit artifact",
                    )

    def test_macos_products_are_dealt_longest_first_and_the_ranking_names_real_plugins(self):
        # Unranked (new) products lead in catalogue order; ranked ones follow MACOS_LONGEST_FIRST, whatever the
        # catalogue order. Written against the tuple, so the weekly CI-health task can re-rank it.
        ranked = list(reversed(native.MACOS_LONGEST_FIRST))
        self.assertEqual(
            native.longest_first(["next-a", *ranked, "next-b"]), ["next-a", "next-b", *native.MACOS_LONGEST_FIRST]
        )
        self.assertEqual(len(set(native.MACOS_LONGEST_FIRST)), len(native.MACOS_LONGEST_FIRST))
        self.assertLessEqual(set(native.MACOS_LONGEST_FIRST), set(CATALOGUE) - {"livecut-redux"})
        plan = native.plan_checks(CATALOGUE, None)
        self.assertEqual(plan["macos"], native.longest_first([p for p in CATALOGUE if p != "livecut-redux"]))

    def test_showcase_engine_changes_trigger_factory_without_rebuilding_on_ui_only_edits(self):
        products = ["cutline", "livecut-redux", "kick-stencil"]
        engine_plan = native.plan_checks(products, ["products/cutline/engine/src/engine.cpp"])
        self.assertIn("factory", engine_plan["jobs"])
        livecut_engine_plan = native.plan_checks(products, ["products/livecut-redux/src/engine/Cutter.cpp"])
        self.assertIn("factory", livecut_engine_plan["jobs"])
        ui_plan = native.plan_checks(products, ["products/cutline/ui/src/Grid.cpp"])
        self.assertNotIn("factory", ui_plan["jobs"])
        kick_stencil_plan = native.plan_checks(products, ["products/kick-stencil/engine/src/engine.cpp"])
        self.assertNotIn("factory", kick_stencil_plan["jobs"])

    def test_the_studio_mark_builds_every_product_that_draws_it(self):
        self.assertIn(native.STUDIO_MARK, (native.ROOT / "cmake/StudioProduct.cmake").read_text())
        plan = native.plan_checks(CATALOGUE, [native.STUDIO_MARK], event="merge_group")
        self.assertEqual(plan["products"], CATALOGUE)
        for lane in ("macos", "windows"):
            self.assertEqual(set(plan[lane]), set(CATALOGUE) - {"livecut-redux"})
        self.assertIn("livecut", plan["jobs"])
        self.assertEqual(plan["realtime"], [], "the engine tests draw no About page")
        for other in ("design/studio/mark.svg", "design/studio/render-installers.sh"):
            self.assertEqual(native.plan_checks(CATALOGUE, [other], event="merge_group")["products"], [])

    def test_diptych_reads_instrument_filters_and_marks_but_showcase_reads_only_the_filters(self):
        filters = ("products/kymogram/core/include/vn/zplane_law.h", "products/kymogram/core/include/vn/biquad.h")
        marks = [
            f"products/{p}/brand/logo/{p}-mark-on-dark.svg" for p in ("nitride", "kymogram", "tract-form", "hba-2x9")
        ]
        for path in (*filters, *marks, "products/nitride/core/include/hl/params.h"):
            with self.subTest(path=path):
                plan = native.plan_checks(CATALOGUE, [path], event="merge_group")
                for lane in ("products", "macos", "windows"):
                    self.assertEqual(set(plan[lane]), {path.split("/")[1], "diptych"})
                self.assertEqual(native.showcase_source(path), path in filters)
        for path in (
            "products/nitride/engine/src/engine.cpp",
            "products/nitride/core/include/hl/filter_law.h",
            "products/kymogram/engine/src/space.h",
            "products/nitride/brand/logo/nitride-mark-on-light.svg",
            "products/hba-2x9/ui/src/pages.cpp",
        ):
            with self.subTest(path=path):
                plan = native.plan_checks(CATALOGUE, [path])
                self.assertEqual(plan["products"], [path.split("/")[1]])
                self.assertFalse(native.showcase_source(path))

    def test_shared_module_tests_rebuild_only_the_products_that_compile_them(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = {
                "modules/CMakeLists.txt": "add_executable(hba_modules_tests\n    dsp/tests/GainTests.cpp\n    dsp/tests/VoiceTests.cpp)\n",
                "products/a/tests/CMakeLists.txt": 'add_executable(t\n  "${PROJECT_SOURCE_DIR}/../../modules/dsp/tests/GainTests.cpp")\n',
                "products/b/tests/CMakeLists.txt": 'target_sources(t PRIVATE "${PROJECT_SOURCE_DIR}/../../modules/host/tests/Drop.mm")\n'
                'add_subdirectory("${PROJECT_SOURCE_DIR}/../../modules/host/tests/extra" extra)\n',
                "products/c/CMakeLists.txt": "add_subdirectory(engine)\n",
                "cmake/StudioProject.cmake": 'add_executable(p "${HBA_STUDIO_ROOT}/modules/host/tests/Programs.cpp")\n',
                # Build trees are skipped even when a fetched dependency spells the same path.
                "products/c/build/dev/_deps/x/CMakeLists.txt": "modules/dsp/tests/GainTests.cpp\n",
            }
            for name, text in files.items():
                (root / name).parent.mkdir(parents=True, exist_ok=True)
                (root / name).write_text(text)
            products = ["a", "b", "c"]

            def plan(path):
                return native.plan_checks(products, [path], root=root)

            gain = plan("modules/dsp/tests/GainTests.cpp")
            self.assertEqual(gain["products"], ["a"])
            self.assertEqual(gain["macos"], ["a"])
            self.assertEqual(
                set(gain["jobs"]), {"ubuntu", "format", "realtime", "modules", "windows-modules", "windows", "macos"}
            )
            # Only the modules jobs compile this one.
            self.assertEqual(plan("modules/dsp/tests/VoiceTests.cpp")["jobs"], ["format", "modules", "windows-modules"])
            drop = plan("modules/host/tests/Drop.mm")
            self.assertEqual(drop["products"], ["b"])
            self.assertNotIn("modules", drop["jobs"])
            # A file inside a test directory that a product adds whole.
            self.assertEqual(plan("modules/host/tests/extra/Nested.cpp")["products"], ["b"])
            self.assertEqual(plan("modules/host/tests/extra/CMakeLists.txt")["products"], ["b"])
            # One the studio's own CMake builds into every product.
            self.assertEqual(plan("modules/host/tests/Programs.cpp")["products"], products)
            # Helper headers count for every consumer of their module's tests.
            self.assertEqual(plan("modules/dsp/tests/Helpers.h")["products"], ["a"])
            self.assertIn("modules", plan("modules/dsp/tests/Helpers.h")["jobs"])
            # An unreferenced new test is only format-checked; shared code outside tests/ still reaches everyone.
            self.assertEqual(plan("modules/dsp/tests/Orphan.cpp")["jobs"], ["format"])
            self.assertEqual(plan("modules/dsp/include/hba/dsp/gain.h")["products"], products)

    def test_format_probes_reach_every_product_including_afterbar(self):
        for source in ("clap_probe.cpp", "vst3_probe.cpp", "plugin_library.h"):
            probe = f"modules/plugin-host/testing/{source}"
            for event in native.EVENTS:
                with self.subTest(event=event, probe=probe):
                    plan = native.plan_checks(CATALOGUE, [probe], event=event, keys_changed=lambda _: False)
                    self.assertEqual(plan["products"], CATALOGUE, f"{probe} must reach every product's format test")
                    self.assertEqual(plan["realtime"], [])
                    if event != "pull_request":
                        for lane in ("macos", "windows"):
                            self.assertIn("afterbar", plan[lane])
        self.assertNotIn("afterbar", native.affected(CATALOGUE, ["modules/visage-ui/include/hba/kit/controls.h"]))

    def test_every_shared_test_spelled_in_product_cmake_selects_its_product(self):
        pattern = re.compile(r"modules/[^/\s\"]+/tests/[^\s\")]+")
        found = 0
        for product in CATALOGUE:
            for path in sorted(set(pattern.findall(native.cmake_text(native.ROOT / "products" / product)))):
                if path.startswith("modules/plugin-host/tests/windows"):
                    continue  # Planned separately as the Windows editor target.
                found += 1
                with self.subTest(product=product, path=path):
                    self.assertIn(product, native.affected(CATALOGUE, [path]))
        self.assertGreater(found, 0)
        for shared in ("ProgramListTests.cpp", "AboutTests.cpp", "MidiLearnTests.cpp", "HostFormatTests.cpp"):
            self.assertEqual(native.affected(CATALOGUE, [f"modules/plugin-host/tests/{shared}"]), CATALOGUE)

    def test_module_include_roots_cover_every_module_cmake_include_dir(self):
        declared: set[str] = set()
        pattern = re.compile(r'target_include_directories\([^)]*"\$\{CMAKE_CURRENT_SOURCE_DIR\}/([^"]+)"\)')
        for cmake_file in sorted((native.ROOT / "modules").rglob("CMakeLists.txt")):
            if cmake_file == native.ROOT / "modules/CMakeLists.txt":
                continue
            parent_rel = cmake_file.parent.relative_to(native.ROOT).as_posix()
            for match in pattern.findall(cmake_file.read_text()):
                declared.add(f"{parent_rel}/{match}")
        self.assertEqual(
            declared,
            set(native.MODULE_INCLUDE_ROOTS),
            "Keep native.MODULE_INCLUDE_ROOTS synchronized with every modules/**/CMakeLists.txt include directory",
        )

    def test_platform_only_module_sources_match_cmake_guards(self):
        host_cmake = (native.ROOT / "modules/plugin-host/CMakeLists.txt").read_text()
        visage_cmake = (native.ROOT / "modules/visage-ui/CMakeLists.txt").read_text()
        self.assertRegex(host_cmake, r"if\(APPLE\)\s+target_sources\(hba_plugin_host INTERFACE[^\n]*MacSurface\.mm")
        self.assertRegex(
            visage_cmake,
            r'if\(CMAKE_SYSTEM_NAME STREQUAL "Linux"\)\s+target_sources\(hba_visage_ui PRIVATE src/x11_file_drag\.cpp\)',
        )

    def test_module_dependency_graph_scopes_narrow_headers_and_falls_back_conservatively(self):
        # Real-repo narrow headers select only their true transitive consumers.
        self.assertEqual(
            native.affected(CATALOGUE, ["modules/dsp/include/hba/dsp/grain_engine.h"]),
            ["livecut-redux", "kymogram", "kindred"],
        )
        self.assertEqual(
            native.affected(CATALOGUE, ["modules/dsp/include/hba/dsp/modal.h"]),
            ["cutline", "strike-body"],
        )
        self.assertEqual(
            native.affected(CATALOGUE, ["modules/core/include/hba/core/drum_map.h"]),
            ["cutline", "afterbar"],
        )
        self.assertEqual(
            native.affected(CATALOGUE, ["modules/core/testing/allocations.cpp"]),
            ["skewline", "hba-g96", "kymogram", "kindred", "wakefield", "timeslip"],
        )
        # Headers included via a product's shared module test source (e.g. pole-field -> DspModulesTests.cpp) are caught.
        self.assertEqual(
            native.affected(CATALOGUE, ["modules/dsp/include/hba/dsp/envelope_curve.h"]),
            ["pole-field", "kick-stencil"],
        )
        self.assertEqual(
            native.affected(CATALOGUE, ["modules/dsp/include/hba/dsp/envelope_curve.h"], realtime=True),
            ["pole-field", "kick-stencil"],
        )
        # Vendored HIIR headers flow through oversampling.h to the exact same products.
        self.assertEqual(
            native.affected(CATALOGUE, ["modules/dsp/third_party/hiir/hiir/Downsampler2xFpu.h"]),
            native.affected(CATALOGUE, ["modules/dsp/include/hba/dsp/oversampling.h"]),
        )
        # Platform-only module sources run only on the platform that compiles them.
        mac = native.plan_checks(CATALOGUE, ["modules/plugin-host/src/MacSurface.mm"], event="merge_group")
        self.assertEqual(mac["jobs"], ["format", "macos", "livecut"])
        self.assertEqual(mac["products"], [])
        self.assertEqual(mac["windows"], [])
        self.assertNotIn("afterbar", mac["macos"])
        linux = native.plan_checks(CATALOGUE, ["modules/visage-ui/src/x11_file_drag.cpp"], event="merge_group")
        self.assertEqual(linux["jobs"], ["ubuntu", "format"])
        self.assertEqual(linux["windows"], [])
        self.assertEqual(linux["macos"], [])
        self.assertNotIn("afterbar", linux["products"])
        # modules/CMakeLists.txt is read only by the standalone modules jobs.
        mods = native.plan_checks(CATALOGUE, ["modules/CMakeLists.txt"], event="merge_group")
        self.assertEqual(mods["jobs"], ["modules", "windows-modules"])
        self.assertEqual((mods["products"], mods["realtime"], mods["windows"], mods["macos"]), ([], [], [], []))
        # UI/plugin-only product edits skip RealtimeSanitizer; engine and preset edits keep it.
        ui_edit = native.plan_checks(CATALOGUE, ["products/kymogram/ui/src/stage.cpp"], event="merge_group")
        self.assertNotIn("realtime", ui_edit["jobs"])
        self.assertEqual(ui_edit["realtime"], [])
        eng_edit = native.plan_checks(CATALOGUE, ["products/kymogram/engine/src/engine.cpp"], event="merge_group")
        self.assertIn("realtime", eng_edit["jobs"])
        self.assertEqual(eng_edit["realtime"], ["kymogram"])
        preset_edit = native.plan_checks(CATALOGUE, ["products/kymogram/presets/01-init.json"], event="merge_group")
        self.assertIn("realtime", preset_edit["jobs"])
        self.assertEqual(preset_edit["realtime"], ["kymogram"])
        # Plugin-host and visage-ui headers never trigger RealtimeSanitizer.
        mpe_plan = native.plan_checks(CATALOGUE, ["modules/plugin-host/include/hba/host/mpe.h"], event="merge_group")
        self.assertNotIn("realtime", mpe_plan["jobs"])
        self.assertLess(len(mpe_plan["products"]), len(CATALOGUE))

        # Synthetic fixture: transitive headers, missing/deleted fallback, non-C++ fallback, unrecognized .cpp fallback.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            fixture = {
                "modules/dsp/include/hba/dsp/leaf.h": "#pragma once\n",
                "modules/dsp/include/hba/dsp/mid.h": '#include "hba/dsp/leaf.h"\n',
                "modules/dsp/include/hba/dsp/unused.h": "#pragma once\n",
                "modules/visage-ui/fonts/Inter.ttf": "font-bytes",
                "modules/dsp/src/orphan.cpp": "int f() { return 0; }\n",
                "products/alpha/CMakeLists.txt": "hba_product_setup(AL)\n",
                "products/alpha/engine/a.cpp": '#include "hba/dsp/mid.h"\n',
                "products/beta/CMakeLists.txt": "hba_product_setup(BT)\n",
                "products/beta/ui/b.cpp": '#include "hba/dsp/leaf.h"\n',
                "products/gamma/CMakeLists.txt": "hba_product_setup(GM)\n",
                "products/gamma/engine/c.cpp": "int c() { return 0; }\n",
            }
            for rel, content in fixture.items():
                (root / rel).parent.mkdir(parents=True, exist_ok=True)
                (root / rel).write_text(content)
            prods = ["alpha", "beta", "gamma"]
            self.assertEqual(native.affected(prods, ["modules/dsp/include/hba/dsp/mid.h"], root=root), ["alpha"])
            self.assertEqual(
                native.affected(prods, ["modules/dsp/include/hba/dsp/leaf.h"], root=root),
                ["alpha", "beta"],
            )
            self.assertEqual(
                native.affected(prods, ["modules/dsp/include/hba/dsp/leaf.h"], root=root, realtime=True),
                ["alpha"],
            )
            self.assertEqual(native.affected(prods, ["modules/dsp/include/hba/dsp/unused.h"], root=root), [])
            # Missing/deleted header, non-C++ asset, and unrecognized compiled .cpp all fall back conservatively.
            self.assertEqual(native.affected(prods, ["modules/dsp/include/hba/dsp/deleted.h"], root=root), prods)
            self.assertEqual(native.affected(prods, ["modules/visage-ui/fonts/Inter.ttf"], root=root), prods)
            self.assertEqual(native.affected(prods, ["modules/dsp/src/orphan.cpp"], root=root), prods)
            # An unknown future product not on disk is always conservatively included.
            self.assertEqual(
                native.affected([*prods, "delta"], ["modules/dsp/include/hba/dsp/mid.h"], root=root),
                ["alpha", "delta"],
            )

    def test_main_reruns_only_the_jobs_whose_caches_went_stale(self):
        plugins = [p for p in self.products if p != "livecut-redux"]
        lock = native.refresh_checks(self.products, ["web/package-lock.json", "web/app/page.tsx"])
        self.assertEqual(lock["jobs"], ["website"])
        self.assertEqual(lock["products"], [])
        flags = native.refresh_checks(self.products, ["cmake/native-presets.json", "products/tract-form/engine/x.cpp"])
        self.assertEqual(
            flags["jobs"],
            ["ubuntu", "realtime", "modules", "windows-modules", "windows", "macos", "livecut", "factory"],
        )
        self.assertEqual(
            (flags["products"], flags["macos"], flags["windows"]),
            (self.products, native.longest_first(plugins), plugins),
        )
        self.assertFalse(flags["livecut_windows_only"])
        toolchain = native.refresh_checks(self.products, ["cmake/windows-release.ps1"])
        self.assertEqual(toolchain["jobs"], ["windows-modules", "windows", "livecut"])
        self.assertTrue(toolchain["livecut_windows_only"])
        self.assertEqual(
            native.refresh_checks(self.products, ["cmake/patches/windows/visage.cmake"])["jobs"], ["windows", "livecut"]
        )
        self.assertEqual(native.refresh_checks(self.products, ["cmake/ubuntu-26.04-packages.txt"])["jobs"], ["ubuntu"])
        self.assertEqual(
            native.refresh_checks(self.products, ["cmake/macos-build-tools.sh"])["jobs"], ["macos", "livecut"]
        )
        self.assertEqual(
            native.refresh_checks(self.products, ["README.md", "products/kick-stencil/engine/a.cpp"])["jobs"], []
        )
        # The shared visible test presets change what runs, never what compiles: every product is tested, no cache
        # goes stale. (Their tests-* bases live in native-presets.json, which does refresh every cache.)
        self.assertEqual(native.refresh_checks(self.products, ["cmake/native-test-presets.json"])["jobs"], [])
        self.assertEqual(
            native.plan_checks(self.products, ["cmake/native-test-presets.json"])["products"], self.products
        )
        # Workflow edits count only when they touch cache keys, pinned tools or compilers.
        workflow = ".github/workflows/livecut.yml"
        self.assertEqual(native.refresh_checks(self.products, [workflow], lambda path: False)["jobs"], [])
        self.assertEqual(native.refresh_checks(self.products, [workflow], lambda path: True)["jobs"], ["livecut"])
        action = ".github/actions/macos-plugin/action.yml"
        self.assertEqual(native.refresh_checks(self.products, [action], lambda path: False)["jobs"], [])
        stale = native.refresh_checks(self.products, [action], lambda path: True)
        self.assertEqual(
            (stale["jobs"], stale["macos_batches"]),
            (
                ["macos"],
                native.batches(native.longest_first(plugins), native.BATCH["macos"], native.LANE_SECONDS["macos"]),
            ),
        )
        for lane_key, batch_key in (
            ("ubuntu", "ubuntu_batches"),
            ("realtime", "realtime_batches"),
            ("windows", "windows_batches"),
        ):
            action = f".github/actions/{lane_key}-product/action.yml"
            with self.subTest(action=action):
                self.assertEqual(native.refresh_checks(self.products, [action], lambda path: False)["jobs"], [])
                stale = native.refresh_checks(self.products, [action], lambda path: True)
                self.assertEqual(stale["jobs"], [lane_key])
                self.assertTrue(stale[batch_key])
        self.assertEqual(
            native.refresh_checks(self.products, [".github/workflows/native.yml"])["jobs"],
            ["ubuntu", "realtime", "modules", "windows-modules", "windows"],
        )
        everything = native.refresh_checks(self.products, None)
        self.assertNotIn("format", everything["jobs"])
        self.assertIn("website", everything["jobs"])
        self.assertTrue(
            all(native.refresh_checks(self.products, c)["research_gain"] is False for c in (None, ["cmake/CPM.cmake"]))
        )

    def test_cache_key_lines_are_recognised(self):
        for line in (
            "          key: vst3sdk-validator-${{ runner.os }}-${{ env.VST3SDK_COMMIT }}",
            "  VST3SDK_TAG: v3.8.2_build_1",
            "  VST3SDK_COMMIT: 3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96",
            "  PLUGINVAL_VERSION: v1.0.5",
            "      CC: clang-23",
            "            ccache-ubuntu-${{ matrix.product }}-",
            "  CCACHE_MAXSIZE: 750M",
            "          cache-dependency-path: web/package-lock.json",
        ):
            self.assertTrue(native.CACHE_KEY_LINE.search(line), line)
        for line in ("      - run: ctest --preset dev", "    timeout-minutes: 45", "  CMAKE_BUILD_PARALLEL_LEVEL: 4"):
            self.assertFalse(native.CACHE_KEY_LINE.search(line), line)

    def test_action_bumps_and_comments_leave_cache_keys_alone(self):
        for line in (
            "      - uses: actions/cache@v6",
            "        uses: actions/cache/restore@v6",
            "      - uses: actions/setup-node@v7",
            "      # Restore the ccache main saved; PRs never save one.",
        ):
            self.assertFalse(native.changes_cache_key(line), line)
        for line in ("          key: ccache-ubuntu-${{ matrix.product }}-${{ github.sha }}", "  CCACHE_MAXSIZE: 750M"):
            self.assertTrue(native.changes_cache_key(line), line)

    def test_store_workflows_run_the_release_tests_that_read_them(self):
        for workflow in (
            ".github/workflows/publish.yml",
            ".github/workflows/edition.yml",
            ".github/workflows/note.yml",
            ".github/workflows/archive-backfill.yml",
            ".github/workflows/store-watch.yml",
            ".github/workflows/retire.yml",
            ".github/workflows/queue-watch.yml",
            ".github/workflows/verify-downloads.yml",
            ".github/workflows/added-later.yml",
        ):
            with self.subTest(workflow=workflow):
                self.assertEqual(native.plan_checks(self.products, [workflow])["jobs"], ["factory"])

    def test_every_file_the_release_tests_read_runs_them(self):
        # test_release.py and test_bundle.py read each plug-in's formats from its own CMakeLists.txt, and
        # test_notices.py holds the notices to what notices.py writes.
        for path in ("products/cutline/plugin/CMakeLists.txt", "products/cutline/CMakeLists.txt"):
            for event in native.EVENTS:
                with self.subTest(path=path, event=event):
                    self.assertIn("factory", native.plan_checks(self.products, [path], event=event)["jobs"])
        self.assertEqual(native.plan_checks(self.products, ["THIRD-PARTY-NOTICES.txt"])["jobs"], ["factory"])

    def test_quality_unit_tests_leave_the_plan_to_the_other_changes(self):
        research = [f"research/performance/{name}" for name in ("README.md", "probe.cpp", "report.py", "run.py")]
        tests = sorted((native.ROOT / "factory/quality").glob("test_*.py"))
        self.assertTrue(tests)
        for path in tests:
            with self.subTest(path=path):
                loader = unittest.TestLoader()
                suite = loader.discover(str(path.parent), pattern=path.name)
                self.assertFalse(loader.errors)
                self.assertGreater(suite.countTestCases(), 0, "Keep standalone quality tests in unittest discovery")
        product = ["products/afterbar/tests/AboutTests.cpp"]
        for event in native.EVENTS:
            for other in ([], research, product, research + product, ["cmake/StudioProject.cmake"]):
                expected = native.plan_checks(CATALOGUE, other, event=event)
                expected_jobs = [job for job in native.JOB_ORDER if job in {*expected["jobs"], "python"}]
                for path in tests:
                    test = path.relative_to(native.ROOT).as_posix()
                    with self.subTest(event=event, test=test, other=other):
                        actual = native.plan_checks(CATALOGUE, [test, *other], event=event)
                        self.assertEqual(actual, {**expected, "jobs": expected_jobs})
                        if not other or other == research:
                            self.assertEqual(actual["jobs"], ["format", "python"] if other else ["python"])
            for name in ("native.py", "ci_summary.py", "test_unknown.py", "nested/test_future.py"):
                plan = native.plan_checks(CATALOGUE, [f"factory/quality/{name}"], event=event)
                self.assertEqual(plan["products"], CATALOGUE)
                self.assertIn("modules", plan["jobs"])
                self.assertIn("python", plan["jobs"])

    def test_files_no_build_reads_select_no_native_jobs(self):
        for path in (
            ".clangd",
            "modules/AGENTS.md",
            "cmake/CLAUDE.md",
            "products/tract-form/AGENTS.md",
            "factory/agent-evals/cases/hears-a-bounce/prompt.txt",
        ):
            with self.subTest(path=path):
                for event in native.EVENTS:
                    self.assertEqual(native.plan_checks(self.products, [path], event=event)["jobs"], [])
        for path in (
            "factory/agent-evals/run.py",
            "factory/quality/ci_health.py",
            "factory/quality/probe.py",
            "factory/quality/ready.py",
            "factory/quality/test_ci_health.py",
            "factory/quality/test_ci_summary.py",
            "factory/quality/repo_rules.py",
            "factory/quality/test_repo_rules.py",
            "factory/quality/test_catalog.py",
            "factory/quality/test_macros_lib.py",
        ):
            with self.subTest(path=path):
                plan = native.plan_checks(self.products, [path])
                self.assertEqual(plan["jobs"], ["python"])
                self.assertEqual(plan["products"], [])
        self.assertIn("modules", native.plan_checks(self.products, ["factory/quality/native.py"])["jobs"])

    def test_python_and_config_edits_run_python_gate_without_native_builds(self):
        for event in native.EVENTS:
            for path in (
                "pyproject.toml",
                "film/pyproject.toml",
                "film/uv.lock",
                "film/music/requirements.txt",
                "film/delivery.py",
                "film/tests/run_ci.py",
                ".claude/skills/hba-preset-macros/scripts/macro_audit.py",
            ):
                with self.subTest(event=event, path=path):
                    plan = native.plan_checks(CATALOGUE, [path], event=event)
                    self.assertEqual(plan["jobs"], ["python"])
                    self.assertEqual((plan["products"], plan["windows"], plan["macos"]), ([], [], []))
            cpp_plan = native.plan_checks(CATALOGUE, ["products/kick-stencil/plugin/src/PluginEditor.cpp"], event=event)
            self.assertNotIn("python", cpp_plan["jobs"])
            module_plan = native.plan_checks(CATALOGUE, ["modules/dsp/include/hba/dsp/gain.h"], event=event)
            self.assertNotIn("python", module_plan["jobs"])

    def test_modules_job_covers_public_headers_and_standalone_sources(self):
        for path in (
            "modules/plugin-host/core/include/hba/host/latest_render.h",
            "modules/plugin-host/core/include/hba/host/preset_save.h",
            "modules/plugin-host/include/hba/host/plugin_editor.h",
            "modules/visage-ui/include/hba/kit/graph.h",
            "modules/dsp/include/hba/dsp/gain.h",
            "modules/core/include/hba/core/history.h",
            "modules/CMakeLists.txt",
            "cmake/StudioHelpers.cmake",
            "modules/visage-ui/src/movement_edit.cpp",
            "modules/visage-ui/tests/CurveEditTests.cpp",
            "modules/visage-ui/src/kit/model.cpp",
            "modules/visage-ui/tests/KitMutateTests.cpp",
        ):
            with self.subTest(path=path):
                self.assertIn("modules", native.plan_checks(self.products, [path])["jobs"])
        for path in (
            "modules/visage-ui/src/kit/graph.cpp",
            "modules/plugin-host/src/midi_expression.cpp",
            "modules/visage-ui/include/third_party/vendor.h",
        ):
            with self.subTest(path=path):
                plan = native.plan_checks(self.products, [path])
                self.assertNotIn("modules", plan["jobs"])
                self.assertEqual(plan["products"], self.products)

    def test_modules_job_covers_every_source_the_modules_suite_compiles(self):
        suite = (native.ROOT / "modules/CMakeLists.txt").read_text()
        sources = re.findall(r"^\s+(\S+\.(?:cpp|mm))\)?$", suite, re.M)
        self.assertTrue(sources)
        missed = [s for s in sources if "modules" not in native.plan_checks(self.products, [f"modules/{s}"])["jobs"]]
        self.assertEqual(missed, [], "modules/CMakeLists.txt compiles these, so add them to native.MODULES_JOB_SOURCES")

    def test_macos_only_inputs_rebuild_every_plugin_on_macos_alone(self):
        plugins = [p for p in self.products if p != "livecut-redux"]
        for path in ("cmake/patches/macos/visage-1.0.0-macos-key-passthrough.patch", "cmake/macos-build-tools.sh"):
            with self.subTest(path=path):
                plan = native.plan_checks(self.products, [path])
                self.assertEqual(plan["jobs"], ["macos", "livecut"])
                self.assertEqual(plan["macos"], native.longest_first(plugins))
                self.assertEqual((plan["products"], plan["windows"]), ([], []))
                self.assertFalse(plan["livecut_windows_only"])
        self.assertEqual(
            native.refresh_checks(self.products, ["cmake/patches/macos/a.patch"])["jobs"], ["macos", "livecut"]
        )
        combined = native.plan_checks(self.products, ["cmake/macos-build-tools.sh", "products/tract-form/engine/a.cpp"])
        self.assertEqual(combined["products"], ["tract-form"])
        self.assertEqual(combined["macos"], native.longest_first(plugins))

    def test_a_patch_for_ios_alone_builds_nothing(self):
        dependencies = (native.ROOT / "cmake/StudioDependencies.cmake").read_text()
        before, _, inside = dependencies.partition('if(CMAKE_SYSTEM_NAME STREQUAL "iOS")')
        guarded, _, after = inside.partition("endif()")
        self.assertIn("/patches/ios/", guarded)
        self.assertNotIn("/patches/ios/", before + after, "a patch outside this block reaches the jobs: build them")
        patch = "cmake/patches/ios/visage-1.0.0-ios.patch"
        self.assertTrue((native.ROOT / patch).is_file())
        plan = native.plan_checks(self.products, [patch])
        self.assertEqual((plan["products"], plan["macos"], plan["windows"], plan["realtime"]), ([], [], [], []))
        self.assertEqual(plan["jobs"], [])
        self.assertEqual(native.refresh_checks(self.products, [patch])["jobs"], [])
        combined = native.plan_checks(self.products, [patch, "products/tract-form/engine/a.cpp"])
        self.assertEqual(combined["products"], ["tract-form"])

    def test_a_patch_for_every_platform_rebuilds_every_product_on_each(self):
        plugins = [p for p in self.products if p != "livecut-redux"]
        for patch in ("cmake/patches/juce/juce-9.0.7.cmake", "cmake/patches/visage/visage-1.0.0-emoji-colours.patch"):
            with self.subTest(patch=patch):
                self.assertTrue((native.ROOT / patch).is_file())
                plan = native.plan_checks(self.products, [patch])
                self.assertEqual(
                    (plan["products"], plan["macos"], plan["windows"]),
                    (self.products, native.longest_first(plugins), plugins),
                )
                self.assertTrue({"ubuntu", "realtime", "windows", "macos", "livecut"}.issubset(plan["jobs"]))
                self.assertEqual(
                    native.refresh_checks(self.products, [patch])["jobs"],
                    ["ubuntu", "realtime", "modules", "windows-modules", "windows", "macos", "livecut", "factory"],
                )

    def test_every_dependency_cache_key_hashes_the_patches_for_every_platform(self):
        # A cache never saves again under a key it matched, so a patch the key ignores is applied afresh in every job.
        keys = [
            (path.name, key)
            for path in sorted((native.ROOT / ".github").rglob("*.yml"))
            for key in re.findall(r"(?m)^\s+key: ((?:cpm-plugin|ccache-universal-release)-.*)$", path.read_text())
        ]
        self.assertTrue(keys)
        for folder in ("juce", "visage"):
            missing = [name for name, key in keys if f"'cmake/patches/{folder}/**'" not in key]
            self.assertEqual(missing, [], f"add 'cmake/patches/{folder}/**' to these workflows' hashFiles(...)")

    def test_validator_script_changes_exercise_their_macos_and_windows_fetch(self):
        for script in ("factory/release/pluginval.sh", "factory/release/clap-validator.sh"):
            with self.subTest(script=script):
                plan = native.plan_checks(self.products, [script])
                self.assertIn("livecut", plan["jobs"])
                self.assertFalse(plan["livecut_windows_only"])

    def test_unreachable_or_zero_base_falls_back_to_full_build(self):
        self.assertIsNone(native.changed_files(""))
        self.assertIsNone(native.changed_files("0" * 40))
        self.assertIsNone(native.changed_files("deadbeef" * 5))

    def test_editor_index_reads_the_real_commands_for_a_new_catalog_entry(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            product = root / "products" / "new"
            build = product / "build" / "dev"
            build.mkdir(parents=True)
            command = dict(
                directory=str(build), file=str(product / "engine.cpp"), arguments=["clang++", "-c", "engine.cpp"]
            )
            vendor = dict(command, file=str(product / "libs/JUCE/vendor.cpp"))
            generated = dict(command, file=str(build / "BinaryData.cpp"))
            (build / "compile_commands.json").write_text(json.dumps([command, vendor, generated, command]))
            commands, indexed = native.editor_commands(root, ["new"])
            self.assertEqual(commands, [command])
            self.assertEqual(indexed, ["new"])
            with self.assertRaises(FileNotFoundError):
                native.editor_commands(root, ["new"], preset="engine")
            engine = build.with_name("engine")
            engine.mkdir()
            engine_command = dict(command, directory=str(engine))
            (engine / "compile_commands.json").write_text(json.dumps([engine_command]))
            self.assertEqual(
                native.editor_commands(root, ["missing", "new"], skip_missing=True, preset="engine"),
                ([engine_command], ["new"]),
            )
            commands_avail, indexed_avail = native.editor_commands(root, ["new", "missing"], skip_missing=True)
            self.assertEqual(commands_avail, [command])
            self.assertEqual(indexed_avail, ["new"])
            with self.assertRaises(FileNotFoundError):
                native.editor_commands(root, ["missing"])

    def test_names_shared_test_returns_false_for_non_shared_paths(self):
        self.assertFalse(
            native.names_shared_test("add_subdirectory(modules/core)", "products/kick-stencil/a.cpp", "modules/")
        )

    def test_cmake_cache_value_lint_and_main_cli_paths(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp) / "build"
            build.mkdir()
            self.assertIsNone(native.cmake_cache_value(build, "CMAKE_BUILD_TYPE"))
            (build / "CMakeCache.txt").write_text("CMAKE_BUILD_TYPE:STRING=Release\nEMPTY:STRING=\n", encoding="utf-8")
            self.assertEqual(native.cmake_cache_value(build, "CMAKE_BUILD_TYPE"), "Release")
            self.assertIsNone(native.cmake_cache_value(build, "EMPTY"))

            (build / "compile_commands.json").write_text("[]", encoding="utf-8")
            with self.assertRaisesRegex(SystemExit, "No studio translation units"):
                native.lint("kick-stencil", build, None, "run-clang-tidy", "clang-tidy")

            tu = native.ROOT / "products/kick-stencil/engine/src/voice.cpp"
            (build / "compile_commands.json").write_text(
                json.dumps(
                    [{"directory": str(build), "file": str(tu), "output": "CMakeFiles/kick-stencil.dir/voice.cpp.o"}]
                ),
                encoding="utf-8",
            )
            with (
                unittest.mock.patch.object(native, "build_depends", return_value={}),
                unittest.mock.patch.object(subprocess, "run") as run_mock,
                contextlib.redirect_stdout(io.StringIO()) as out,
            ):
                native.lint("kick-stencil", build, None, "run-clang-tidy", "clang-tidy")
            run_mock.assert_called_once()
            self.assertIn("kick-stencil: checking 1 of 1 studio translation units", out.getvalue())

        with (
            unittest.mock.patch.object(sys, "argv", ["native.py", "places", "ubuntu", "kick-stencil", "cutline"]),
            contextlib.redirect_stdout(io.StringIO()) as out,
        ):
            native.main()
        self.assertEqual(out.getvalue().splitlines(), ["product1=kick-stencil", "product2=cutline"])

        too_many = [f"p{i}" for i in range(native.BATCH["ubuntu"] + 1)]
        with (
            unittest.mock.patch.object(sys, "argv", ["native.py", "places", "ubuntu", *too_many]),
            contextlib.redirect_stdout(io.StringIO()) as out,
            self.assertRaises(SystemExit) as exited,
        ):
            native.main()
        self.assertEqual(exited.exception.code, 1)
        self.assertIn("::error title=ubuntu batch::", out.getvalue())

        with (
            unittest.mock.patch.object(sys, "argv", ["native.py", "editor", "not-a-product"]),
            contextlib.redirect_stderr(io.StringIO()),
            self.assertRaises(SystemExit),
        ):
            native.main()
