// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/ui/editor.h"

#include "panels.h"

#include <hba/kit/shell.h>

#include <algorithm>

namespace lg::ui {

namespace {
constexpr float kW = static_cast<float>(kDefaultWidth);
constexpr hba::ui::DesignRect kTopBar{0.0f, 0.0f, kW, 56.0f};
constexpr hba::ui::DesignRect kStage{0.0f, 56.0f, kW, 411.0f};
constexpr hba::ui::DesignRect kDeck{0.0f, 467.0f, kW, 281.0f};
constexpr hba::ui::DesignRect kMacroBar{0.0f, 748.0f, kW, 52.0f};

// The Motion tab a source opens: its modulator's page, or the matrix for the rest.
int sourcePage(int source) {
    switch (static_cast<ModSource>(source)) {
    case ModSource::motion1:
        return 0;
    case ModSource::motion2:
        return 1;
    default:
        return kMatrixTab;
    }
}
} // namespace

struct Editor::Impl final {
    Impl(Model& model, std::function<void()> showAbout)
        : context(model), shell(context, kW, static_cast<float>(kDefaultHeight)),
          topBar(context, topBarConfig(context, std::move(showAbout))), stage(makeStage(context)),
          deck(makeDeck(context)), macroBar(makeMacroBar(context)) {
        shell.place(&topBar, kTopBar);
        shell.place(stage.get(), kStage);
        shell.place(deck.get(), kDeck);
        shell.place(macroBar.get(), kMacroBar);
        shell.finish();
        // Where the kit's modulation menus and source chips take the player.
        context.showMatrix = [this] { context.setMotion(kMatrixTab); };
        context.openMapping = [this](int source, int slot) {
            context.mapSource = source;
            context.mapSlot = slot;
            context.setMotion(kResponsesTab);
        };
        context.openVoicing = [this] { context.setFocus(Focus::perform); };
        context.openSource = [this](int source) { context.setMotion(sourcePage(source)); };
        context.isSourceOpen = [this](int source) {
            if (context.focus != Focus::motion)
                return false;
            if (source == hba::kit::kNoSource)
                return context.motionTab == kMatrixTab;
            const int page = sourcePage(source);
            return page < kMatrixTab && page == context.motionTab;
        };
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

    ~Impl() {
        shell.release(); // the text field may sit on a control that is about to go
        context.showMatrix = nullptr;
        context.openMapping = nullptr;
        context.openVoicing = nullptr;
        context.openSource = nullptr;
        context.isSourceOpen = nullptr;
    }

    Context context;
    hba::kit::Shell shell;
    hba::kit::TopBar topBar;
    std::unique_ptr<Panel> stage, deck;
    std::unique_ptr<hba::kit::Panel> macroBar;
};

Editor::Editor(Model& model, std::function<void()> showAbout)
    : impl_(std::make_unique<Impl>(model, std::move(showAbout))) {}

Editor::~Editor() { detach(); }
void Editor::attach(void* parentView, int width, int height) { impl_->shell.host().attach(parentView, width, height); }
void Editor::detach() { impl_->shell.host().detach(); }
visage::Frame& Editor::rootFrame() { return impl_->shell.rootFrame(); }
void Editor::setSize(int width, int height) { impl_->shell.host().setSize(width, height); }
hba::kit::Shell& Editor::shell() { return impl_->shell; }

#if defined(__linux__)
int Editor::eventFd() const { return impl_->shell.host().eventFd(); }
void Editor::dispatchEvents() { impl_->shell.host().dispatchEvents(); }
#endif

void Editor::setFocus(int focus, int tab) {
    auto& c = impl_->context;
    if (focus == static_cast<int>(Focus::library))
        c.setFocus(Focus::library);
    else if (focus == static_cast<int>(Focus::motion))
        c.setMotion(std::clamp(tab, 0, kResponsesTab));
    else
        c.setFocus(static_cast<Focus>(std::clamp(focus, 0, kStationCount - 1)));
}

void Editor::focusItem(ItemRef item) {
    auto& c = impl_->context;
    c.item = item;
    c.follow = false;
    c.changed();
    c.validate();
}

void Editor::selectChord(ItemRef item, int span) {
    auto& c = impl_->context;
    c.item = item;
    c.chord = span;
    c.changed();
    c.validate();
}

void Editor::setFollow(bool follow) {
    impl_->context.follow = follow;
    impl_->context.changed();
}

void Editor::renderToPng(const std::string& path, int width, int height) {
    impl_->shell.renderToPng(path, width, height);
}

} // namespace lg::ui
