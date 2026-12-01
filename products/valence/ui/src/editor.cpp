// SPDX-License-Identifier: AGPL-3.0-or-later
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
    : impl_(std::make_unique<Impl>(model, std::move(showAbout))) {}

Editor::~Editor() { detach(); }
void Editor::attach(void* parentView, int width, int height) { impl_->shell.host().attach(parentView, width, height); }
void Editor::detach() { impl_->shell.host().detach(); }
visage::Frame& Editor::rootFrame() { return impl_->shell.rootFrame(); }
void Editor::setSize(int width, int height) { impl_->shell.host().setSize(width, height); }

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

#if defined(__linux__)
int Editor::eventFd() const { return impl_->shell.host().eventFd(); }
void Editor::dispatchEvents() { impl_->shell.host().dispatchEvents(); }
#endif

void Editor::openOffscreen(int width, int height) { impl_->shell.openOffscreen(width, height); }
void Editor::advance(int ticks, float dtSeconds) { impl_->shell.advance(ticks, dtSeconds); }
bool Editor::typeText(const std::string& text) { return impl_->shell.typeText(text); }
void Editor::setPointerState(bool alt, bool rightButton) { impl_->shell.setPointerState(alt, rightButton); }
void Editor::capture(const std::string& path) { impl_->shell.capture(path); }
double Editor::measureFrame(int frames) { return impl_->shell.measureFrame(frames); }
void Editor::renderToPng(const std::string& path, int width, int height) {
    impl_->shell.renderToPng(path, width, height);
}
hba::kit::Shell& Editor::shell() { return impl_->shell; }

void Editor::pointer(Pointer phase, float designX, float designY, bool shift, float wheel) {
    impl_->shell.pointer(static_cast<hba::kit::Shell::Pointer>(phase), designX, designY, shift, wheel);
}

} // namespace vl::ui
