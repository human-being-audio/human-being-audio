// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ln/ui/editor.h"
#include "fake_model.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    ln::ui::FakeModel model;
    return hba::kit::runSnapshotMain<ln::ui::Editor>(
        argc, argv, model, {.name = "ln-ui-snapshot", .note = [&model](bool on) { model.note(on); }});
}
