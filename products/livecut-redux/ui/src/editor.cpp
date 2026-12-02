// SPDX-License-Identifier: GPL-3.0-or-later
#include "lc/ui/editor.h"

#include "panels.h"

#include <hba/kit/shell.h>

#include <algorithm>

namespace lc::ui {

namespace {
constexpr float kW = static_cast<float>(kDefaultWidth);
constexpr hba::ui::DesignRect kTopBar{0.0f, 0.0f, kW, 56.0f};
constexpr hba::ui::DesignRect kStage{0.0f, 56.0f, kW, 411.0f};
constexpr hba::ui::DesignRect kDeck{0.0f, 467.0f, kW, 281.0f};
constexpr hba::ui::DesignRect kMacroBar{0.0f, 748.0f, kW, 52.0f};

// The Motion tab a source opens: its modulator's page, or the matrix for the rest.
int sourcePage(int source) {
    const int mod = source - static_cast<int>(ModSource::mod1);
    return mod >= 0 && mod < kModCount ? mod : kMatrixTab;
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
        context.openVoicing = [this] { context.setFocus(Focus::phrase); };
        context.openSource = [this](int source) { context.setMotion(sourcePage(source)); };
        context.isSourceOpen = [this](int source) {
            if (context.focus != Focus::motion)
                return false;
            if (source == hba::kit::kNoSource)
                return context.motionTab == kMatrixTab;
            const int page = sourcePage(source);
            return page < kMatrixTab && page == context.motionTab;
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
    if (focus == static_cast<int>(Focus::library)) {
        c.setFocus(Focus::library);
        return;
    }
    if (focus == static_cast<int>(Focus::motion)) {
        c.setMotion(std::clamp(tab, 0, kResponsesTab));
        return;
    }
    const auto f = static_cast<Focus>(std::clamp(focus, 0, kStationCount - 1));
    switch (f) {
    case Focus::cut:
        c.cutTab = std::clamp(tab, -1, kProcedureCount - 1);
        break;
    case Focus::impact:
        c.impactTab = std::clamp(tab, 0, 2);
        break;
    case Focus::texture:
        c.textureTab = std::clamp(tab, 0, 2);
        break;
    case Focus::resonance:
        c.resonanceTab = std::clamp(tab, 0, 2);
        break;
    default:
        break;
    }
    c.setFocus(f);
}

void Editor::renderToPng(const std::string& path, int width, int height) {
    impl_->shell.renderToPng(path, width, height);
}

} // namespace lc::ui
