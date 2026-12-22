// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cr/ui/editor.h"
#include "fake_model.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    cr::ui::FakeModel model;
    return hba::kit::runSnapshotMain<cr::ui::Editor>(
        argc, argv, model,
        {.name = "cr-ui-snapshot", .note = [&model](bool on) { model.play(on); }, .playFrames = 140});
}
