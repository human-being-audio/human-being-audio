// SPDX-License-Identifier: AGPL-3.0-or-later
// pv-ui-snapshot <out.png> [preset.json] [focus] [tab] [width height]
// pv-ui-snapshot --script FILE [--no-shots] [preset.json]
// Renders or drives the editor without a window, with the real engine playing. The script language is the kit's
// (hba/kit/script.h); its `note on` plays the demo loop through the effect, `note off` stops it.
#include "fake_model.h"
#include "pv/ui/editor.h"

#include <hba/kit/script.h>
#include <hba/kit/shell.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <string>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: pv-ui-snapshot <out.png> [preset.json] [focus] [tab] [width height]\n"
                             "       pv-ui-snapshot --script FILE [--no-shots] [preset.json]\n");
        return 2;
    }
    pv::ui::FakeModel model;
    const std::string first = argv[1];
    if (first == "--script" && argc > 2) {
        int at = 3;
        const bool saveShots = !(argc > at && std::string(argv[at]) == "--no-shots");
        if (!saveShots)
            ++at;
        if (argc > at) {
            if (!model.loadFile(argv[at])) {
                std::fprintf(stderr, "pv-ui-snapshot: failed to load preset '%s'\n", argv[at]);
                return 2;
            }
            model.loadBank(argv[at]);
        }
        std::ifstream in(argv[2]);
        if (!in) {
            std::fprintf(stderr, "pv-ui-snapshot: failed to open script '%s'\n", argv[2]);
            return 2;
        }
        pv::ui::Editor editor(model);
        auto& shell = editor.shell();
        shell.openOffscreen(pv::ui::kDefaultWidth, pv::ui::kDefaultHeight);
        shell.advance(30);
        hba::kit::ScriptHooks hooks;
        hooks.focus = [&editor](int page, int tab) { editor.setFocus(page, tab); };
        hooks.note = [&model](bool on) { model.play(on); };
        hooks.setParam = [&model](int id, float v) { model.setParamLive(static_cast<pv::ParamId>(id), v); };
        hooks.openGestures = [&model] { return model.openGestures(); };
        // Prism Vein's own keys: a chord slot's pitch classes ("chord.2.mask", 12 bits) and root ("chord.2.root"),
        // whether it sounds ("sounding"), the engine's chord ("playing.slot"), and a parameter as it plays at rest
        // through its routes ("rest.decay": where its handle sits and what a drag put under the pointer).
        hooks.value = [&model](const std::string& key) -> std::optional<float> {
            if (key.rfind("rest.", 0) == 0) {
                const std::string_view name = std::string_view(key).substr(5);
                for (int id = 0; id < model.paramCount(); ++id)
                    if (model.param(id).key == name)
                        return model.restParams()[static_cast<pv::ParamId>(id)];
                return std::nullopt;
            }
            if (key == "sounding")
                return model.sounding() ? 1.0f : 0.0f;
            if (key == "playing.slot")
                return static_cast<float>(model.visuals().slot + 1);
            if (key.size() >= 12 && key.rfind("chord.", 0) == 0 && key[7] == '.') {
                const int slot = key[6] - '1';
                if (slot < 0 || slot >= pv::kChordSlots)
                    return std::nullopt;
                const auto c = model.chords()[static_cast<std::size_t>(slot)];
                if (key.substr(8) == "mask")
                    return static_cast<float>(c.mask);
                if (key.substr(8) == "root")
                    return static_cast<float>(c.root);
            }
            return std::nullopt;
        };
        hooks.saveShots = saveShots;
        return hba::kit::runScript(in, shell, model, hooks);
    }
    if (argc > 2 && std::string(argv[2]) != "-") {
        if (!model.loadFile(argv[2])) {
            std::fprintf(stderr, "pv-ui-snapshot: failed to load preset '%s'\n", argv[2]);
            return 2;
        }
        model.loadBank(argv[2]);
    }
    model.play(true);
    pv::ui::Editor editor(model);
    if (argc > 3)
        editor.setFocus(std::atoi(argv[3]), argc > 4 ? std::atoi(argv[4]) : 0);
    // A second of the loop, so the prism has history.
    editor.shell().openOffscreen(pv::ui::kDefaultWidth, pv::ui::kDefaultHeight);
    editor.shell().advance(120);
    const int width = argc > 6 ? std::atoi(argv[5]) : pv::ui::kDefaultWidth;
    const int height = argc > 6 ? std::atoi(argv[6]) : pv::ui::kDefaultHeight;
    editor.renderToPng(first, width, height);
    std::printf("%s %dx%d\n", first.c_str(), width, height);
    return 0;
}
