"""Every plug-in release.yml may release needs a saved VST3 session and independent parameter expectations, and its
Audio Unit must open the same sessions."""
from contextlib import redirect_stdout
import io
import json
import re
import struct
import unittest
from pathlib import Path
from types import SimpleNamespace

import verify_recall
from release import PRODUCTS, catalog, plugins, product

# A product in development needs no session until it can be released (factory/release/README.md).
RELEASABLE = [slug for slug, item in PRODUCTS.items() if catalog.is_releasable(item)]


class RecallFixtures(unittest.TestCase):
    def test_every_plug_in_has_a_session_and_parameter_expectations(self):
        fixtures = Path(__file__).with_name("fixtures")
        parameters = json.loads((fixtures / "parameters.json").read_text())
        keys = [plugin["key"] for slug in RELEASABLE for plugin in plugins(product(slug))]
        self.assertEqual(set(parameters), set(keys))
        for key in keys:
            with self.subTest(plugin=key):
                self.assertTrue((fixtures / f"{key}.vststate").read_bytes())
                self.assertTrue(parameters[key])
                for value in parameters[key].values():
                    self.assertGreaterEqual(value, 0)
                    self.assertLessEqual(value, 1)

    def test_sessions_from_before_a_change_of_format_still_open(self):
        # Livecut Redux 2.1 and Pole Field 1.2 changed their sessions' parameters; each still opens what the release
        # before saved. A release that changes a product's format adds its predecessor's session to earlier.json.
        fixtures = Path(__file__).with_name("fixtures")
        earlier = json.loads((fixtures / "earlier.json").read_text())
        keys = [plugin["key"] for slug in RELEASABLE for plugin in plugins(product(slug))]
        self.assertLessEqual({"livecut-redux", "pole-field"}, set(earlier))
        self.assertLessEqual(set(earlier), set(keys))
        for key, versions in earlier.items():
            for version, expected in versions.items():
                with self.subTest(plugin=key, version=version):
                    self.assertTrue((fixtures / f"{key}-{version}.vststate").read_bytes())
                    self.assertTrue(expected)
                    for value in expected.values():
                        self.assertGreaterEqual(value, 0)
                        self.assertLessEqual(value, 1)
        # An earlier session no entry names is one nothing checks: every product's tests open each one and compare
        # the values here (modules/plugin-host/tests/RecallTests.cpp).
        named = {f"{key}-{version}.vststate" for key, versions in earlier.items() for version in versions}
        dated = {path.name for path in fixtures.glob("*-*.*.*.vststate")}
        self.assertEqual(dated - named, set(), "add each session to fixtures/earlier.json with the values it holds")

    def test_fixture_parameter_keys_exist_in_product_parameter_references(self):
        # VST3 synthesizes Bypass and Program parameters that Audio Units do not expose by name;
        # checking fixture keys against each product's own parameter reference catches those before a Mac release.
        root = Path(__file__).parents[2]
        fixtures = Path(__file__).with_name("fixtures")
        norm = lambda name: re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_")
        tables = [("parameters.json", json.loads((fixtures / "parameters.json").read_text())),
                  ("earlier.json", {key: expected for key, versions in json.loads((fixtures / "earlier.json").read_text()).items()
                                    for expected in versions.values()})]
        for source, entries in tables:
            for key, expected in entries.items():
                reference = root / f"products/{key}/docs/parameters.json"
                if not reference.is_file():
                    continue
                known = {}
                for item in json.loads(reference.read_text(encoding="utf-8"))["parameters"]:
                    known.setdefault(norm(item["name"]), []).append(item["name"])
                    known.setdefault(item["id"], []).append(item["name"])
                with self.subTest(source=source, plugin=key):
                    unknown = [name for name in expected if name not in known]
                    self.assertEqual(unknown, [], f"{source} for {key} names parameters absent from {reference.name}")


NAMES = {"morph_x": "Morph X", "drive": "Drive", "mix": "Mix", "resonance": "Resonance"}


class PoleField:
    """Pole Field's VST3 as pedalboard hosts it: each session fixture restores what parameters.json expects of it."""
    loaded = []

    def __init__(self, path):
        self.parameters = {key: SimpleNamespace(name=name, raw_value=0.0) for key, name in NAMES.items()}
        self.loaded.append(Path(path).name)

    @property
    def raw_state(self):
        raise NotImplementedError

    @raw_state.setter
    def raw_state(self, saved):
        for session, expected in verify_recall.sessions("pole-field").items():
            if saved == (verify_recall.FIXTURES / f"{session}.vststate").read_bytes():
                for key, value in expected.items():
                    self.parameters[key].raw_value = value


def audio_unit(deaf=False, forgets=(), also=()):
    """au-session.swift's answers for Pole Field's Audio Unit, which restores what parameters.json expects of each
    session's plug-in state unless `deaf`, saves every parameter but those named in `forgets`, and has a parameter
    for each name in `also` besides its own."""
    def open_sessions(component, states):
        PoleField.loaded.append(Path(component).name)
        names = dict(enumerate([*NAMES.values(), "Bypass", *also]))
        answers = []
        for state in states:
            restored = {name: 0.0 for name in names.values()}
            for session, expected in verify_recall.sessions("pole-field").items():
                if not deaf and state == verify_recall.plugin_state(
                        (verify_recall.FIXTURES / f"{session}.vststate").read_bytes()):
                    restored |= {NAMES[key]: value for key, value in expected.items()}
            answers.append({"names": {str(n): name for n, name in names.items()},
                            "restored": {str(n): restored[name] for n, name in names.items()},
                            "reopened": {str(n): 0.0 if name in forgets else restored[name]
                                         for n, name in names.items()}})
        return answers
    return open_sessions


class AudioUnitRecall(unittest.TestCase):
    def setUp(self):
        PoleField.loaded = []

    def test_a_mac_release_checks_the_audio_unit_after_the_vst3(self):
        workflow = (Path(__file__).parents[2] / ".github/workflows/release.yml").read_text()
        step = workflow[workflow.index("- name: Validate each installed Mac Audio Unit"):]
        self.assertIn('verify_recall.py "$PRODUCT" "$vst3"', step[:step.index("\n      - ")])
        with redirect_stdout(io.StringIO()) as out:
            verify_recall.main(["pole-field", "/Library/Audio/Plug-Ins/VST3/Pole Field.vst3"], PoleField,
                               audio_unit(), "darwin")
        self.assertEqual(PoleField.loaded, ["Pole Field.vst3", "Pole Field.component"])
        self.assertIn("Restored previous AU session pole-field-1.1.3 and reopened it", out.getvalue())
        PoleField.loaded = []
        with redirect_stdout(io.StringIO()):
            verify_recall.main(["pole-field", "/usr/lib/vst3/Pole Field.vst3"], PoleField, audio_unit(), "linux")
        self.assertEqual(PoleField.loaded, ["Pole Field.vst3"])

    def test_every_session_carries_the_plug_in_state_a_juce_host_wrote(self):
        self.assertEqual(verify_recall.juce_base64("1.A..."), b"\x01")
        self.assertEqual(verify_recall.juce_base64("2.+GA.."), b"\xff\x11")
        for session in sorted(verify_recall.FIXTURES.glob("*.vststate")):
            with self.subTest(session=session.stem):
                state = verify_recall.plugin_state(session.read_bytes())
                if PRODUCTS.get(session.stem, {}).get("kind") == "composer":
                    self.assertIn(b"afterbar", state)
                    self.assertIn(b"tracks", state)
                    self.assertIn(b"brief", state)
                    continue
                size, = struct.unpack("<I", state[4:8])
                self.assertEqual(state[:4], b"VC2!")
                self.assertIn(len(state), (size + 8, size + 9))
                self.assertNotIn(verify_recall.PRIVATE_DATA, state)

    def test_composition_must_survive_both_formats_even_without_parameters(self):
        class Forgetful:
            raw_state = property(lambda self: b"", lambda self, state: None)

        with self.assertRaises(ValueError):
            verify_recall.verify_vst3("afterbar", "x", lambda path: Forgetful())
        with self.assertRaisesRegex(ValueError, "composition changed"):
            verify_recall.verify_audio_unit("afterbar", "x", {}, lambda *args: [{"preservedState": False}])

    def test_macos_checks_the_installed_audio_unit_beside_the_vst3(self):
        vst3 = "/Library/Audio/Plug-Ins/VST3/Pole Field.vst3"
        self.assertEqual(verify_recall.audio_unit(vst3, None, "darwin"),
                         Path("/Library/Audio/Plug-Ins/Components/Pole Field.component"))
        self.assertEqual(verify_recall.audio_unit(vst3, "/tmp/Pole Field.component", "darwin"),
                         Path("/tmp/Pole Field.component"))
        self.assertIsNone(verify_recall.audio_unit(vst3, None, "linux"))

    def test_an_audio_unit_that_ignores_an_old_session_fails(self):
        with self.assertRaisesRegex(ValueError, r"^pole-field \(AU\): morph_x: restored 0.0, expected 0.71"):
            verify_recall.verify_audio_unit("pole-field", "Pole Field.component", NAMES, audio_unit(deaf=True))

    def test_an_audio_unit_that_forgets_a_parameter_when_saved_fails(self):
        with redirect_stdout(io.StringIO()), self.assertRaisesRegex(
                ValueError, r"^pole-field-1.1.3 \(AU, saved and reopened\): Mix \(#2\): restored 0.0, expected 0.9"):
            verify_recall.verify_audio_unit("pole-field", "Pole Field.component", NAMES, audio_unit(forgets=("Mix",)))

    def test_a_name_two_audio_unit_parameters_share_fails(self):
        with self.assertRaisesRegex(ValueError, r"^pole-field \(AU\): drive: 2 parameters are called Drive"):
            verify_recall.verify_audio_unit("pole-field", "Pole Field.component", NAMES, audio_unit(also=("Drive",)))
