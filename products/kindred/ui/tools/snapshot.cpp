// SPDX-License-Identifier: AGPL-3.0-or-later
// Renders or drives the editor without a window, over a synthetic library of six hundred sounds. The script language
// is the kit's (hba/kit/script.h); its `note on` plays the pattern, `note off` stops it. `expect` also reads the
// model's own keys (FakeModel::value): pad.N.sound, pad.N.locked, pinned, listening, results, zoom, pattern.V.P.S ...
#include "fake_model.h"
#include "kd/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    kd::ui::FakeModel model;
    return hba::kit::runSnapshotMain<kd::ui::Editor>(
        argc, argv, model,
        {.name = "kd-kit-ui-snapshot",
         .note = [&model](bool on) { model.play(on); },
         .value = [&model](const std::string& key) { return model.value(key); }});
}
