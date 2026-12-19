// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ct/ui/editor.h"
#include "fake_model.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    ct::ui::FakeModel model;
    return hba::kit::runSnapshotMain<ct::ui::Editor>(
        argc, argv, model, {.name = "ct-ui-snapshot", .note = [&model](bool on) { model.play(on); }});
}
