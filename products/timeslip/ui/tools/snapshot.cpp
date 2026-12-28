// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "tl/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    tl::ui::FakeModel model;
    return hba::kit::runSnapshotMain<tl::ui::Editor>(
        argc, argv, model,
        {.name = "tl-ui-snapshot",
         .note = [&model](bool on) { model.play(on); },
         .value = [&model](const std::string& key) -> std::optional<float> {
             if (key != "pad.time" && key != "pad.gate")
                 return {};
             const auto slot = model.slotData(static_cast<int>(model.get(tl::ParamId::slot)));
             const bool gate = key == "pad.gate";
             for (int i = 0; i < tl::kShapeCount; ++i)
                 if (tl::bankShape(gate, i) == (gate ? slot.gateCurve : slot.timeCurve))
                     return static_cast<float>(i);
             return -1.0f;
         }});
}
