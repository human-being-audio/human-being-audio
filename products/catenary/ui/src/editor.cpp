// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ct/ui/editor.h"

#include "panels.h"

#include <hba/kit/shell.h>

#include <algorithm>

namespace ct::ui {

namespace {
constexpr float kW = static_cast<float>(kDefaultWidth);
constexpr hba::ui::DesignRect kTopBar{0.0f, 0.0f, kW, 56.0f};
constexpr hba::ui::DesignRect kStage{0.0f, 56.0f, kW, 411.0f};
constexpr hba::ui::DesignRect kDeck{0.0f, 467.0f, kW, 281.0f};
constexpr hba::ui::DesignRect kMacroBar{0.0f, 748.0f, kW, 52.0f};

int sourcePage(int source) {
    const int mod = source - static_cast<int>(ModSource::mod1);
    return (mod >= 0 && mod < kModCount) ? mod : kMatrixTab;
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
        context.showMatrix = [this] { context.setMotion(kMatrixTab); };
        context.openMapping = [this](int source, int slot) {
            context.mapSource = source;
            context.mapSlot = slot;
            context.setMotion(kResponsesTab);
        };
        context.openVoicing = [this] { context.setFocus(Focus::voicing); };
        context.openSource = [this](int source) {
            if (source == static_cast<int>(ModSource::modEnv) || source == static_cast<int>(ModSource::ampEnv)) {
                context.setFocus(Focus::voicing);
            } else if (source >= static_cast<int>(ModSource::free1) && source <= static_cast<int>(ModSource::free4)) {
                context.freeLane = source - static_cast<int>(ModSource::free1);
                context.setFocus(Focus::gestures);
            } else if (source == static_cast<int>(ModSource::morph)) {
                context.setFocus(Focus::gestures);
            } else {
                context.setMotion(sourcePage(source));
            }
        };
        context.isSourceOpen = [this](int source) {
            if (source == static_cast<int>(ModSource::modEnv) || source == static_cast<int>(ModSource::ampEnv))
                return context.focus == Focus::voicing;
            if (source >= static_cast<int>(ModSource::free1) && source <= static_cast<int>(ModSource::free4))
                return context.focus == Focus::gestures &&
                       context.freeLane == (source - static_cast<int>(ModSource::free1));
            if (source == static_cast<int>(ModSource::morph))
                return context.focus == Focus::gestures;
            if (context.focus != Focus::motion)
                return false;
            if (source == hba::kit::kNoSource)
                return context.motionTab == kMatrixTab;
            const int page = sourcePage(source);
            return page < kModCount && page == context.motionTab;
        };
    }

    ~Impl() {
        shell.release();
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
    : EditorBase(kDefaultWidth, kDefaultHeight), impl_(std::make_unique<Impl>(model, std::move(showAbout))) {
    bind(impl_->shell);
}

Editor::~Editor() { detach(); }

void Editor::setFocus(int focus, int tab) {
    auto& c = impl_->context;
    if (focus == static_cast<int>(Focus::library))
        c.setFocus(Focus::library);
    else if (focus == static_cast<int>(Focus::motion))
        c.setMotion(std::clamp(tab, 0, kResponsesTab));
    else
        c.setFocus(static_cast<Focus>(std::clamp(focus, 0, kStationCount - 1)));
}

} // namespace ct::ui
