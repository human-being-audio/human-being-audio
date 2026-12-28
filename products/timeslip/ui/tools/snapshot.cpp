// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "tl/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    tl::ui::FakeModel model;
    return hba::kit::runSnapshotMain<tl::ui::Editor>(
        argc, argv, model, {.name = "tl-ui-snapshot", .note = [&model](bool on) { model.play(on); }});
}
