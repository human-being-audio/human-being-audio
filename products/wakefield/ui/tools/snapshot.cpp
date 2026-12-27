// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "wk/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    wk::ui::FakeModel model;
    return hba::kit::runSnapshotMain<wk::ui::Editor>(
        argc, argv, model, {.name = "wk-ui-snapshot", .note = [&model](bool on) { model.play(on); }});
}
