// SPDX-License-Identifier: GPL-3.0-or-later
// The off-screen harness's command line, one for every product's <ns>-ui-snapshot:
//   <ns>-ui-snapshot --script FILE [--no-shots] [preset.json] [--display-scale S]
//   <ns>-ui-snapshot <out.png> [preset.json|-] [focus] [tab] [width height] [--play] [--display-scale S]
// A script drives the editor at its design size, in the language of script.h, and its exit code is the script's: a
// UI test. A shot draws one page at the design size (or width x height), the springs settled, a note held through it
// with --play. A preset loads with the presets beside it as the library's bank, where the model offers loadBank.
// Either draws at the display's scale S: 1 unless asked, whatever the machine's screen, so a picture or a test is the
// same on every machine; 2 draws as a Retina display does (a 1280x800 editor as 2560x1600), 1.25 and 1.5 as Windows'
// 125 % and 150 %. A test preset asks every ui.script test for one through HBA_DISPLAY_SCALE.
// Exit code 2: no arguments, a preset or script that cannot be read, or a display's scale that is not one.
#pragma once

#include "script.h"
#include "shell.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hba::kit {

inline constexpr const char* kDisplayScaleOption = "--display-scale";
inline constexpr const char* kDisplayScaleVariable = "HBA_DISPLAY_SCALE";
inline constexpr float kMinDisplayScale = 1.0f;
inline constexpr float kMaxDisplayScale = 4.0f;

// The display's scale a harness draws at: --display-scale S, which it takes out of argv (every one, the last saying
// the scale), else HBA_DISPLAY_SCALE, else 1. Nothing, with the reason on stderr, for a scale outside
// kMinDisplayScale..kMaxDisplayScale or not a number.
std::optional<float> takeDisplayScale(int& argc, char** argv, const std::string& tool);

// Every field but the name has an initializer, so a product names only the hooks it has: clang warns of a field a
// designated initializer leaves out otherwise (-Wmissing-designated-field-initializers).
struct SnapshotTool {
    std::string name;                       // the tool's own, for its messages
    std::function<void(bool on)> note = {}; // a script's `note on|off`, and --play
    // The product's own keys for `print` and `expect`, read before the parameters as the routes play them at rest
    // (rest.KEY) and whether the engine sounds (sounding).
    std::function<std::optional<float>(const std::string& key)> value = {};
    // After a preset and its bank load.
    std::function<void(const std::string& preset)> loaded = {};
    // A shot with options of the product's own: given the whole command line in place of the standard shot, less the
    // display's scale, which its shell draws at (Shell::setDisplayScale).
    std::function<int(int argc, char** argv, float displayScale)> shot = {};
    // How long a held note plays before a shot: longer where a meter or a history must fill first.
    int playFrames = 45;
};

namespace detail {
template <class M, class Id> Id paramIdOf(void (M::*)(Id, float));
} // namespace detail

// The model offers loadFile, setParamLive and openGestures; the editor is made from the model and takes setFocus.
template <class EditorT, class ModelT>
int runSnapshotMain(int argc, char** argv, ModelT& model, const SnapshotTool& tool) {
    using ParamId = decltype(detail::paramIdOf(&ModelT::setParamLive));
    const std::optional<float> displayScale = takeDisplayScale(argc, argv, tool.name);
    if (!displayScale)
        return 2;
    // Any other option in the picture's place (--help) would be written as a file of that name.
    const bool script = argc > 1 && std::string_view(argv[1]) == "--script";
    if (argc < (script ? 3 : 2) || (!script && std::string_view(argv[1]).starts_with('-'))) {
        std::fprintf(stderr,
                     "usage: %s <out.png> [preset.json|-] [focus] [tab] [width height] [--play] [--display-scale S]\n"
                     "       %s --script FILE [--no-shots] [preset.json] [--display-scale S]\n",
                     tool.name.c_str(), tool.name.c_str());
        return 2;
    }
    const auto load = [&](const std::string& preset) {
        if (!model.loadFile(preset)) {
            std::fprintf(stderr, "%s: failed to load preset '%s'\n", tool.name.c_str(), preset.c_str());
            return false;
        }
        if constexpr (requires { model.loadBank(preset); })
            model.loadBank(preset);
        if (tool.loaded)
            tool.loaded(preset);
        return true;
    };
    const std::string first = argv[1];
    if (script) {
        int at = 3;
        const bool saveShots = !(argc > at && std::string(argv[at]) == "--no-shots");
        if (!saveShots)
            ++at;
        if (argc > at && !load(argv[at]))
            return 2;
        std::ifstream in(argv[2]);
        if (!in) {
            std::fprintf(stderr, "%s: failed to open script '%s'\n", tool.name.c_str(), argv[2]);
            return 2;
        }
        EditorT editor(model);
        Shell& shell = editor.shell();
        shell.setDisplayScale(*displayScale);
        shell.showAt(1.0f);
        shell.advance(30);
        ScriptHooks hooks;
        hooks.focus = [&editor](int page, int tab) { editor.setFocus(page, tab); };
        hooks.note = tool.note;
        hooks.setParam = [&model](int id, float v) { model.setParamLive(static_cast<ParamId>(id), v); };
        hooks.openGestures = [&model] { return model.openGestures(); };
        hooks.value = [&](const std::string& key) -> std::optional<float> {
            if (tool.value)
                if (const auto v = tool.value(key))
                    return v;
            if constexpr (requires { model.restParams()[ParamId{}]; })
                if (key.starts_with("rest.")) {
                    const std::string_view name = std::string_view(key).substr(5);
                    for (int id = 0; id < model.paramCount(); ++id)
                        if (model.param(id).key == name)
                            return model.restParams()[static_cast<ParamId>(id)];
                    return std::nullopt;
                }
            if constexpr (requires { editor.currentFocus(); })
                if (key == "focus")
                    return static_cast<float>(editor.currentFocus());
            if constexpr (requires { model.sounding(); })
                if (key == "sounding")
                    return model.sounding() ? 1.0f : 0.0f;
            return std::nullopt;
        };
        hooks.saveShots = saveShots;
        return runScript(in, shell, model, hooks, argv[2]);
    }
    if (tool.shot)
        return tool.shot(argc, argv, *displayScale);
    bool play = false;
    std::vector<std::string> args;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--play")
            play = true;
        else
            args.push_back(arg);
    }
    if (!args.empty() && args[0] != "-" && !load(args[0]))
        return 2;
    EditorT editor(model);
    if (args.size() > 1)
        editor.setFocus(std::atoi(args[1].c_str()), args.size() > 2 ? std::atoi(args[2].c_str()) : 0);
    if (play && tool.note)
        tool.note(true);
    Shell& shell = editor.shell();
    shell.setDisplayScale(*displayScale);
    const bool sized = args.size() > 4;
    shell.openOffscreen(sized ? std::max(128, std::atoi(args[3].c_str())) : editor.defaultWidth(),
                        sized ? std::max(128, std::atoi(args[4].c_str())) : editor.defaultHeight());
    shell.advance(play ? tool.playFrames : 45);
    shell.capture(first);
    std::printf("%s\n", first.c_str());
    return 0;
}

} // namespace hba::kit
