// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cn/ui/editor.h"
#include "fake_model.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    cn::ui::FakeModel model;
    return hba::kit::runSnapshotMain<cn::ui::Editor>(
        argc, argv, model, {.name = "cn-ui-snapshot", .note = [&model](bool on) { model.note(on); }});
}
