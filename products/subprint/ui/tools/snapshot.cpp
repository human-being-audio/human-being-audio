// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ln/ui/editor.h"
#include "fake_model.h"

#include <hba/kit/snapshot_main.h>

#include <optional>
#include <string>

int main(int argc, char** argv) {
    ln::ui::FakeModel model;
    return hba::kit::runSnapshotMain<ln::ui::Editor>(
        argc, argv, model,
        {.name = "ln-ui-snapshot",
         .note = [&model](bool on) { model.note(on); },
         .value = [&model](const std::string& key) -> std::optional<float> {
             if (key == "prints")
                 return static_cast<float>(model.prints().size());
             if (key == "prints.open")
                 return static_cast<float>(model.openPrint());
             if (key == "prints.solo")
                 return model.printSolo() ? 1.0f : 0.0f;
             if (key == "bounces")
                 return static_cast<float>(model.bounces());
             if (key == "wav.drags")
                 return static_cast<float>(model.wavDrags());
             return std::nullopt;
         }});
}
