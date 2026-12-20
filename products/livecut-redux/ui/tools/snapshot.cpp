// SPDX-License-Identifier: GPL-3.0-or-later
// Renders or drives the editor without a window, with the real plug-in cutting a break (172 BPM, the transport
// running). The script language is the kit's (hba/kit/script.h); its `note off` stops the host's transport and
// `note on` starts it again. A shot takes options of its own:
//   lc-ui-snapshot <out.png> [preset.json | -] [focus] [tab] [--play FRAMES] [--stopped] [--display-scale S]
#include "harness.h"
#include "lc/ui/editor.h"

#include <hba/kit/snapshot_main.h>

#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>

namespace {

int shot(lc::ui::Harness& model, int argc, char** argv, float displayScale) {
    const std::string first = argv[1];
    int play = 300;
    bool stopped = false;
    int positional = 0;
    std::string presetPath;
    int focus = -1, tab = 0;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--play" && i + 1 < argc)
            play = std::atoi(argv[++i]);
        else if (arg == "--stopped")
            stopped = true;
        else if (positional == 0) {
            presetPath = arg;
            ++positional;
        } else if (positional == 1) {
            focus = std::atoi(argv[i]);
            ++positional;
        } else if (positional == 2) {
            tab = std::atoi(argv[i]);
            ++positional;
        }
    }
    if (!presetPath.empty() && presetPath != "-" && !model.loadFile(presetPath)) {
        std::fprintf(stderr, "lc-ui-snapshot: failed to load preset '%s'\n", presetPath.c_str());
        return 2;
    }
    model.setPlaying(!stopped);
    model.play(play);
    lc::ui::Editor editor(model);
    if (focus >= 0)
        editor.setFocus(focus, tab);
    editor.shell().setDisplayScale(displayScale);
    editor.renderToPng(first, lc::ui::kDefaultWidth, lc::ui::kDefaultHeight);
    std::printf("%s\n", first.c_str());
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    lc::ui::Harness model;
    return hba::kit::runSnapshotMain<lc::ui::Editor>(
        argc, argv, model,
        {.name = "lc-ui-snapshot",
         .note = [&model](bool on) { model.setPlaying(on); },
         // Livecut's own keys: whether it is cutting, the phrase's bars and blocks as the engine reports them, and
         // the procedure of the phrase cutting now.
         .value = [&model](const std::string& key) -> std::optional<float> {
             const auto& v = model.visuals();
             if (key == "cutting")
                 return v.cutting ? 1.0f : 0.0f;
             if (key == "phrase.bars")
                 return static_cast<float>(v.phrase.bars);
             if (key == "phrase.blocks")
                 return static_cast<float>(v.phrase.blockCount);
             if (key == "phrase.procedure")
                 return static_cast<float>(v.phrase.procedure);
             if (key == "pad.active")
                 return static_cast<float>(v.activePad + 1);
             if (key == "pad.take")
                 return v.hasTake ? 1.f : 0.f;
             if (key == "engaged")
                 return v.engaged ? 1.0f : 0.0f;
             if (key == "bars.count")
                 return static_cast<float>(model.barHistory().rolling.size());
             if (key == "bars.pinned")
                 return static_cast<float>(model.barHistory().pinned.size());
             if (key == "audition.active")
                 return model.barHistory().auditionId != 0 ? 1.0f : 0.0f;
             return std::nullopt;
         },
         .shot = [&model](int argc, char** argv,
                          float displayScale) { return shot(model, argc, argv, displayScale); }});
}
