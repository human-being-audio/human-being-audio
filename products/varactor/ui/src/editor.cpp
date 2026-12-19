// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vr/ui/editor.h"

#include "panels.h"

#include <hba/kit/deck_editor.h>

namespace vr::ui {

namespace {
constexpr float kW = static_cast<float>(kDefaultWidth);
constexpr hba::kit::DeckLayout kLayout{.width = kW,
                                       .height = static_cast<float>(kDefaultHeight),
                                       .topBar = {0.0f, 0.0f, kW, 56.0f},
                                       .stage = {0.0f, 56.0f, kW, 411.0f},
                                       .deck = {0.0f, 467.0f, kW, 281.0f},
                                       .macroBar = {0.0f, 748.0f, kW, 52.0f}};
} // namespace

int Context::sourcePage(int source) const {
    const int mod = source - static_cast<int>(ModSource::mod1);
    return (mod >= 0 && mod < kModCount) ? mod : kMatrixTab;
}

std::optional<Focus> Context::sourceStation(int source) const {
    if (source == static_cast<int>(ModSource::vactrol))
        return Focus::foldLpg;
    if (source == static_cast<int>(ModSource::seqFold) || source == static_cast<int>(ModSource::seqCut) ||
        source == static_cast<int>(ModSource::seqAcc))
        return Focus::seq;
    if (source == static_cast<int>(ModSource::modEnv) || source == static_cast<int>(ModSource::ampEnv))
        return Focus::voicing;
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

} // namespace vr::ui
