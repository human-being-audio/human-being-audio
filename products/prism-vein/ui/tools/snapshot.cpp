// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Renders or drives the editor without a window, with the real engine playing. The script language is the kit's
// (hba/kit/script.h); its `note on` plays the demo loop through the effect, and holds a MIDI chord (F A C E) where
// Chords From is MIDI; `note off` stops both.
#include "fake_model.h"
#include "pv/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    pv::ui::FakeModel model;
    return hba::kit::runSnapshotMain<pv::ui::Editor>(
        argc, argv, model,
        {.name = "pv-ui-snapshot",
         .note =
             [&model](bool on) {
                 model.play(on, model.get(pv::ParamId::chordSource) == static_cast<float>(pv::ChordSource::midi));
             },
         // Prism Vein's own keys: a chord slot's pitch classes ("chord.2.mask", 12 bits) and root
         // ("chord.2.root"), and the engine's chord ("playing.slot").
         .value = [&model](const std::string& key) -> std::optional<float> {
             if (key == "playing.slot")
                 return static_cast<float>(model.visuals().slot + 1);
             if (key.size() >= 12 && key.starts_with("chord.") && key[7] == '.') {
                 const int slot = key[6] - '1';
                 if (slot < 0 || slot >= pv::kChordSlots)
                     return std::nullopt;
                 const auto c = model.chords()[static_cast<std::size_t>(slot)];
                 if (key.substr(8) == "mask")
                     return static_cast<float>(c.mask);
                 if (key.substr(8) == "root")
                     return static_cast<float>(c.root);
             }
             return std::nullopt;
         },
         .playFrames = 165});
}
