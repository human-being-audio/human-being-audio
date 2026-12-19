// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Renders or drives the editor without a window, over a synthetic library of six hundred sounds. The script language
// is the kit's (hba/kit/script.h); its `note on` plays the pattern, `note off` stops it. `expect` also reads the
// model's own keys (FakeModel::value): pad.N.sound, pad.N.locked, pinned, listening, results, zoom, pattern.V.P.S ...
#include "fake_model.h"
#include "kd/ui/editor.h"

#include <hba/kit/snapshot_main.h>

#include <fstream>
#include <string>

namespace {

// A script whose first line is "# from: STATE" starts from that state of the fake model, as its loadFile takes it
// ("library:empty", a first run): run by hand or as a test, it starts the same.
void startFrom(kd::ui::FakeModel& model, int argc, char** argv) {
    if (argc < 3 || std::string(argv[1]) != "--script")
        return;
    std::ifstream in(argv[2]);
    std::string first;
    if (std::getline(in, first) && first.starts_with("# from: "))
        model.loadFile(first.substr(8));
}

} // namespace

int main(int argc, char** argv) {
    kd::ui::FakeModel model;
    startFrom(model, argc, argv);
    return hba::kit::runSnapshotMain<kd::ui::Editor>(
        argc, argv, model,
        {.name = KD_UI_HARNESS,
         .note = [&model](bool on) { model.play(on); },
         .value = [&model](const std::string& key) { return model.value(key); }});
}
