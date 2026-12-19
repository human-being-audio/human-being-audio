// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "hl/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    hl::ui::FakeModel model;
    return hba::kit::runSnapshotMain<hl::ui::Editor>(
        argc, argv, model, {.name = "hl-ui-snapshot", .note = [&model](bool on) { model.play(on); }});
}
