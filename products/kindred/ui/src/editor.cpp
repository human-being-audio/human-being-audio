// SPDX-License-Identifier: AGPL-3.0-or-later
#include "kd/ui/editor.h"

#include "panels.h"

#include <hba/kit/deck_editor.h>

#include <algorithm>

namespace kd::ui {

namespace {
constexpr float kW = static_cast<float>(kDefaultWidth);
constexpr hba::kit::DeckLayout kLayout{.width = kW,
                                       .height = static_cast<float>(kDefaultHeight),
                                       .topBar = {0.0f, 0.0f, kW, 56.0f},
                                       .stage = {0.0f, 56.0f, kW, 411.0f},
                                       .deck = {0.0f, 467.0f, kW, 281.0f},
                                       .macroBar = {0.0f, 748.0f, kW, 52.0f}};
} // namespace

// A source's own page: a Motion modulator's, or the matrix for the rest.
int Context::sourcePage(int source) const {
    const int mod = source - static_cast<int>(ModSource::mod1);
    return mod >= 0 && mod < kModCount ? mod : kMatrixTab;
}

// The Env source is each hit's own envelope: it opens on the pad's Envelope page.
std::optional<Focus> Context::sourceStation(int source) const {
    if (source == static_cast<int>(ModSource::env))
        return Focus::pad;
    return std::nullopt;
}

struct Editor::Impl final : hba::kit::DeckEditor<Context> {
    Impl(Model& model, std::function<void()> showAbout)
        : DeckEditor(model, kLayout, topBarConfig, std::move(showAbout)) {
        const auto openSource = context.openSource;
        context.openSource = [this, openSource](int source) {
            if (source == static_cast<int>(ModSource::env))
                context.padTab = PadTab::envelope;
            openSource(source);
        };
        const auto isSourceOpen = context.isSourceOpen;
        context.isSourceOpen = [this, isSourceOpen](int source) {
            if (source == static_cast<int>(ModSource::env))
                return context.focus == Focus::pad && context.padTab == PadTab::envelope;
            return isSourceOpen(source);
        };
        open({makeStage(context), makeDeck(context), makeMacroBar(context)});
    }
};

Editor::Editor(Model& model, std::function<void()> showAbout)
    : EditorBase(kDefaultWidth, kDefaultHeight), impl_(std::make_unique<Impl>(model, std::move(showAbout))) {
    bind(impl_->shell);
}

Editor::~Editor() { detach(); }

void Editor::setFocus(int focus, int tab) {
    auto& ctx = impl_->context;
    if (focus == static_cast<int>(Focus::pad)) {
        const int t = std::max(tab, 0);
        ctx.pad = t % kPadCount;
        ctx.padTab = static_cast<PadTab>(std::min(t / kPadCount, kPadTabCount - 1));
    }
    ctx.show(focus, tab);
}

int Editor::currentFocus() const { return static_cast<int>(impl_->context.focus); }

} // namespace kd::ui
