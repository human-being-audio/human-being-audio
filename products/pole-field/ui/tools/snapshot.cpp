// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Renders or drives the editor without a window, with the real engine playing. The script language is the kit's
// (hba/kit/script.h); its `note on` plays the test material through Pole Field with a note (F2) held, `note off`
// stops it.
#include "fake_model.h"
#include "pf/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    pf::ui::FakeModel model;
    return hba::kit::runSnapshotMain<pf::ui::Editor>(
        argc, argv, model,
        {.name = "pf-ui-snapshot",
         .note = [&model](bool on) { model.play(on); },
         // Pole Field's own key: whether an Imprint corner holds an imprint ("imprint.1".."imprint.4").
         .value = [&model](const std::string& key) -> std::optional<float> {
             if (key.size() == 9 && key.starts_with("imprint.")) {
                 const int s = key[8] - '1';
                 if (s >= 0 && s < pf::kNumImprintSlots)
                     return model.imprint().slotEnabled(s) ? 1.0f : 0.0f;
             }
             return std::nullopt;
         }});
}
