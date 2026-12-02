// SPDX-License-Identifier: AGPL-3.0-or-later
// pf-ui-snapshot <out.png> [preset.json] [focus] [tab] [--play]
// pf-ui-snapshot --script FILE [--no-shots] [preset.json]
// Renders or drives the editor without a window, with the real engine playing. The script language is the kit's
// (hba/kit/script.h); its `note on` plays the test material through Pole Field with a note (F2) held, `note off`
// stops it.
#include "fake_model.h"
#include "pf/ui/editor.h"

#include <hba/kit/script.h>
#include <hba/kit/shell.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <string>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: pf-ui-snapshot <out.png> [preset.json] [focus] [tab] [--play]\n"
                             "       pf-ui-snapshot --script FILE [--no-shots] [preset.json]\n");
        return 2;
    }
    pf::ui::FakeModel model;
    const std::string first = argv[1];
    if (first == "--script" && argc > 2) {
        int at = 3;
        const bool saveShots = !(argc > at && std::string(argv[at]) == "--no-shots");
        if (!saveShots)
            ++at;
        if (argc > at) {
            if (!model.loadFile(argv[at])) {
                std::fprintf(stderr, "pf-ui-snapshot: failed to load preset '%s'\n", argv[at]);
                return 2;
            }
            model.loadBank(argv[at]);
        }
        std::ifstream in(argv[2]);
        if (!in) {
            std::fprintf(stderr, "pf-ui-snapshot: failed to open script '%s'\n", argv[2]);
            return 2;
        }
        pf::ui::Editor editor(model);
        auto& shell = editor.shell();
        shell.openOffscreen(pf::ui::kDefaultWidth, pf::ui::kDefaultHeight);
        shell.advance(30);
        hba::kit::ScriptHooks hooks;
        hooks.focus = [&editor](int page, int tab) { editor.setFocus(page, tab); };
        hooks.note = [&model](bool on) { model.play(on); };
        hooks.setParam = [&model](int id, float v) { model.setParamLive(static_cast<pf::ParamId>(id), v); };
        hooks.openGestures = [&model] { return model.openGestures(); };
        // Pole Field's own keys: a parameter as the routes play it at rest ("rest.morphX": where its handle's ring
        // sits), whether the engine is playing ("sounding"), and whether an Imprint corner holds an imprint
        // ("imprint.1".."imprint.4").
        hooks.value = [&model](const std::string& key) -> std::optional<float> {
            if (key.rfind("rest.", 0) == 0) {
                const std::string_view name = std::string_view(key).substr(5);
                for (int id = 0; id < model.paramCount(); ++id)
                    if (model.param(id).key == name)
                        return model.restParams()[static_cast<pf::ParamId>(id)];
                return std::nullopt;
            }
            if (key == "sounding")
                return model.sounding() ? 1.0f : 0.0f;
            if (key.size() == 9 && key.rfind("imprint.", 0) == 0) {
                const int s = key[8] - '1';
                if (s >= 0 && s < pf::kNumImprintSlots)
                    return model.imprint().slotEnabled(s) ? 1.0f : 0.0f;
            }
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
            std::fprintf(stderr, "pf-ui-snapshot: failed to load preset '%s'\n", preset.c_str());
            return 2;
        }
        model.loadBank(preset);
    }
    pf::ui::Editor editor(model);
    if (focus >= 0)
        editor.setFocus(focus, tab);
    auto& shell = editor.shell();
    shell.openOffscreen(pf::ui::kDefaultWidth, pf::ui::kDefaultHeight);
    model.play(play);
    shell.advance(play ? 45 : 30);
    shell.capture(first);
    std::printf("%s\n", first.c_str());
    return 0;
}
