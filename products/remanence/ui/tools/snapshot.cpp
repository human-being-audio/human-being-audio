// SPDX-License-Identifier: AGPL-3.0-or-later
// rm-ui-snapshot <out.png> [preset.json] [focus] [tab] [--play]
// rm-ui-snapshot --script FILE [--no-shots] [preset.json]
#include "fake_model.h"
#include "rm/ui/editor.h"

#include <hba/kit/script.h>
#include <hba/kit/shell.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <string>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: rm-ui-snapshot <out.png> [preset.json] [focus] [tab] [--play]\n"
                             "       rm-ui-snapshot --script FILE [--no-shots] [preset.json]\n");
        return 2;
    }
    rm::ui::FakeModel model;
    const std::string first = argv[1];
    if (first == "--script" && argc > 2) {
        int at = 3;
        const bool saveShots = !(argc > at && std::string(argv[at]) == "--no-shots");
        if (!saveShots)
            ++at;
        if (argc > at) {
            if (!model.loadFile(argv[at])) {
                std::fprintf(stderr, "rm-ui-snapshot: failed to load preset '%s'\n", argv[at]);
                return 2;
            }
            model.loadBank(argv[at]);
        }
        std::ifstream in(argv[2]);
        if (!in) {
            std::fprintf(stderr, "rm-ui-snapshot: failed to open script '%s'\n", argv[2]);
            return 2;
        }
        rm::ui::Editor editor(model);
        auto& shell = editor.shell();
        shell.openOffscreen(rm::ui::kDefaultWidth, rm::ui::kDefaultHeight);
        shell.advance(30);
        hba::kit::ScriptHooks hooks;
        hooks.focus = [&editor](int page, int tab) { editor.setFocus(page, tab); };
        hooks.note = [&model](bool on) { model.play(on); };
        hooks.setParam = [&model](int id, float v) { model.setParamLive(static_cast<rm::ParamId>(id), v); };
        hooks.openGestures = [&model] { return model.openGestures(); };
        hooks.value = [&model, &editor](const std::string& key) -> std::optional<float> {
            if (key.rfind("rest.", 0) == 0) {
                const std::string_view name = std::string_view(key).substr(5);
                for (int id = 0; id < model.paramCount(); ++id)
                    if (model.param(id).key == name)
                        return model.restParams()[static_cast<rm::ParamId>(id)];
                return std::nullopt;
            }
            if (key == "sounding")
                return model.sounding() ? 1.0f : 0.0f;
            if (key == "focus")
                return static_cast<float>(editor.currentFocus());
            return std::nullopt;
        };
        hooks.saveShots = saveShots;
        return hba::kit::runScript(in, shell, model, hooks);
    }
    bool play = false;
    int positional = 0;
    std::string preset;
    int focus = -1, tab = 0;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--play") {
            play = true;
            continue;
        }
        if (positional == 0)
            preset = a;
        else if (positional == 1)
            focus = std::atoi(a.c_str());
        else if (positional == 2)
            tab = std::atoi(a.c_str());
        ++positional;
    }
    if (!preset.empty() && preset != "-") {
        if (!model.loadFile(preset)) {
            std::fprintf(stderr, "rm-ui-snapshot: failed to load preset '%s'\n", preset.c_str());
            return 2;
        }
        model.loadBank(preset);
    }
    rm::ui::Editor editor(model);
    if (focus >= 0)
        editor.setFocus(focus, tab);
    auto& shell = editor.shell();
    shell.openOffscreen(rm::ui::kDefaultWidth, rm::ui::kDefaultHeight);
    model.play(play);
    shell.advance(play ? 45 : 30);
    shell.capture(first);
    std::printf("%s\n", first.c_str());
    return 0;
}
