"""Load old host sessions in the installed plugin. Requires pedalboard 0.9.26.

    verify_recall.py PRODUCT BUNDLE [--au COMPONENT]

fixtures/<product>.vststate is the plug-in's old session and parameters.json[<product>] what that session restores.

On macOS the Audio Unit is checked too, by default the one installed as /Library/Audio/Plug-Ins/Components/<name>.component:
au-session.swift opens each old session as an Audio Unit host saves it, then saves it and opens that in a new instance."""

import argparse
import json
import os
import struct
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from math import isclose
from pathlib import Path
from release import PRODUCTS, plugin_named, product

# Tract Form's session came from the pre-branding build at e1cb736; Livecut Redux's from its studio-kit build at 81d63eb.
# Pole Field's reference session came from its first 0.1.0 candidate (5833dfc).
# earlier.json names sessions the releases before a change of format saved (Livecut Redux 2.0.4, recorded by that
# release's own code), which a release must still open as they played. Continuum 1.0.0's is the exception: 2.0
# replaced the engines it set, and opens it with the parameters it kept.
FIXTURES = Path(__file__).with_name("fixtures")
COMPONENTS = Path("/Library/Audio/Plug-Ins/Components")
# MemoryBlock::toBase64Encoding's alphabet: JUCE's VST3 host writes each state as "<size>.<six bits a character>".
JUCE_BASE64 = ".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+"
PRIVATE_DATA = b"JUCEPrivateData"


def juce_base64(text):
    size, encoded = text.split(".", 1)
    value = 0
    for index, char in enumerate(encoded):
        value |= JUCE_BASE64.index(char) << (6 * index)
    return value.to_bytes(len(encoded) * 6 // 8 + 1, "little")[: int(size)]


def plugin_state(session):
    """The plug-in's own state inside a JUCE VST3 host session: what JUCE's Audio Unit keeps as jucePluginState."""
    if session[:4] != b"VC2!":
        raise ValueError("not a JUCE host session")
    (size,) = struct.unpack("<I", session[4:8])
    component = juce_base64(ET.fromstring(session[8 : 8 + size].rstrip(b"\0")).findtext("IComponent"))
    # JUCE's VST3 wrapper follows the state with a zero, its private data, that data's size and PRIVATE_DATA.
    if component.endswith(PRIVATE_DATA):
        (private,) = struct.unpack("<q", component[-len(PRIVATE_DATA) - 8 : -len(PRIVATE_DATA)])
        component = component[: -len(PRIVATE_DATA) - 8 - private - 8]
    return component


def sessions(key):
    found = {key: json.loads((FIXTURES / "parameters.json").read_text())[key]}
    for version, expected in json.loads((FIXTURES / "earlier.json").read_text()).get(key, {}).items():
        found[f"{key}-{version}"] = expected
    return found


def check(label, actual, expected):
    for name, value in expected.items():
        if name not in actual:
            raise ValueError(f"{label}: {name}: no such parameter")
        if not isclose(actual[name], value, abs_tol=1.0e-6):
            raise ValueError(f"{label}: {name}: restored {actual[name]}, expected {value}")


def verify_vst3(key, bundle, load_plugin):
    """Checks each session in the VST3 and answers each checked parameter's name as the plug-in gives it."""
    plugin = load_plugin(str(bundle))
    names = {}
    for session, expected in sessions(key).items():
        fixture = (FIXTURES / (session + ".vststate")).read_bytes()
        plugin.raw_state = fixture
        if PRODUCTS[key].get("kind") == "composer" and plugin_state(plugin.raw_state) != plugin_state(fixture):
            raise ValueError(f"{session} (VST3): the composition changed on recall")
        check(f"{session} (VST3)", {name: plugin.parameters[name].raw_value for name in expected}, expected)
        names.update((name, plugin.parameters[name].name) for name in expected)
        print("Restored previous VST3 session", session)
    return names


def open_audio_unit_sessions(component, states):
    """au-session.swift's answer for each plug-in state: what the Audio Unit restored and what a new one reopened."""
    with tempfile.TemporaryDirectory() as tmp:
        paths = []
        for index, state in enumerate(states):
            paths.append(Path(tmp) / f"{index}.state")
            paths[-1].write_bytes(state)
        # The registrar may not yet list the Audio Unit the package has just installed; it rescans when restarted.
        subprocess.run(["pkill", "-9", "-x", "-u", str(os.getuid()), "AudioComponentRegistrar"], check=False)
        script = Path(__file__).with_name("au-session.swift")
        lines = subprocess.run(
            ["swift", str(script), str(component), *map(str, paths)],
            check=True,
            stdout=subprocess.PIPE,
            text=True,
            timeout=600,
        ).stdout.splitlines()
    # A plug-in may print to stdout as well.
    return [json.loads(line) for line in lines if line.startswith('{"')]


def verify_audio_unit(key, component, names, open_sessions=open_audio_unit_sessions):
    found = sessions(key)
    answers = open_sessions(component, [plugin_state((FIXTURES / (s + ".vststate")).read_bytes()) for s in found])
    if len(answers) != len(found):
        raise ValueError(f"{component}: opened {len(answers)} of {len(found)} sessions")
    for (session, expected), answer in zip(found.items(), answers):
        if PRODUCTS[key].get("kind") == "composer" and not answer["preservedState"]:
            raise ValueError(f"{session} (AU): the composition changed on recall")
        # Parameters are keyed by ID: two can share a name.
        labels = {number: f"{name} (#{number})" for number, name in answer["names"].items()}
        restored = {labels[number]: value for number, value in answer["restored"].items()}
        reopened = {labels.get(number, f"#{number}"): value for number, value in answer["reopened"].items()}
        named = {}
        for name in expected:
            matches = [number for number, label in answer["names"].items() if label == names[name]]
            if len(matches) > 1:
                raise ValueError(f"{session} (AU): {name}: {len(matches)} parameters are called {names[name]}")
            if matches:
                named[name] = answer["restored"][matches[0]]
        check(f"{session} (AU)", named, expected)
        # A saved project reopens in a new instance: it must come back as every parameter stood when it was saved.
        check(f"{session} (AU, saved and reopened)", reopened, restored)
        print("Restored previous AU session", session, "and reopened it after saving")


def audio_unit(bundle, au, platform=sys.platform):
    """The Audio Unit to check beside the VST3 at `bundle`: none off macOS."""
    if platform != "darwin":
        return None
    return Path(au) if au else COMPONENTS / Path(bundle).with_suffix(".component").name


def main(argv=None, load_plugin=None, open_sessions=open_audio_unit_sessions, platform=sys.platform):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("product")
    parser.add_argument("bundle", type=Path)
    parser.add_argument("--au", type=Path, help="the Audio Unit, when it is not the installed one")
    args = parser.parse_args(argv)
    if load_plugin is None:
        from pedalboard import load_plugin
    key = plugin_named(product(args.product), args.bundle.name.removesuffix(".vst3"))["key"]
    names = verify_vst3(key, args.bundle, load_plugin)
    component = audio_unit(args.bundle, args.au, platform)
    if component:
        verify_audio_unit(key, component, names, open_sessions)


if __name__ == "__main__":
    main()
