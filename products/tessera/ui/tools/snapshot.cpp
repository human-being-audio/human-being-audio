// SPDX-License-Identifier: AGPL-3.0-or-later
#include "fake_model.h"
#include "ts/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    ts::ui::FakeModel model;
    return hba::kit::runSnapshotMain<ts::ui::Editor>(
        argc, argv, model, {.name = "ts-ui-snapshot", .note = [&model](bool on) { model.play(on); }});
}
