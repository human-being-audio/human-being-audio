// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pf/ui/editor.h"

#include "panels.h"
#include "pictures.h"

#include <hba/kit/deck_editor.h>

namespace pf::ui {

namespace {
constexpr float kW = static_cast<float>(kDefaultWidth);
constexpr hba::kit::DeckLayout kLayout{.width = kW,
                                       .height = static_cast<float>(kDefaultHeight),
                                       .topBar = {0.0f, 0.0f, kW, 56.0f},
                                       .stage = {0.0f, 56.0f, kW, 411.0f},
                                       .deck = {0.0f, kDeckY, kW, 281.0f},
                                       .macroBar = {0.0f, 748.0f, kW, 52.0f},
                                       .narrow = true};
} // namespace

static_assert(kImprintPage == static_cast<int>(Focus::imprint), "setFocus(kImprintPage) must show the Imprint page");

Context::Context(Model& m)
    : StudioContext(m, kHue, {.home = Focus::morph, .matrixTab = kMatrixTab, .voicing = Focus::output}),
      responses(std::make_shared<ResponseCache>(*this)) {
    selectedSource = static_cast<int>(ModSource::mod1);
}

// A source's own page: a Motion modulator's, the follower's, or the matrix for the rest.
int Context::sourcePage(int source) const {
    const int mod = source - static_cast<int>(ModSource::mod1);
    return mod >= 0 && mod < kModCount ? mod : kMatrixTab;
}

std::optional<Focus> Context::sourceStation(int source) const {
    if (source == static_cast<int>(ModSource::env))
        return Focus::follow;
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

int Editor::imprintSlotAt(float designX, float designY) const {
    return ui::imprintSlotAt(impl_->context, designX, designY);
}

} // namespace pf::ui
