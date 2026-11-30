// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vl/ui/editor.h"

#include "panels.h"
#include "top_bar.h"

#include <hba/ui/editor_window.h>

#include <chrono>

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
        : context(model), host(context, kW), topBar(context, std::move(showAbout)), bench(makeBench(context)),
          deck(makeDeck(context)), macroBar(makeMacroBar(context)) {
        host.onDrawBackground = [](visage::Canvas& canvas, float w, float h) {
            canvas.setColor(colour::bg);
            canvas.fill(0, 0, w, h);
        };
        // One clock for every animation in the editor.
        host.onBeforeLiveTick = [this] {
            const auto now = std::chrono::steady_clock::now();
            const float dt = primed ? std::chrono::duration<float>(now - last).count() : 1.0f / 60.0f;
            last = now;
            primed = true;
            context.dt = std::clamp(dt, 1.0f / 480.0f, 0.1f);
            context.now += static_cast<double>(context.dt);
        };
        host.addPlaced(&topBar, kTopBar);
        host.addPlaced(bench.get(), kBench);
        host.addPlaced(deck.get(), kDeck);
        host.addPlaced(macroBar.get(), kMacroBar);
    }

    Context context;
    hba::ui::StudioEditorWindow<Context> host;
    TopBar topBar;
    std::unique_ptr<Panel> bench, deck, macroBar;
    std::chrono::steady_clock::time_point last{};
    bool primed = false;
};

Editor::Editor(Model& model, std::function<void()> showAbout)
    : impl_(std::make_unique<Impl>(model, std::move(showAbout))) {}

Editor::~Editor() { detach(); }
void Editor::attach(void* parentView, int width, int height) { impl_->host.attach(parentView, width, height); }
void Editor::detach() { impl_->host.detach(); }
visage::Frame& Editor::rootFrame() { return impl_->host.window(); }
void Editor::setSize(int width, int height) { impl_->host.setSize(width, height); }

void Editor::setFocus(int focus, int tab) {
    auto& c = impl_->context;
    if (focus == static_cast<int>(Focus::motion)) {
        c.setMotion(static_cast<MotionTab>(std::clamp(tab, 0, 4)));
    } else {
        c.sourceTab = std::clamp(tab, 0, 2);
        c.focus = static_cast<Focus>(std::clamp(focus, 0, static_cast<int>(Focus::output)));
    }
}

#if defined(__linux__)
int Editor::eventFd() const { return impl_->host.eventFd(); }
void Editor::dispatchEvents() { impl_->host.dispatchEvents(); }
#endif

void Editor::renderToPng(const std::string& path, int width, int height) {
    // Run a few ticks first so springs settle and the spectrum eases in before the capture.
    for (int i = 0; i < 40; ++i)
        impl_->host.timerCallback();
    impl_->host.renderToPng(path, width, height, true);
}

} // namespace vl::ui
