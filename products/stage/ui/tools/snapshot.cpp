// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Renders or drives the editor without a window, with the real engine playing. The script language is the kit's
// (hba/kit/script.h); its `note on` rolls the transport over the test material with a note (F2) held, `note off` stops
// it. `role` reads what the track plays, and `connected` whether the Screen hears it.
#include "fake_model.h"
#include "st/ui/editor.h"

#include <hba/kit/snapshot_main.h>

#include <optional>
#include <string>

int main(int argc, char** argv) {
    st::ui::FakeModel model;
    return hba::kit::runSnapshotMain<st::ui::Editor>(
        argc, argv, model,
        {.name = "st-ui-snapshot",
         .note = [&model](bool on) { model.play(on); },
         .value = [&model](const std::string& key) -> std::optional<float> {
             if (key == "role")
                 return static_cast<float>(model.trackRole());
             return std::nullopt;
         }});
}
