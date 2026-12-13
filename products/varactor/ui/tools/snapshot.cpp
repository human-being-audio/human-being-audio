// SPDX-License-Identifier: AGPL-3.0-or-later
#include "fake_model.h"
#include "vr/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    vr::ui::FakeModel model;
    return hba::kit::runSnapshotMain<vr::ui::Editor>(
        argc, argv, model, {.name = "vr-ui-snapshot", .note = [&model](bool on) { model.play(on); }});
}
