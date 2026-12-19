// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Renders or drives the editor without a window, with the real engine playing. The script language is the kit's
// (hba/kit/script.h); its `note on` plays the test material through Diptych with a note (F2) held, `note off`
// stops it.
#include "fake_model.h"
#include "dp/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    dp::ui::FakeModel model;
    return hba::kit::runSnapshotMain<dp::ui::Editor>(
        argc, argv, model, {.name = "dp-ui-snapshot", .note = [&model](bool on) { model.play(on); }});
}
