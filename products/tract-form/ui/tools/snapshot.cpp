// tf-ui-snapshot <out.png> [preset.json] [focus] [tab] [width height]
// Renders or drives the editor without a window. The script language is the kit's (hba/kit/script.h).
#include "fake_model.h"
#include "tf/ui/editor.h"

#include <hba/kit/snapshot_main.h>

int main(int argc, char** argv) {
    tf::ui::FakeModel model;
    return hba::kit::runSnapshotMain<tf::ui::Editor>(
        argc, argv, model, {.name = "tf-ui-snapshot", .note = [&model](bool on) { model.note(on); }});
}
