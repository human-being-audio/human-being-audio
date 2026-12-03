// SPDX-License-Identifier: AGPL-3.0-or-later
// cl-ui-snapshot <out.png> [preset.json|-] [focus] [tab] [--play FRAMES] [--fill] [--chord 48,55,58,62]
// cl-ui-snapshot --script FILE [--no-shots] [preset.json]
// Renders or drives the editor without a window, with the real engine playing inside the model. The script language
// is the kit's (hba/kit/script.h); "note on" starts the transport from bar 1 and "note off" stops it.
#include "cl/ui/editor.h"
#include "cl/ui/fake_model.h"

#include <hba/kit/script.h>
#include <hba/kit/shell.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: cl-ui-snapshot <out.png> [preset.json|-] [focus] [tab] [--play FRAMES] [--fill] "
                             "[--chord 48,55,58,62]\n"
                             "       cl-ui-snapshot --script FILE [--no-shots] [preset.json]\n");
        return 2;
    }
    cl::ui::FakeModel model;
    const std::string first = argv[1];
    if (first == "--script" && argc > 2) {
        int at = 3;
        const bool saveShots = !(argc > at && std::string(argv[at]) == "--no-shots");
        if (!saveShots)
            ++at;
        if (argc > at && !model.loadFile(argv[at])) {
            std::fprintf(stderr, "could not load %s\n", argv[at]);
            return 2;
        }
        std::ifstream in(argv[2]);
        if (!in) {
            std::fprintf(stderr, "could not open script %s\n", argv[2]);
            return 2;
        }
        cl::ui::Editor editor(model);
        auto& shell = editor.shell();
        shell.openOffscreen(cl::ui::kDefaultWidth, cl::ui::kDefaultHeight);
        shell.advance(30);
        hba::kit::ScriptHooks hooks;
        hooks.focus = [&editor](int page, int tab) { editor.setFocus(page, tab); };
        hooks.note = [&model](bool on) { model.note(on); };
        hooks.setParam = [&model](int id, float v) { model.setParamLive(static_cast<cl::ParamId>(id), v); };
        hooks.openGestures = [&model] { return model.openGestures(); };
        hooks.value = [&model](const std::string& key) -> std::optional<float> {
            // The grid's own state: "step.LANE.STEP" (the edited scene's stored velocity), "bars", "undo".
            if (key == "undo")
                return static_cast<float>(model.undoSteps());
            const auto& pattern =
                model.groove().bank.scenes[static_cast<std::size_t>(std::lround(model.get(cl::ParamId::scene)))];
            if (key == "bars")
                return static_cast<float>(cl::patternBars(pattern));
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
        };
        hooks.saveShots = saveShots;
        return hba::kit::runScript(in, shell, model, hooks);
    }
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
