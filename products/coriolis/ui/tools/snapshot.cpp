// SPDX-License-Identifier: AGPL-3.0-or-later
// The off-screen harness (hba/kit/snapshot_main.h), with the real engine playing: `note on` holds a note.
#include "co/ui/editor.h"
#include "fake_model.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    co::ui::FakeModel model;
    return hba::kit::runSnapshotMain<co::ui::Editor>(
        argc, argv, model, {.name = "co-ui-snapshot", .note = [&model](bool on) { model.play(on); }});
}
