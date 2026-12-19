// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cl/ui/editor.h"

#include "panels.h"

#include <hba/kit/deck_editor.h>

#include <algorithm>

namespace cl::ui {

namespace {
constexpr float kW = static_cast<float>(kDefaultWidth);
constexpr hba::kit::DeckLayout kLayout{.width = kW,
                                       .height = static_cast<float>(kDefaultHeight),
                                       .topBar = {0.0f, 0.0f, kW, 56.0f},
                                       .stage = {0.0f, 56.0f, kW, 411.0f},
                                       .deck = {0.0f, 467.0f, kW, 281.0f},
                                       .macroBar = {0.0f, 748.0f, kW, 52.0f}};
} // namespace

// The Motion tab a source opens: its modulator's page, or the matrix for the macros.
int Context::sourcePage(int source) const {
    for (int m = 0; m < kMotionCount; ++m)
        if (source == static_cast<int>(motionSource(m)))
            return m;
    return kMatrixTab;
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
    } else if (focus == static_cast<int>(Focus::motion)) {
        c.setMotion(std::clamp(tab, 0, kResponsesTab));
    } else {
        const auto f = static_cast<Focus>(std::clamp(focus, 0, kStationCount - 1));
        if (f == Focus::groove)
            c.grooveTab = static_cast<GrooveTab>(std::clamp(tab, 0, 2));
        if (f == Focus::lanes || f == Focus::kit)
            c.selectLane(tab);
        if (f == Focus::kit)
            c.kitBus = tab >= kDrumLaneCount;
        c.setFocus(f);
    }
}

void Editor::setFillView(bool fill) { impl_->context.fillView = fill; }

} // namespace cl::ui
