# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
import unittest

import renew


def device(state, private=b"private Valence"):
    state = b'<?xml version="1.0"?> ' + state
    return b"VC2!" + len(state).to_bytes(4, "little") + state + private


class Renew(unittest.TestCase):
    def test_a_plug_ins_own_names_change_and_no_value_does(self):
        old = device(b'<Valence ValenceMatrix="a Valence b"><ValenceCurves x="</Valence"/></Valence>')
        new = device(b'<HBA2X9 HBA2X9Matrix="a Valence b"><HBA2X9Curves x="</Valence"/></HBA2X9>')
        self.assertEqual(renew.renew_state(old, {"Valence": "hba-2x9"}), (new, "hba-2x9"))

    def test_a_state_with_todays_name_stays_as_it_is(self):
        former = renew.former_roots()
        self.assertEqual(former["Valence"], "hba-2x9")
        self.assertIsNone(renew.renew_state(device(b"<HBA2X9/>"), former))


if __name__ == "__main__":
    unittest.main()
