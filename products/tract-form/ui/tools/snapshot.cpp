// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "tf/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    tf::ui::FakeModel model;
    return hba::kit::runSnapshotMain<tf::ui::Editor>(
        argc, argv, model,
        {.name = "tf-ui-snapshot",
         .note = [&model](bool on) { model.play(on); },
         .value = [&model](const std::string& key) -> std::optional<float> {
             if (key == "jaw.first")
                 return model.sequence()[0].points[0].y;
             if (key == "jaw.last")
                 return hba::dsp::evaluateOneShot(model.sequence()[0], 1.);
             if (key == "jaw.mid")
                 return hba::dsp::evaluateOneShot(model.sequence()[0], .5);
             if (key == "export.note")
                 return static_cast<float>(model.audition.note);
             if (key == "export.chord")
                 return static_cast<float>(model.audition.chord);
             if (key == "export.bars")
                 return static_cast<float>(model.audition.bars);
             if (key != "audition.low" && key != "audition.high")
                 return std::nullopt;
             int note = -1;
             for (const auto& voice : model.visuals().voices) {
                 if (!voice.active || voice.ampEnv < .01f)
                     continue;
                 if (note < 0 || (key == "audition.low" ? voice.midiNote < note : voice.midiNote > note))
                     note = voice.midiNote;
             }
             return static_cast<float>(note);
         }});
}
