// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The off-screen harness (hba/kit/snapshot_main.h), with the real engine playing: `note on` holds a note.
#include "ap/ui/editor.h"
#include "fake_model.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    ap::ui::FakeModel model;
    return hba::kit::runSnapshotMain<ap::ui::Editor>(
        argc, argv, model, {.name = "ap-ui-snapshot", .note = [&model](bool on) { model.play(on); }});
}
