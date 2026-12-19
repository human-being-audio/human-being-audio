// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Renders or drives the editor without a window, with the real engine playing. The script language is the
// kit's (hba/kit/script.h); its `note on` holds a note (F2).
#include "fake_model.h"
#include "tg/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    tg::ui::FakeModel model;
    return hba::kit::runSnapshotMain<tg::ui::Editor>(
        argc, argv, model,
        {.name = "tg-ui-snapshot",
         .note = [&model](bool on) { model.note(on); },
         // Torus Glide's own keys: a chord's note ("scene.B.3": scene B, voice 3, in semitones above the
         // root), whether the chords are the pack's ("scene.custom") and the WAV's state ("resample": 0 idle
         // .. 2 ready).
         .value = [&model](const std::string& key) -> std::optional<float> {
             if (key == "scene.custom")
                 return model.sceneMatrix().isCustom ? 1.0f : 0.0f;
             if (key == "resample")
                 return static_cast<float>(model.resampleState());
             if (key.size() == 9 && key.starts_with("scene.") && key[7] == '.') {
                 const int s = key[6] - 'A', v = key[8] - '1';
                 if (s >= 0 && s < tg::kSceneCount && v >= 0 && v < tg::kVoiceCount)
                     return model.sceneMatrix().offsets[static_cast<std::size_t>(s)][static_cast<std::size_t>(v)];
             }
             return std::nullopt;
         }});
}
