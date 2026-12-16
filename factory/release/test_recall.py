"""Every plug-in release.yml may release needs a saved VST3 session and independent parameter expectations, and its
Audio Unit must open the same sessions."""

import io
import json
import re
import struct
import unittest
from contextlib import redirect_stdout
from dataclasses import dataclass
from pathlib import Path
from typing import ClassVar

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
        # Livecut Redux 2.1 changed its sessions' parameters and still opens what the release before saved. A release
        # that changes a product's format adds its predecessor's session to earlier.json.
        fixtures = Path(__file__).with_name("fixtures")
        earlier = json.loads((fixtures / "earlier.json").read_text())
        keys = [plugin["key"] for slug in RELEASABLE for plugin in plugins(product(slug))]
        self.assertLessEqual({"livecut-redux"}, set(earlier))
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

        def norm(name):
            return re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_")

        tables = [
            ("parameters.json", json.loads((fixtures / "parameters.json").read_text())),
            (
                "earlier.json",
                {
                    key: expected
                    for key, versions in json.loads((fixtures / "earlier.json").read_text()).items()
                    for expected in versions.values()
                },
            ),
        ]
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


NAMES = {"gain_high": "Gain High", "gain_low": "Gain Low", "swing": "Swing"}


@dataclass
class _Param:
    name: str
    raw_value: float


class LivecutRedux:
    """Livecut Redux's VST3 as pedalboard hosts it: each session fixture, its earlier one's too, restores what
    parameters.json and earlier.json expect of it."""

    loaded: ClassVar[list[object]] = []

    def __init__(self, path: str) -> None:
        self.parameters = {key: _Param(name=name, raw_value=0.0) for key, name in NAMES.items()}
        self.loaded.append(Path(path).name)

    @property
    def raw_state(self) -> bytes:
        raise NotImplementedError

    @raw_state.setter
    def raw_state(self, saved: bytes) -> None:
        for session, expected in verify_recall.sessions("livecut-redux").items():
            if saved == (verify_recall.FIXTURES / f"{session}.vststate").read_bytes():
                for key, value in expected.items():
                    self.parameters[key].raw_value = value


def audio_unit(deaf=False, forgets=(), also=()):
    """au-session.swift's answers for Livecut Redux's Audio Unit, which restores what parameters.json expects of each
    session's plug-in state unless `deaf`, saves every parameter but those named in `forgets`, and has a parameter
    for each name in `also` besides its own."""

    def open_sessions(component, states):
        LivecutRedux.loaded.append(Path(component).name)
        names = dict(enumerate([*NAMES.values(), "Bypass", *also]))
        answers = []
        for state in states:
            restored = dict.fromkeys(names.values(), 0.0)
            for session, expected in verify_recall.sessions("livecut-redux").items():
                if not deaf and state == verify_recall.plugin_state(
                    (verify_recall.FIXTURES / f"{session}.vststate").read_bytes()
                ):
                    restored |= {NAMES[key]: value for key, value in expected.items()}
            answers.append(
                {
                    "names": {str(n): name for n, name in names.items()},
                    "restored": {str(n): restored[name] for n, name in names.items()},
                    "reopened": {str(n): 0.0 if name in forgets else restored[name] for n, name in names.items()},
                }
            )
        return answers

    return open_sessions


class AudioUnitRecall(unittest.TestCase):
    def setUp(self):
        LivecutRedux.loaded = []

    def test_a_mac_release_checks_the_audio_unit_after_the_vst3(self):
        workflow = (Path(__file__).parents[2] / ".github/workflows/release.yml").read_text()
        step = workflow[workflow.index("- name: Validate each installed Mac Audio Unit") :]
        self.assertIn('verify_recall.py "$PRODUCT" "$vst3"', step[: step.index("\n      - ")])
        with redirect_stdout(io.StringIO()) as out:
            verify_recall.main(
                ["livecut-redux", "/Library/Audio/Plug-Ins/VST3/Livecut Redux.vst3"],
                LivecutRedux,
                audio_unit(),
                "darwin",
            )
        self.assertEqual(LivecutRedux.loaded, ["Livecut Redux.vst3", "Livecut Redux.component"])
        self.assertIn("Restored previous AU session livecut-redux-2.0.4 and reopened it", out.getvalue())
        LivecutRedux.loaded = []
        with redirect_stdout(io.StringIO()):
            verify_recall.main(
                ["livecut-redux", "/usr/lib/vst3/Livecut Redux.vst3"], LivecutRedux, audio_unit(), "linux"
            )
        self.assertEqual(LivecutRedux.loaded, ["Livecut Redux.vst3"])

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
                (size,) = struct.unpack("<I", state[4:8])
                self.assertEqual(state[:4], b"VC2!")
                self.assertIn(len(state), (size + 8, size + 9))
                self.assertNotIn(verify_recall.PRIVATE_DATA, state)

    def test_composition_must_survive_both_formats_even_without_parameters(self):
        class Forgetful:
            parameters: ClassVar[dict[str, _Param]] = {}

            @property
            def raw_state(self) -> bytes:
                return b""

            @raw_state.setter
            def raw_state(self, state: bytes) -> None:
                pass

        with self.assertRaises(ValueError):
            verify_recall.verify_vst3("afterbar", "x", lambda path: Forgetful())
        with self.assertRaisesRegex(ValueError, "composition changed"):
            verify_recall.verify_audio_unit("afterbar", "x", {}, lambda *args: [{"preservedState": False}])

    def test_macos_checks_the_installed_audio_unit_beside_the_vst3(self):
        vst3 = "/Library/Audio/Plug-Ins/VST3/Pole Field.vst3"
        self.assertEqual(
            verify_recall.audio_unit(vst3, None, "darwin"),
            Path("/Library/Audio/Plug-Ins/Components/Pole Field.component"),
        )
        self.assertEqual(
            verify_recall.audio_unit(vst3, "/tmp/Pole Field.component", "darwin"), Path("/tmp/Pole Field.component")
        )
        self.assertIsNone(verify_recall.audio_unit(vst3, None, "linux"))

    def test_an_audio_unit_that_ignores_an_old_session_fails(self):
        with self.assertRaisesRegex(ValueError, r"^livecut-redux \(AU\): gain_high: restored 0.0, expected 0.89"):
            verify_recall.verify_audio_unit("livecut-redux", "Livecut Redux.component", NAMES, audio_unit(deaf=True))

    def test_an_audio_unit_that_forgets_a_parameter_when_saved_fails(self):
        with (
            redirect_stdout(io.StringIO()),
            self.assertRaisesRegex(
                ValueError,
                r"^livecut-redux-2.0.4 \(AU, saved and reopened\): Swing \(#2\): restored 0.0, "
                r"expected 0.32",
            ),
        ):
            verify_recall.verify_audio_unit(
                "livecut-redux", "Livecut Redux.component", NAMES, audio_unit(forgets=("Swing",))
            )

    def test_a_name_two_audio_unit_parameters_share_fails(self):
        with self.assertRaisesRegex(ValueError, r"^livecut-redux \(AU\): gain_high: 2 parameters are called Gain High"):
            verify_recall.verify_audio_unit(
                "livecut-redux", "Livecut Redux.component", NAMES, audio_unit(also=("Gain High",))
            )

    def test_plugin_state_rejects_session_without_icomponent_element(self):
        xml = b"<VST3PluginState/>"
        session = b"VC2!" + struct.pack("<I", len(xml)) + xml
        with self.assertRaisesRegex(ValueError, "no IComponent element"):
            verify_recall.plugin_state(session)

    def test_vst3_missing_expected_parameter_raises_value_error(self):
        class MissingParam(LivecutRedux):
            def __init__(self, path: str) -> None:
                super().__init__(path)
                self.parameters.pop("gain_high")

            @LivecutRedux.raw_state.setter
            def raw_state(self, saved: bytes) -> None:
                pass

        with self.assertRaisesRegex(ValueError, r"^livecut-redux \(VST3\): gain_high: no such parameter"):
            verify_recall.verify_vst3("livecut-redux", "Livecut Redux.vst3", MissingParam)

    def test_recall_validation_rejects_bad_headers_malformed_json_and_wrong_values(self):
        with self.assertRaisesRegex(ValueError, "not a JUCE host session"):
            verify_recall.plugin_state(b"NOPE")
        with self.assertRaisesRegex(ValueError, "Expected a parameter map"):
            verify_recall._float_map([])
        with self.assertRaisesRegex(ValueError, "Expected AU session JSON object"):
            verify_recall._as_au_answer([])

        class WrongValue(LivecutRedux):
            @LivecutRedux.raw_state.setter
            def raw_state(self, saved: bytes) -> None:
                pass

        with self.assertRaisesRegex(ValueError, r"^livecut-redux \(VST3\): gain_high: restored 0.0"):
            verify_recall.verify_vst3("livecut-redux", "Livecut Redux.vst3", WrongValue)

        with self.assertRaisesRegex(ValueError, r"livecut-redux \(AU\): gain_high: no such parameter"):
            verify_recall.verify_audio_unit(
                "livecut-redux",
                "Livecut Redux.component",
                NAMES,
                lambda *args: [{"names": {"0": "Swing"}, "restored": {"0": 0.0}, "reopened": {"0": 0.0}}] * 2,
            )
