// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "ss/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    ss::ui::FakeModel model;
    return hba::kit::runSnapshotMain<ss::ui::Editor>(
        argc, argv, model, {.name = "ss-ui-snapshot", .note = [&model](bool on) { model.play(on); }});
}
