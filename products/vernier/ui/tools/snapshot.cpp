// SPDX-License-Identifier: AGPL-3.0-or-later
// vn-ui-snapshot <out.png> [preset.json] [focus] [tab] [--play]
// vn-ui-snapshot --script FILE [--no-shots] [preset.json]
#include "fake_model.h"
#include "vn/ui/editor.h"

#include <hba/kit/script.h>
#include <hba/kit/shell.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <string>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: vn-ui-snapshot <out.png> [preset.json] [focus] [tab] [--play]\n"
                             "       vn-ui-snapshot --script FILE [--no-shots] [preset.json]\n");
        return 2;
    }
    vn::ui::FakeModel model;
    const std::string first = argv[1];
    if (first == "--script" && argc > 2) {
        int at = 3;
        const bool saveShots = !(argc > at && std::string(argv[at]) == "--no-shots");
        if (!saveShots)
            ++at;
        if (argc > at) {
            if (!model.loadFile(argv[at])) {
                std::fprintf(stderr, "vn-ui-snapshot: failed to load preset '%s'\n", argv[at]);
                return 2;
            }
            model.loadBank(argv[at]);
        }
        std::ifstream in(argv[2]);
        if (!in) {
            std::fprintf(stderr, "vn-ui-snapshot: failed to open script '%s'\n", argv[2]);
            return 2;
        }
        vn::ui::Editor editor(model);
        auto& shell = editor.shell();
        shell.openOffscreen(vn::ui::kDefaultWidth, vn::ui::kDefaultHeight);
        shell.advance(30);
        hba::kit::ScriptHooks hooks;
        hooks.focus = [&editor](int page, int tab) { editor.setFocus(page, tab); };
        hooks.note = [&model](bool on) { model.play(on); };
        hooks.setParam = [&model](int id, float v) { model.setParamLive(static_cast<vn::ParamId>(id), v); };
        hooks.openGestures = [&model] { return model.openGestures(); };
        hooks.value = [&model](const std::string& key) -> std::optional<float> {
            if (key == "sounding")
                return model.sounding() ? 1.0f : 0.0f;
            return std::nullopt;
        };
        hooks.saveShots = saveShots;
        return hba::kit::runScript(in, shell, model, hooks);
    }

    bool play = false;
    float scale = 1.0f;
    int positional = 0;
    std::string preset;
    int focus = -1, tab = 0;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--play") {
            play = true;
            continue;
        }
        if (a == "--scale" && i + 1 < argc) {
            scale = std::clamp(std::strtof(argv[++i], nullptr), 0.5f, 2.0f);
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
            std::fprintf(stderr, "vn-ui-snapshot: failed to load preset '%s'\n", preset.c_str());
            return 2;
        }
        model.loadBank(preset);
    }
    vn::ui::Editor editor(model);
    if (focus >= 0)
        editor.setFocus(focus, tab);
    auto& shell = editor.shell();
    const int shotW = std::max(320, static_cast<int>(std::lround(static_cast<float>(vn::ui::kDefaultWidth) * scale)));
    const int shotH = std::max(200, static_cast<int>(std::lround(static_cast<float>(vn::ui::kDefaultHeight) * scale)));
    shell.openOffscreen(shotW, shotH);
    model.play(play);
    shell.advance(play ? 45 : 30);
    shell.capture(first);
    std::printf("%s\n", first.c_str());
    return 0;
}
