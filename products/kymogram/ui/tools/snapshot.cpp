// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "vn/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    vn::ui::FakeModel model;
    return hba::kit::runSnapshotMain<vn::ui::Editor>(
        argc, argv, model, {.name = "vn-ui-snapshot", .note = [&model](bool on) { model.play(on); }});
}
