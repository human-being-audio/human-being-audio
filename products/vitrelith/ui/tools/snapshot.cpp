// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vt/ui/editor.h"
#include "fake_model.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    vt::ui::FakeModel model;
    return hba::kit::runSnapshotMain<vt::ui::Editor>(
        argc, argv, model, {.name = "vt-ui-snapshot", .note = [&model](bool on) { model.play(on); }});
}
