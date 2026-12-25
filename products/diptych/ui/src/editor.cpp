// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "dp/ui/editor.h"

#include "panels.h"
#include "pictures.h"

#include <hba/kit/deck_editor.h>

namespace dp::ui {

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
        const auto pictured = std::make_shared<Pictured>(context);
        open({makeStage(context, pictured), makeDeck(context, pictured), makeMacroBar(context)});
        // The controls below the browser can take focus. Give fields and menus first refusal on Escape.
        auto& keys = shell.rootFrame().onKeyPress();
        keys.set([this, studioKeys = keys](const visage::KeyEvent& key) {
            if (key.keyCode() != visage::KeyCode::Escape || key.isMainModifier() || context.browsing < 0)
                return studioKeys.callback(key);
            context.browsing = -1;
            return true;
        });
    }
};

Editor::Editor(Model& model, std::function<void()> showAbout)
    : EditorBase(kDefaultWidth, kDefaultHeight), impl_(std::make_unique<Impl>(model, std::move(showAbout))) {
    bind(impl_->shell);
}

Editor::~Editor() { detach(); }

void Editor::setFocus(int focus, int tab) { impl_->context.show(focus, tab); }

} // namespace dp::ui
