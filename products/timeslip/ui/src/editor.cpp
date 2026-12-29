// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/ui/editor.h"

#include "panels.h"

#include <hba/kit/deck_editor.h>

namespace tl::ui {

namespace {
constexpr float kW = static_cast<float>(kDefaultWidth);
constexpr hba::kit::DeckLayout kLayout{.width = kW,
                                       .height = static_cast<float>(kDefaultHeight),
                                       .topBar = {0.0f, 0.0f, kW, 56.0f},
                                       .stage = {0.0f, 56.0f, kW, 411.0f},
                                       .deck = {0.0f, 467.0f, kW, 281.0f},
                                       .macroBar = {0.0f, 748.0f, kW, 52.0f},
                                       .narrow = true};
} // namespace

int Context::sourcePage(int source) const {
    const int mod = source - static_cast<int>(ModSource::mod1);
    return mod >= 0 && mod < kModCount ? mod : kMatrixTab;
}

std::optional<Focus> Context::sourceStation(int source) const {
    if (isTrace(static_cast<ModSource>(source)))
        return Focus::traces;
    if (source == static_cast<int>(ModSource::env))
        return Focus::output;
    if (source == static_cast<int>(ModSource::tapeHit))
        return Focus::gate;
    if (source == static_cast<int>(ModSource::window))
        return Focus::splice;
    if (source == static_cast<int>(ModSource::brake))
        return Focus::tone;
    if (source == static_cast<int>(ModSource::platter))
        return Focus::time;
    return std::nullopt;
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

void Editor::setFocus(int focus, int tab) { impl_->context.show(focus, tab); }

} // namespace tl::ui
