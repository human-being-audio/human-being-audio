"""Load an old VST3 host state in the installed plugin. Requires pedalboard 0.9.26.

    verify_recall.py PRODUCT BUNDLE

The bundle's file name says which of the product's plug-ins it is; fixtures/<key>.vststate is its old session
and parameters.json[<key>] what that session restores, keyed as release.py plugins keys the plug-in."""
import json
import sys
from pathlib import Path
from math import isclose
from pedalboard import load_plugin
from release import plugin_named, product

# Tract Form's session came from the pre-branding build at e1cb736; Livecut Redux's from its studio-kit build at 81d63eb.
# Pole Field's reference session came from its first 0.1.0 candidate (5833dfc); Ligature Link's from its first, 2.1.2.
# earlier.json names sessions the releases before a change of format saved (Livecut Redux 2.0.4, Pole Field 1.1.3,
# each recorded by that release's own code), which a release must still open as they played.
fixtures = Path(__file__).with_name("fixtures")
slug, bundle = sys.argv[1:]
key = plugin_named(product(slug), Path(bundle).name.removesuffix(".vst3"))["key"]
sessions = {key: json.loads((fixtures / "parameters.json").read_text())[key]}
for version, expected in json.loads((fixtures / "earlier.json").read_text()).get(key, {}).items():
    sessions[f"{key}-{version}"] = expected
plugin = load_plugin(bundle)
for session, expected in sessions.items():
    plugin.raw_state = (fixtures / (session + ".vststate")).read_bytes()
    for name, value in expected.items():
        actual = plugin.parameters[name].raw_value
        if not isclose(actual, value, abs_tol=1.e-6):
            raise ValueError(f"{session}: {name}: old session restored {actual}, expected {value}")
    print("Restored previous VST3 session", session)
