// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "bn/ui/editor.h"
#include "fake_model.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    bn::ui::FakeModel model;
    return hba::kit::runSnapshotMain<bn::ui::Editor>(
        argc, argv, model, {.name = "bn-ui-snapshot", .note = [&model](bool on) { model.note(on); }});
}
