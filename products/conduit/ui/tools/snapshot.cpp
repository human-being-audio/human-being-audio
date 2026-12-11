// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cd/ui/editor.h"
#include "cd/ui/fake_model.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    cd::ui::FakeModel model;
    return hba::kit::runSnapshotMain<cd::ui::Editor>(
        argc, argv, model, {.name = "cd-ui-snapshot", .note = [&model](bool on) { model.note(on); }});
}
