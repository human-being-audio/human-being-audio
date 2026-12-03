// SPDX-License-Identifier: AGPL-3.0-or-later
// Cutline's part of the kit's shared pieces: the top bar's mark and meter, the macro bar's line, and the library.
#include "panels.h"

#include <visage/widgets.h>

#include <hba/kit/library.h>
#include <hba/kit/macros.h>
#include <hba/ui/preset_menu.h>
#include <hba/ui/top_bar.h>

#include <array>
#include <cctype>
#include <utility>
#include <cmath>
#include <cstdio>

namespace cl::ui {

std::string laneName(const Context& ctx, int lane) {
    const std::string_view caps = kitLaneName(ctx.noteMap(), lane);
    // The kit maps name lanes in capitals for the old panel; the grid reads them in sentence case, in full.
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 12> kWords{{{"CL HAT", "Closed hat"},
                                                                                           {"OP HAT", "Open hat"},
                                                                                           {"HH TIP", "Hat tip"},
                                                                                           {"HH OPEN", "Hat open"},
                                                                                           {"HH CLSD", "Hat closed"},
                                                                                           {"FL TOM", "Floor tom"},
                                                                                           {"SN ALT", "Snare alt"},
                                                                                           {"X-STICK", "Cross-stick"},
                                                                                           {"GHOST2", "Ghost 2"},
                                                                                           {"MAIN K", "Main (kick)"},
                                                                                           {"MAIN S", "Main (snare)"},
                                                                                           {"RIM 2", "Rim 2"}}};
    for (const auto& [from, to] : kWords)
        if (caps == from)
            return std::string(to);
    std::string out;
    bool start = true;
    for (const char c : caps) {
        // A one-letter word keeps its capital ("Perc A"); otherwise lower case after the first letter.
        out.push_back(start ? c : static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        start = false;
        if (c == ' ')
            start = true;
    }
    for (std::size_t i = 1; i + 1 < out.size(); ++i)
        if (out[i] == ' ' && (i + 2 == out.size() || out[i + 2] == ' ') &&
            std::isalpha(static_cast<unsigned char>(out[i + 1])))
            out[i + 1] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[i + 1])));
    // Sentence case: only the first word keeps its capital, unless the word is one letter or a digit follows.
    for (std::size_t i = 1; i + 1 < out.size(); ++i)
        if (out[i] == ' ' && i + 2 < out.size() && out[i + 2] != ' ' &&
            std::isalpha(static_cast<unsigned char>(out[i + 2])))
            out[i + 1] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[i + 1])));
    return out;
}

namespace {

// Where the transport is, the way the host's bar ruler counts: "Bar 5.3".
std::string positionText(const Context& ctx) {
    const auto& v = ctx.model.visuals();
    if (!v.playing)
        return "Stopped";
    char out[48];
    const double quarters = std::max(0.0, v.ppq);
    const auto bar = static_cast<long long>(std::floor(quarters / 4.0));
    const int beat = std::clamp(static_cast<int>(quarters - static_cast<double>(bar) * 4.0), 0, 3) + 1;
    std::snprintf(out, sizeof out, "Bar %lld.%d", bar + 1, beat);
    return out;
}

} // namespace

std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context) {
    hba::kit::MacroBarStatus status;
    status.key = [&context] {
        const auto& v = context.model.visuals();
        return static_cast<float>(std::floor(std::max(0.0, v.ppq))) * 3.0f + static_cast<float>(v.activeScene) * 11.0f +
               static_cast<float>(v.pendingScene + 1) * 13.0f + (v.playing ? 0.5f : 0.0f) +
               (v.position.fillLive ? 0.25f : 0.0f);
    };
    // Where the music is: the bar, the scene playing (and the one it is heading to), whether this bar fills.
    status.text = [&context] {
        const auto& v = context.model.visuals();
        std::string line = positionText(context) + "     Scene " +
                           std::string(choices::scene[static_cast<std::size_t>(std::clamp(v.activeScene, 0, 3))]);
        if (v.pendingScene >= 0)
            line += " → " + std::string(choices::scene[static_cast<std::size_t>(std::clamp(v.pendingScene, 0, 3))]);
        if (v.playing && v.position.fillLive)
            line += "     Fill";
        return line;
    };
    return hba::kit::makeMacroBar(context, std::move(status));
}

std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context) {
    hba::kit::LibraryPrints prints;
    prints.prepare = [&context](int index, std::uint64_t& key, std::function<hba::kit::Print()>& job) {
        return context.model.presetPrint(index, key, job);
    };
    // Cutline's light, deepest at the bar's start and brightest at its end.
    prints.colour = [](float t) { return hba::kit::oklchArgb(kHue - 12.0f + 24.0f * t, 0.55f + 0.3f * t, 0.15f); };
    return hba::kit::makeLibrary(context, std::move(prints));
}

hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout) {
    hba::kit::TopBarConfig config;
    config.wordmark = "cutline";
    config.showAbout = std::move(showAbout);
    config.toggleLibrary = [&context] { context.toggleLibrary(); };
    config.libraryOpen = [&context] { return context.focus == Focus::library; };
    config.presetMenu = [&context](visage::Frame& anchor) { hba::ui::showStudioPresetMenu(context.model, &anchor); };
    // The audition kit's output: what this editor sounds, when Audition is on.
    config.meter = [&context] {
        const auto& v = context.model.visuals();
        const auto db = [](float peak) { return peak > 1.0e-6f ? 20.0f * std::log10(peak) : -100.0f; };
        return hba::kit::TopBarConfig::Meter{db(v.peakLeft), db(v.peakRight), 0.0f};
    };
    // The mark, as brand/build.py draws it: a bar of the grid, four steps by four lanes, the rising diagonal lit.
    config.drawMark = [&context](visage::Canvas& canvas, float cx, float cy, float scale) {
        const float k = 20.0f * scale / 334.0f; // the mark's 334-unit square, 20 design px across
        const float pitch = (334.0f - 72.0f) / 3.0f * k;
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                const bool lit = col == 3 - row;
                const float r = (lit ? 36.0f : 24.0f) * k;
                const float x = cx + (static_cast<float>(col) - 1.5f) * pitch;
                const float y = cy + (static_cast<float>(row) - 1.5f) * pitch;
                canvas.setColor(lit ? context.theme.ink : context.theme.inkA(0.55f));
                canvas.circle(x - r, y - r, 2.0f * r);
            }
        }
    };
    return config;
}

} // namespace cl::ui
