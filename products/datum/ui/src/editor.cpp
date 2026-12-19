// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "dt/ui/editor.h"

#include "panels.h"

#include <hba/kit/deck_editor.h>

#include <algorithm>

namespace dt::ui {

namespace {
constexpr float kW = static_cast<float>(kDefaultWidth);
constexpr hba::kit::DeckLayout kLayout{.width = kW,
                                       .height = static_cast<float>(kDefaultHeight),
                                       .topBar = {0.0f, 0.0f, kW, 56.0f},
                                       .stage = {0.0f, 56.0f, kW, 411.0f},
                                       .deck = {0.0f, 467.0f, kW, 281.0f},
                                       .macroBar = {0.0f, 748.0f, kW, 52.0f}};
} // namespace

// The motion tab a source opens: its modulator's page, or the matrix for the rest.
int Context::sourcePage(int source) const {
    switch (static_cast<ModSource>(source)) {
    case ModSource::env1:
        return static_cast<int>(Modulator::env1);
    case ModSource::env2:
        return static_cast<int>(Modulator::env2);
    case ModSource::lfo:
        return static_cast<int>(Modulator::lfo);
    default:
        return kMatrixTab;
    }
}

struct Editor::Impl final : hba::kit::DeckEditor<Context> {
    Impl(Model& model, std::function<void()> showAbout)
        : DeckEditor(model, kLayout, topBarConfig, std::move(showAbout)) {
        open({makeStage(context), makeDeck(context), makeMacroBar(context)});
        model.settle = [this](ParamId id) { context.settle(id); };
    }
    ~Impl() { context.model.settle = nullptr; }
};

Editor::Editor(Model& model, std::function<void()> showAbout)
    : EditorBase(kDefaultWidth, kDefaultHeight), impl_(std::make_unique<Impl>(model, std::move(showAbout))) {
    bind(impl_->shell);
}

Editor::~Editor() { detach(); }

void Editor::setFocus(int focus, int tab) {
    auto& c = impl_->context;
    if (focus == static_cast<int>(Focus::library))
        c.setFocus(Focus::library);
    else if (focus == static_cast<int>(Focus::motion))
        c.setMotion(std::clamp(tab, 0, kResponsesTab));
    else
        c.setTab(static_cast<Focus>(std::clamp(focus, 0, kStationCount - 1)), tab);
}

} // namespace dt::ui
