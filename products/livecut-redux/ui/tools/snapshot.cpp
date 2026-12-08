// SPDX-License-Identifier: GPL-3.0-or-later
// lc-ui-snapshot <out.png> [preset.json | -] [focus] [tab] [--play FRAMES] [--stopped]
// lc-ui-snapshot --script FILE [--no-shots] [preset.json]
// Renders or drives the editor without a window, with the real plug-in cutting a break (172 BPM, the transport
// running). The script language is the kit's (hba/kit/script.h); its `note off` stops the host's transport and
// `note on` starts it again.
#include "harness.h"
#include "lc/ui/editor.h"

#include <hba/kit/script.h>
#include <hba/kit/shell.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <string>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: lc-ui-snapshot <out.png> [preset.json | -] [focus] [tab] [--play FRAMES] "
                             "[--stopped]\n       lc-ui-snapshot --script FILE [--no-shots] [preset.json]\n");
        return 2;
    }
    lc::ui::Harness model;
    const std::string first = argv[1];
    if (first == "--script" && argc > 2) {
        int at = 3;
        const bool saveShots = !(argc > at && std::string(argv[at]) == "--no-shots");
        if (!saveShots)
            ++at;
        if (argc > at && !model.loadFile(argv[at])) {
            std::fprintf(stderr, "lc-ui-snapshot: failed to load preset '%s'\n", argv[at]);
            return 2;
        }
        std::ifstream in(argv[2]);
        if (!in) {
            std::fprintf(stderr, "lc-ui-snapshot: failed to open script '%s'\n", argv[2]);
            return 2;
        }
        lc::ui::Editor editor(model);
        auto& shell = editor.shell();
        shell.openOffscreen(lc::ui::kDefaultWidth, lc::ui::kDefaultHeight);
        shell.advance(30);
        hba::kit::ScriptHooks hooks;
        hooks.focus = [&editor](int page, int tab) { editor.setFocus(page, tab); };
        hooks.note = [&model](bool on) { model.setPlaying(on); };
        hooks.setParam = [&model](int id, float v) { model.setParamLive(static_cast<lc::ParamId>(id), v); };
        hooks.openGestures = [&model] { return model.openGestures(); };
        // Livecut's own keys: whether it is cutting, the phrase's bars and blocks as the engine reports them, and
        // the procedure of the phrase cutting now.
        hooks.value = [&model](const std::string& key) -> std::optional<float> {
            const auto& v = model.visuals();
            if (key == "cutting")
                return v.cutting ? 1.0f : 0.0f;
            if (key == "phrase.bars")
                return static_cast<float>(v.phrase.bars);
            if (key == "phrase.blocks")
                return static_cast<float>(v.phrase.blockCount);
            if (key == "phrase.procedure")
                return static_cast<float>(v.phrase.procedure);
            if (key == "engaged")
                return v.engaged ? 1.0f : 0.0f;
            if (key == "bars.count")
                return static_cast<float>(model.barHistory().rolling.size());
            if (key == "bars.pinned")
                return static_cast<float>(model.barHistory().pinned.size());
            if (key == "audition.active")
                return model.barHistory().auditionId != 0 ? 1.0f : 0.0f;
            return std::nullopt;
        };
        hooks.saveShots = saveShots;
        return hba::kit::runScript(in, shell, model, hooks);
    }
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
    editor.renderToPng(first, lc::ui::kDefaultWidth, lc::ui::kDefaultHeight);
    std::printf("%s\n", first.c_str());
    return 0;
}
