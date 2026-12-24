// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "sk/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    sk::ui::FakeModel model;
    return hba::kit::runSnapshotMain<sk::ui::Editor>(
        argc, argv, model, {.name = "sk-ui-snapshot", .note = [&model](bool on) { model.play(on); }});
}
