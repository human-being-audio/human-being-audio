// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Renders or drives the editor without a window, with the real engine playing inside the model. The script language
// is the kit's (hba/kit/script.h); "note on" starts the transport from bar 1 and "note off" stops it. A shot takes
// options of its own:
//   cl-ui-snapshot <out.png> [preset.json|-] [focus] [tab] [--play FRAMES] [--fill] [--chord 48,55,58,62]
//                  [--display-scale S]
#include "fake_model.h"
#include "cl/ui/editor.h"

#include <hba/kit/snapshot_main.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

namespace {

int shot(cl::ui::FakeModel& model, int argc, char** argv, float displayScale) {
    const std::string first = argv[1];
    int frames = 0;
    bool fill = false;
    std::vector<int> chord;
    std::vector<std::string> rest;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--play" && i + 1 < argc)
            frames = std::atoi(argv[++i]);
        else if (a == "--fill")
            fill = true;
        else if (a == "--chord" && i + 1 < argc) {
            std::string list = argv[++i];
            for (std::size_t at = 0; at < list.size();) {
                const auto comma = std::min(list.find(',', at), list.size());
                chord.push_back(std::atoi(list.substr(at, comma - at).c_str()));
                at = comma + 1;
            }
        } else
            rest.push_back(a);
    }
    if (!rest.empty() && rest[0] != "-" && !model.loadFile(rest[0])) {
        std::fprintf(stderr, "could not load %s\n", rest[0].c_str());
        return 2;
    }
    cl::ui::Editor editor(model);
    if (rest.size() > 1)
        editor.setFocus(std::atoi(rest[1].c_str()), rest.size() > 2 ? std::atoi(rest[2].c_str()) : 0);
    editor.setFillView(fill);
    model.holdNotes(chord);
    auto& shell = editor.shell();
    shell.setDisplayScale(displayScale);
    shell.openOffscreen(cl::ui::kDefaultWidth, cl::ui::kDefaultHeight);
    shell.advance(20);
    if (frames > 0) {
        model.note(true);
        shell.advance(frames);
    }
    shell.capture(first);
    std::printf("%s\n", first.c_str());
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    cl::ui::FakeModel model;
    return hba::kit::runSnapshotMain<cl::ui::Editor>(
        argc, argv, model,
        {.name = "cl-ui-snapshot",
         .note =
             [&model](bool on) {
                 // The MIDI Slicer plays only what is held.
                 if (on && model.get(cl::ParamId::engineMode) > 0.5f)
                     model.holdNotes({48, 55, 58, 62});
                 model.note(on);
             },
         .value = [&model](const std::string& key) -> std::optional<float> {
             // The grid's own state: "step.LANE.STEP" (the edited scene's stored velocity), "bars", "undo".
             if (key == "undo")
                 return static_cast<float>(model.undoSteps());
             const auto& pattern =
                 model.groove().bank.scenes[static_cast<std::size_t>(std::lround(model.get(cl::ParamId::scene)))];
             // The stage's corner: "export.midi" and "export.wav", an ExportState (0 idle, 1 ready, 3 nothing).
             if (key == "export.midi" || key == "export.wav")
                 return static_cast<float>(
                     model.exportState(key == "export.wav" ? cl::ui::ExportKind::wav : cl::ui::ExportKind::midi));
             if (key == "bars")
                 return static_cast<float>(cl::patternBars(pattern));
             // The MIDI Slicer's gate: "gate.STEP" (its velocity) and "gateNudge.STEP" (1/96 beats).
             for (const char* field : {"gate.", "gateNudge."}) {
                 const std::string prefix = field;
                 if (key.rfind(prefix, 0) != 0)
                     continue;
                 const int step = std::atoi(key.substr(prefix.size()).c_str());
                 if (step < 0 || step >= cl::kMaxSlicerSteps)
                     return std::nullopt;
                 const auto& s = model.groove().bank.slicerSteps[static_cast<std::size_t>(step)];
                 return static_cast<float>(prefix == "gate." ? s.velocity : s.nudge);
             }
             // A lane's own settings in the edited scene: "pocket.LANE" (ms), "loop.LANE" (steps), "note.LANE" (its own
             // MIDI note, 0 for the kit map's).
             for (const char* field : {"pocket.", "loop.", "note."}) {
                 const std::string prefix = field;
                 if (key.rfind(prefix, 0) != 0)
                     continue;
                 const int lane = std::atoi(key.substr(prefix.size()).c_str());
                 if (lane < 0 || lane >= cl::kDrumLaneCount)
                     return std::nullopt;
                 const auto& l = pattern.lanes[static_cast<std::size_t>(lane)];
                 if (prefix == "pocket.")
                     return static_cast<float>(l.offsetMs);
                 if (prefix == "loop.")
                     return static_cast<float>(cl::laneLoopSteps(pattern, lane));
                 return static_cast<float>(l.midiNote);
             }
             if (key.rfind("step.", 0) == 0) {
                 const auto dot = key.find('.', 5);
                 if (dot == std::string::npos)
                     return std::nullopt;
                 const int lane = std::atoi(key.substr(5, dot - 5).c_str());
                 const int step = std::atoi(key.substr(dot + 1).c_str());
                 if (lane < 0 || lane >= cl::kDrumLaneCount || step < 0 || step >= cl::kMaxPatternSteps)
                     return std::nullopt;
                 return static_cast<float>(
                     pattern.lanes[static_cast<std::size_t>(lane)].steps[static_cast<std::size_t>(step)].velocity);
             }
             return std::nullopt;
         },
         .shot = [&model](int argc, char** argv,
                          float displayScale) { return shot(model, argc, argv, displayScale); }});
}
