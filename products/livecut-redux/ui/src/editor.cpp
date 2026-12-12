// SPDX-License-Identifier: GPL-3.0-or-later
#include "lc/ui/editor.h"

#include "panels.h"

#include <hba/kit/deck_editor.h>

#include <algorithm>

namespace lc::ui {

namespace {
constexpr float kW = static_cast<float>(kDefaultWidth);
constexpr hba::kit::DeckLayout kLayout{.width = kW,
                                       .height = static_cast<float>(kDefaultHeight),
                                       .topBar = {0.0f, 0.0f, kW, 56.0f},
                                       .stage = {0.0f, 56.0f, kW, 411.0f},
                                       .deck = {0.0f, 467.0f, kW, 281.0f},
                                       .macroBar = {0.0f, 748.0f, kW, 52.0f}};
} // namespace

// The Motion tab a source opens: its modulator's page, or the matrix for the rest.
int Context::sourcePage(int source) const {
    const int mod = source - static_cast<int>(ModSource::mod1);
    return mod >= 0 && mod < kModCount ? mod : kMatrixTab;
}

struct Editor::Impl final : hba::kit::DeckEditor<Context> {
    Impl(Model& model, std::function<void()> showAbout)
        : DeckEditor(model, kLayout, topBarConfig, std::move(showAbout)) {
        open({makeStage(context), makeDeck(context), makeMacroBar(context)});
    }
};

Editor::Editor(Model& model, std::function<void()> showAbout)
    : EditorBase(kDefaultWidth, kDefaultHeight), impl_(std::make_unique<Impl>(model, std::move(showAbout))) {
    bind(impl_->shell);
}

Editor::~Editor() { detach(); }

void Editor::setFocus(int focus, int tab) {
    auto& c = impl_->context;
    if (focus == static_cast<int>(Focus::library)) {
        c.setFocus(Focus::library);
        return;
    }
    if (focus == static_cast<int>(Focus::motion)) {
        c.setMotion(std::clamp(tab, 0, kResponsesTab));
        return;
    }
    const auto f = static_cast<Focus>(std::clamp(focus, 0, kStationCount - 1));
    switch (f) {
    case Focus::cut:
        c.cutTab = std::clamp(tab, 0, 1);
        break;
    case Focus::slice:
        c.sliceTab = std::clamp(tab, 0, 1);
        break;
    case Focus::impact:
        c.impactTab = std::clamp(tab, 0, 2);
        break;
    case Focus::glitch:
        c.glitchTab = std::clamp(tab, 0, 2);
        break;
    case Focus::resonance:
        c.resonanceTab = std::clamp(tab, 0, 2);
        break;
    default:
        break;
    }
    c.setFocus(f);
}

} // namespace lc::ui
