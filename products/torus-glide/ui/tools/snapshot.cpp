// SPDX-License-Identifier: AGPL-3.0-or-later
// tg-ui-snapshot <out.png> [preset.json] [focus] [tab] [width height]
// tg-ui-snapshot --script FILE [--no-shots] [preset.json]
// Renders or drives the editor without a window, with the real engine playing. The script language is the
// kit's (hba/kit/script.h); its `note on` holds a note (F2).
#include "fake_model.h"
#include "tg/ui/editor.h"

#include <hba/kit/script.h>
#include <hba/kit/shell.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <string>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: tg-ui-snapshot <out.png> [preset.json] [focus] [tab] [width height]\n"
                             "       tg-ui-snapshot --script FILE [--no-shots] [preset.json]\n");
        return 2;
    }
    tg::ui::FakeModel model;
    const std::string first = argv[1];
    if (first == "--script" && argc > 2) {
        int at = 3;
        const bool saveShots = !(argc > at && std::string(argv[at]) == "--no-shots");
        if (!saveShots)
            ++at;
        if (argc > at) {
            if (!model.loadFile(argv[at])) {
                std::fprintf(stderr, "tg-ui-snapshot: failed to load preset '%s'\n", argv[at]);
                return 2;
            }
            model.loadBank(argv[at]);
        }
        std::ifstream in(argv[2]);
        if (!in) {
            std::fprintf(stderr, "tg-ui-snapshot: failed to open script '%s'\n", argv[2]);
            return 2;
        }
        tg::ui::Editor editor(model);
        auto& shell = editor.shell();
        shell.openOffscreen(tg::ui::kDefaultWidth, tg::ui::kDefaultHeight);
        shell.advance(30);
        hba::kit::ScriptHooks hooks;
        hooks.focus = [&editor](int page, int tab) { editor.setFocus(page, tab); };
        hooks.note = [&model](bool on) { model.note(on); };
        hooks.setParam = [&model](int id, float v) { model.setParamLive(static_cast<tg::ParamId>(id), v); };
        hooks.openGestures = [&model] { return model.openGestures(); };
        // Torus Glide's own keys: a chord's note ("scene.B.3": scene B, voice 3, in semitones above the root),
        // whether the chords are the pack's ("scene.custom"), the WAV's state ("resample": 0 idle .. 2 ready) and
        // whether the engine sounds ("sounding"), and a parameter where the next note starts it, through its routes
        // ("rest.filterHz": where its handle sits and what a drag put under the pointer).
        hooks.value = [&model](const std::string& key) -> std::optional<float> {
            if (key.rfind("rest.", 0) == 0) {
                const std::string_view name = std::string_view(key).substr(5);
                for (int id = 0; id < model.paramCount(); ++id)
                    if (model.param(id).key == name)
                        return model.restParams()[static_cast<tg::ParamId>(id)];
                return std::nullopt;
            }
            if (key == "scene.custom")
                return model.sceneMatrix().isCustom ? 1.0f : 0.0f;
            if (key == "resample")
                return static_cast<float>(model.resampleState());
            if (key == "sounding")
                return model.sounding() ? 1.0f : 0.0f;
            if (key.size() == 9 && key.rfind("scene.", 0) == 0 && key[7] == '.') {
                const int s = key[6] - 'A', v = key[8] - '1';
                if (s >= 0 && s < tg::kSceneCount && v >= 0 && v < tg::kVoiceCount)
                    return model.sceneMatrix().offsets[static_cast<std::size_t>(s)][static_cast<std::size_t>(v)];
            }
            return std::nullopt;
        };
        hooks.saveShots = saveShots;
        return hba::kit::runScript(in, shell, model, hooks);
    }
    if (argc > 2 && std::string(argv[2]) != "-") {
        if (!model.loadFile(argv[2])) {
            std::fprintf(stderr, "tg-ui-snapshot: failed to load preset '%s'\n", argv[2]);
            return 2;
        }
        model.loadBank(argv[2]);
    }
    tg::ui::Editor editor(model);
    if (argc > 3)
        editor.setFocus(std::atoi(argv[3]), argc > 4 ? std::atoi(argv[4]) : 0);
    const int width = argc > 6 ? std::atoi(argv[5]) : tg::ui::kDefaultWidth;
    const int height = argc > 6 ? std::atoi(argv[6]) : tg::ui::kDefaultHeight;
    editor.renderToPng(first, width, height);
    std::printf("%s %dx%d\n", first.c_str(), width, height);
    return 0;
}
