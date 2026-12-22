// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Renders or drives the editor without a window, with the real engine playing. The script language is the
// kit's (hba/kit/script.h); its `note on` strikes the kick (the active slot, full velocity).
#include "fake_model.h"
#include "dt/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    dt::ui::FakeModel model;
    return hba::kit::runSnapshotMain<dt::ui::Editor>(argc, argv, model,
                                                     {.name = "dt-ui-snapshot", .note = [&model](bool on) {
                                                          if (on)
                                                              model.strike();
                                                      }});
}
