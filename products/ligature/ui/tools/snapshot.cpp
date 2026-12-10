// SPDX-License-Identifier: AGPL-3.0-or-later
// Renders or drives the editor without a window, with the real engine playing. The script language is the kit's
// (hba/kit/script.h); its `note on` starts the preview clock from the section in focus, `note off` stops it.
#include "fake_model.h"
#include "lg/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    lg::ui::FakeModel model;
    return hba::kit::runSnapshotMain<lg::ui::Editor>(
        argc, argv, model,
        {.name = "lg-ui-snapshot",
         .note = [&model](bool on) { model.play(on); },
         .value = [&model](const std::string& key) { return model.scriptValue(key); }});
}
