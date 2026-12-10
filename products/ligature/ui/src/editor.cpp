// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/ui/editor.h"

#include "panels.h"

#include <hba/kit/deck_editor.h>

namespace lg::ui {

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
    switch (static_cast<ModSource>(source)) {
    case ModSource::motion1:
        return 0;
    case ModSource::motion2:
        return 1;
    default:
        return kMatrixTab;
    }
}

struct Editor::Impl final : hba::kit::DeckEditor<Context> {
    Impl(Model& model, std::function<void()> showAbout)
        : DeckEditor(model, kLayout, topBarConfig, std::move(showAbout)) {
        open({makeStage(context), makeDeck(context), makeMacroBar(context)});
        // Before the panels tick: a new song resets the view, Follow moves the stage to what plays, and the
        // selection is kept inside the song.
        auto clock = std::move(shell.host().onBeforeLiveTick);
        shell.host().onBeforeLiveTick = [this, clock = std::move(clock)] {
            if (clock)
                clock();
            if (context.doc().loadCount() != context.loadsSeen)
                context.songLoaded();
            const auto& t = context.model.telemetry();
            if (t.playing && !context.dragging)
                context.followTo(t.performance.item);
            context.validate();
        };
    }
};

Editor::Editor(Model& model, std::function<void()> showAbout)
    : EditorBase(kDefaultWidth, kDefaultHeight), impl_(std::make_unique<Impl>(model, std::move(showAbout))) {
    bind(impl_->shell);
}

Editor::~Editor() { detach(); }

void Editor::setFocus(int focus, int tab) { impl_->context.show(focus, tab); }

void Editor::selectChord(ItemRef item, int span) {
    auto& c = impl_->context;
    c.item = item;
    c.chord = span;
    c.changed();
    c.validate();
}

} // namespace lg::ui
