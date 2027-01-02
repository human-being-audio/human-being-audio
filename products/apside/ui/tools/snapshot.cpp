// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "aps/ui/editor.h"
#include "fake_model.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    aps::ui::FakeModel model;
    return hba::kit::runSnapshotMain<aps::ui::Editor>(
        argc, argv, model, {.name = "aps-ui-snapshot", .note = [&model](bool on) { model.play(on); }});
}
