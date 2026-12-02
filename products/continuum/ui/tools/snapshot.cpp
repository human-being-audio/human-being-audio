// SPDX-License-Identifier: AGPL-3.0-or-later
// cn-ui-snapshot <out.png> [preset.json] [focus] [tab] [width height]
// cn-ui-snapshot --script FILE [--no-shots] [preset.json]
#include "cn/ui/editor.h"
#include "cn/ui/fake_model.h"

#include <hba/kit/script.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: cn-ui-snapshot <out.png> [preset.json] [focus] [tab] [width height]\n"
                             "       cn-ui-snapshot --script FILE [--no-shots] [preset.json]\n");
        return 2;
    }
    cn::ui::FakeModel model;
    const std::string first = argv[1];
    if (first == "--script" && argc > 2) {
        int at = 3;
        const bool saveShots = !(argc > at && std::string(argv[at]) == "--no-shots");
        if (!saveShots)
            ++at;
        if (argc > at) {
            if (!model.loadFile(argv[at])) {
                std::fprintf(stderr, "cn-ui-snapshot: failed to load preset '%s'\n", argv[at]);
                return 2;
            }
            model.loadBank(argv[at]);
        }
        std::ifstream in(argv[2]);
        if (!in) {
            std::fprintf(stderr, "cn-ui-snapshot: failed to open script '%s'\n", argv[2]);
            return 2;
        }
        cn::ui::Editor editor(model);
        auto& shell = editor.shell();
        shell.openOffscreen(cn::ui::kDefaultWidth, cn::ui::kDefaultHeight);
        shell.advance(30);
        hba::kit::ScriptHooks hooks;
        hooks.focus = [&editor](int page, int tab) { editor.setFocus(page, tab); };
        hooks.note = [&model](bool on) { model.note(on); };
        hooks.setParam = [&model](int id, float v) { model.setParamLive(static_cast<cn::ParamId>(id), v); };
        hooks.openGestures = [&model] { return model.openGestures(); };
        hooks.saveShots = saveShots;
        return hba::kit::runScript(in, shell, model, hooks);
    }
    if (argc > 2 && std::string(argv[2]) != "-") {
        if (!model.loadFile(argv[2])) {
            std::fprintf(stderr, "cn-ui-snapshot: failed to load preset '%s'\n", argv[2]);
            return 2;
        }
        model.loadBank(argv[2]);
    }
    cn::ui::Editor editor(model);
    if (argc > 3)
        editor.setFocus(std::atoi(argv[3]), argc > 4 ? std::atoi(argv[4]) : 0);
    const int width = std::max(128, argc > 6 ? std::atoi(argv[5]) : cn::ui::kDefaultWidth);
    const int height = std::max(128, argc > 6 ? std::atoi(argv[6]) : cn::ui::kDefaultHeight);
    editor.renderToPng(first, width, height);
    std::printf("%s %dx%d\n", first.c_str(), width, height);
    return 0;
}
