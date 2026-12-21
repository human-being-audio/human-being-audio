// SPDX-License-Identifier: GPL-3.0-or-later
// A studio editor's frame as every product lays it out: the top bar, the stage, the deck and the macro bar, placed in
// the shell over the product's context. A product's Editor::Impl derives from DeckEditor and makes its panels with
// open(); what it adds beyond them stays its own.
#pragma once

#include "shell.h"
#include "top_bar.h"

#include <functional>
#include <memory>
#include <utility>

namespace hba::kit {

struct DeckLayout {
    float width, height; // the design size
    hba::ui::DesignRect topBar, stage, deck, macroBar;
    // In a window narrower than hba::ui::kNarrowBelow, with fingers, the four one under another in a column, each as
    // tall as its narrowHeight. Only a product whose stage lays itself out there has one.
    bool narrow = false;
};

template <class ContextT> class DeckEditor {
  public:
    using MakeTopBar = TopBarConfig (&)(ContextT&, std::function<void()>);

    template <class ModelT>
    DeckEditor(ModelT& model, const DeckLayout& layout, MakeTopBar topBarConfig, std::function<void()> showAbout)
        : context(model), shell(context, layout.width, layout.height),
          topBar(context, topBarConfig(context, std::move(showAbout))), layout_(layout) {}
    ~DeckEditor() { shell.release(); }
    DeckEditor(const DeckEditor&) = delete;
    DeckEditor& operator=(const DeckEditor&) = delete;

    // A braced list, so the panels are made in this order: the order they join the editor's clock.
    struct Panels {
        std::unique_ptr<Panel> stage, deck, macroBar;
    };
    // Once, from the product's constructor.
    void open(Panels panels) {
        stage = std::move(panels.stage);
        deck = std::move(panels.deck);
        macroBar = std::move(panels.macroBar);
        shell.place(&topBar, layout_.topBar);
        shell.place(stage.get(), layout_.stage);
        shell.place(deck.get(), layout_.deck);
        shell.place(macroBar.get(), layout_.macroBar);
        shell.setDeck(deck.get());
        if (layout_.narrow) {
            context.relayout = [this] { shell.host().layout(); };
            context.reveal = [this](const visage::Frame& frame) { shell.host().reveal(frame); };
            shell.host().setNarrow({{&topBar, [this](float w) { return topBar.narrowHeight(w); }},
                                    {stage.get(), [this](float w) { return stage->narrowHeight(w); }},
                                    {deck.get(), [this](float w) { return deck->narrowHeight(w); }},
                                    {macroBar.get(), [this](float w) { return macroBar->narrowHeight(w); }}});
        }
        shell.finish();
    }

    ContextT context;
    Shell shell;
    TopBar topBar;
    std::unique_ptr<Panel> stage, deck, macroBar;

  private:
    DeckLayout layout_;
};

} // namespace hba::kit
