import re
import unittest

import notices


class ThirdPartyNoticesTests(unittest.TestCase):
    def setUp(self):
        self.text = (notices.ROOT / notices.NOTICES).read_text(encoding="utf-8")

    def test_the_asio_notice_names_the_configured_windows_app(self):
        self.assertIn(f"{notices.asio_product()} standalone app on Windows only", self.text)

    def test_the_notices_name_the_versions_the_build_pins(self):
        written = re.search(r"^Pins: .*$", self.text, re.M)
        self.assertEqual(
            written and written.group(0),
            notices.pin_line(notices.pins()),
            f"{notices.NOTICES} was written for other versions than {notices.PINS} pins now, so an "
            "installer would carry the wrong notices. Build any product so CPM fetches the new pins, "
            'run `python3 factory/release/notices.py --cache "$HOME/.cache/CPM"` (your '
            "CPM_SOURCE_CACHE) and commit the file.",
        )

    def test_every_pin_is_either_noticed_or_known_not_to_ship(self):
        build_only = {"glslang_source", "spirv_cross_source", "Catch2"}
        unknown = sorted(set(notices.pins()) - set(notices.SHIPPED_PINS) - build_only)
        self.assertEqual(
            unknown,
            [],
            f"{notices.PINS} pins {unknown}, which factory/release/notices.py does not "
            "know. If its code reaches an installer, add it to SHIPPED_PINS and to components() with "
            "its licence file; if it only builds or tests, add it to build_only here.",
        )

    def test_the_notices_carry_what_their_licences_ask_for(self):
        for needed, why in (
            ("Copyright (c) Raw Material Software Limited", "JUCE's copyright line"),
            ("# PolyForm Noncommercial License 1.0.0", "the PolyForm Noncommercial text studio plug-ins are under"),
            ("JUCE 9 End User Licence Agreement", "the commercial JUCE notice for PolyForm-Noncommercial plug-ins"),
            ("Livecut Redux standalone app on Windows only", "the Livecut-only ASIO SDK scope"),
            ("GNU AFFERO GENERAL PUBLIC LICENSE", "the AGPL text JUCE is used under for Livecut Redux"),
            ("GNU GENERAL PUBLIC LICENSE", "the GPL text the ASIO SDK and Livecut Redux are under"),
            ("Copyright Vital Audio, LLC", "Visage's MIT notice"),
            ("The FreeType Project", "the credit the FreeType licence requires"),
            ("The Inter Project Authors", "the Inter font's OFL notice"),
            ("Independent JPEG Group", "the credit the IJG licence requires"),
            ("VST is a registered trademark of Steinberg Media Technologies GmbH.", "Steinberg's VST line"),
            ("ASIO is a registered trademark of Steinberg Media Technologies GmbH.", "Steinberg's ASIO line"),
            (f"Copyright (C) 2026 {notices.HOLDER}.", "the studio's own copyright line"),
            ('with Reserved Font Name "Lato"', "the Lato font's OFL notice"),
            ("Copyright (C) 2021 by ODDSound Ltd.", "MTS-ESP's 0BSD notice"),
        ):
            with self.subTest(needed=needed):
                self.assertIn(
                    needed,
                    self.text,
                    f"{notices.NOTICES} has lost {why}: restore it in factory/release/notices.py and run it again.",
                )


if __name__ == "__main__":
    unittest.main()
