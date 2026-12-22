// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vl/ui/editor.h"

#include "field.h"
#include "mod.h"
#include "panels.h"

#include <hba/kit/shell.h>

namespace vl::ui {

namespace {
constexpr float kW = static_cast<float>(kDefaultWidth);
constexpr hba::ui::DesignRect kTopBar{0.0f, 0.0f, kW, 56.0f};
constexpr hba::ui::DesignRect kBench{0.0f, 56.0f, kW, 411.0f};
constexpr hba::ui::DesignRect kDeck{0.0f, 467.0f, kW, 281.0f};
constexpr hba::ui::DesignRect kMacroBar{0.0f, 748.0f, kW, 52.0f};
} // namespace

struct Editor::Impl final {
    Impl(Model& model, std::function<void()> showAbout)
        : context(model), shell(context, kW, 800.0f), topBar(context, topBarConfig(context, std::move(showAbout))),
          bench(makeBench(context)), deck(makeDeck(context)), macroBar(makeMacroBar(context)) {
        shell.place(&topBar, kTopBar);
        shell.place(bench.get(), kBench);
        shell.place(deck.get(), kDeck);
        shell.place(macroBar.get(), kMacroBar);
        shell.finish();
        // Where the kit's modulation menus and source chips take the player.
        context.showMatrix = [this] { context.setMotion(MotionTab::matrix); };
        context.openMapping = [this](int source, int slot) {
            context.mapSource = source;
            context.mapSlot = slot;
            context.setMotion(MotionTab::responses);
        };
        context.openVoicing = [this] { context.setFocus(Focus::output); };
        context.openSource = [this](int source) { context.setMotion(sourcePage(source)); };
        context.isSourceOpen = [this](int source) {
            if (context.focus != Focus::motion)
                return false;
            if (source == hba::kit::kNoSource)
                return context.motionTab == MotionTab::matrix;
            const MotionTab page = sourcePage(source);
            return page != MotionTab::matrix && page == context.motionTab;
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
    std::unique_ptr<Panel> bench, deck;
    std::unique_ptr<hba::kit::Panel> macroBar;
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
        c.setMotion(static_cast<MotionTab>(std::clamp(tab, 0, static_cast<int>(MotionTab::responses))));
    } else {
        c.sourceTab = std::clamp(tab, 0, 2);
        c.focus = static_cast<Focus>(std::clamp(focus, 0, static_cast<int>(Focus::output)));
    }
}

} // namespace vl::ui
