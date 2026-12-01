// SPDX-License-Identifier: AGPL-3.0-or-later
// ln-ui-snapshot <out.png> [preset.json] [focus] [tab] [width height]
// ln-ui-snapshot --script FILE [--no-shots] [preset.json]
#include "ln/ui/editor.h"
#include "ln/ui/fake_model.h"

#include <hba/kit/script.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: ln-ui-snapshot <out.png> [preset.json] [focus] [tab] [width height]\n"
                             "       ln-ui-snapshot --script FILE [--no-shots] [preset.json]\n");
        return 2;
    }
    ln::ui::FakeModel model;
    const std::string first = argv[1];
    if (first == "--script" && argc > 2) {
        int at = 3;
        const bool saveShots = !(argc > at && std::string(argv[at]) == "--no-shots");
        if (!saveShots)
            ++at;
        if (argc > at) {
            model.loadFile(argv[at]);
            model.loadBank(argv[at]);
        }
        ln::ui::Editor editor(model);
        auto& shell = editor.shell();
        shell.openOffscreen(ln::ui::kDefaultWidth, ln::ui::kDefaultHeight);
        shell.advance(30);
        std::ifstream in(argv[2]);
        hba::kit::ScriptHooks hooks;
        hooks.focus = [&editor](int page, int tab) { editor.setFocus(page, tab); };
        hooks.note = [&model](bool on) { model.note(on); };
        hooks.setParam = [&model](int id, float v) { model.setParamLive(static_cast<ln::ParamId>(id), v); };
        hooks.openGestures = [&model] { return model.openGestures(); };
        hooks.saveShots = saveShots;
        return hba::kit::runScript(in, shell, model, hooks);
    }
    if (argc > 2 && std::string(argv[2]) != "-") {
        model.loadFile(argv[2]);
        model.loadBank(argv[2]);
    }
    ln::ui::Editor editor(model);
    if (argc > 3)
        editor.setFocus(std::atoi(argv[3]), argc > 4 ? std::atoi(argv[4]) : 0);
    const int width = argc > 6 ? std::atoi(argv[5]) : ln::ui::kDefaultWidth;
    const int height = argc > 6 ? std::atoi(argv[6]) : ln::ui::kDefaultHeight;
    editor.renderToPng(first, width, height);
    std::printf("%s %dx%d\n", first.c_str(), width, height);
    return 0;
}
