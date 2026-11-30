// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vl/ui/editor.h"

#include "field.h"
#include "mod.h"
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
constexpr hba::ui::DesignRect kWhole{0.0f, 0.0f, kW, 800.0f};
} // namespace

struct Editor::Impl final {
    Impl(Model& model, std::function<void()> showAbout)
        : context(model), host(context, kW), topBar(context, std::move(showAbout)), bench(makeBench(context)),
          deck(makeDeck(context)), macroBar(makeMacroBar(context)), overlay(makeModOverlay(context)) {
        host.onDrawBackground = [](visage::Canvas& canvas, float w, float h) {
            canvas.setColor(colour::bg);
            canvas.fill(0, 0, w, h);
        };
        // One clock for every animation in the editor.
        host.onBeforeLiveTick = [this] {
            const auto now = std::chrono::steady_clock::now();
            const float dt =
                forcedDt > 0.0f ? forcedDt : (primed ? std::chrono::duration<float>(now - last).count() : 1.0f / 60.0f);
            last = now;
            primed = true;
            context.dt = std::clamp(dt, 1.0f / 480.0f, 0.1f);
            context.now += static_cast<double>(context.dt);
        };
        host.addPlaced(&topBar, kTopBar);
        host.addPlaced(bench.get(), kBench);
        host.addPlaced(deck.get(), kDeck);
        host.addPlaced(macroBar.get(), kMacroBar);
        host.addPlaced(overlay.get(), kWhole); // last, so a carried source is drawn over everything
        context.editText = [this](visage::Frame& anchor, float x, float y, float w, float h, const std::string& text,
                                  float size, std::function<void(const std::string&)> commit) {
            field.open(anchor, x, y, w, h, text, size, std::move(commit));
        };
    }

    ~Impl() {
        // The field may be parented to a control that is about to go: take it out first.
        if (field.parent() != nullptr)
            field.parent()->removeChild(&field);
        context.editText = nullptr;
    }

    Context context;
    hba::ui::StudioEditorWindow<Context> host;
    TopBar topBar;
    std::unique_ptr<Panel> bench, deck, macroBar, overlay;
    EditField field{context, "Value"};
    std::chrono::steady_clock::time_point last{};
    bool primed = false;
    float forcedDt = 0.0f;            // > 0 while a test script is stepping time itself
    visage::Frame* pressed = nullptr; // scripted pointer state
    bool scriptAlt = false, scriptRight = false;
    visage::Frame* hovered = nullptr;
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
    if (focus == static_cast<int>(Focus::library)) {
        c.setFocus(Focus::library);
    } else if (focus == static_cast<int>(Focus::motion)) {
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

void Editor::openOffscreen(int width, int height) {
    auto& window = impl_->host.window();
    window.setWindowDimensions(static_cast<float>(width), static_cast<float>(height));
    window.setWindowless(width, height);
    impl_->host.layout();
}

void Editor::advance(int ticks, float dtSeconds) {
    impl_->forcedDt = dtSeconds;
    for (int i = 0; i < ticks; ++i)
        impl_->host.timerCallback();
    impl_->forcedDt = 0.0f;
}

bool Editor::typeText(const std::string& text) {
    if (impl_->field.isOpen()) {
        impl_->field.enter(text);
        return true;
    }
    EditField* found = nullptr;
    const std::function<void(visage::Frame&)> walk = [&](visage::Frame& f) {
        for (auto* child : f.children()) {
            if (!child->isVisible() || found != nullptr)
                continue;
            if (auto* field = dynamic_cast<EditField*>(child))
                found = field;
            else
                walk(*child);
        }
    };
    walk(impl_->host.window());
    if (found == nullptr)
        return false;
    found->enter(text);
    return true;
}

void Editor::setPointerState(bool alt, bool rightButton) {
    impl_->scriptAlt = alt;
    impl_->scriptRight = rightButton;
}

void Editor::pointer(Pointer phase, float designX, float designY, bool shift, float wheel) {
    auto& window = impl_->host.window();
    const visage::Point at(designX * impl_->context.scale, designY * impl_->context.scale);
    const auto eventFor = [&](visage::Frame* frame) {
        visage::MouseEvent e;
        e.event_frame = frame;
        e.window_position = at;
        e.position = at - frame->positionInWindow();
        e.relative_position = e.position;
        const visage::MouseButton button = impl_->scriptRight ? visage::kMouseButtonRight : visage::kMouseButtonLeft;
        e.button_id = button;
        e.button_state = phase == Pointer::down || phase == Pointer::drag || phase == Pointer::doubleClick ? button : 0;
        e.is_down = e.button_state != 0;
        e.modifiers = (shift ? visage::kModifierShift : 0) | (impl_->scriptAlt ? visage::kModifierAlt : 0);
        e.repeat_click_count = phase == Pointer::doubleClick ? 2 : 1;
        e.wheel_delta_y = wheel;
        e.precise_wheel_delta_y = wheel;
        return e;
    };
    visage::Frame* target = window.frameAtPoint(at);
    if (target == nullptr)
        target = &window;
    switch (phase) {
    case Pointer::move:
        if (target != impl_->hovered) {
            if (impl_->hovered)
                impl_->hovered->mouseExit(eventFor(impl_->hovered));
            impl_->hovered = target;
            target->mouseEnter(eventFor(target));
        }
        target->mouseMove(eventFor(target));
        break;
    case Pointer::down:
    case Pointer::doubleClick:
        impl_->pressed = target;
        target->mouseDown(eventFor(target));
        break;
    case Pointer::drag:
        if (impl_->pressed)
            impl_->pressed->mouseDrag(eventFor(impl_->pressed));
        break;
    case Pointer::up:
        if (impl_->pressed)
            impl_->pressed->mouseUp(eventFor(impl_->pressed));
        impl_->pressed = nullptr;
        break;
    case Pointer::wheel:
        target->mouseWheel(eventFor(target));
        break;
    }
}

void Editor::capture(const std::string& path) {
    // A windowless canvas renders only when asked: draw the current state, then read it back.
    impl_->host.window().drawWindow();
    impl_->host.window().takeScreenshot().save(path);
}

double Editor::measureFrame(int frames) {
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < frames; ++i) {
        advance(1);
        impl_->host.window().drawWindow();
    }
    const std::chrono::duration<double, std::milli> taken = std::chrono::steady_clock::now() - start;
    return frames > 0 ? taken.count() / static_cast<double>(frames) : 0.0;
}

void Editor::renderToPng(const std::string& path, int width, int height) {
    // Lay out first, then let the springs settle and the spectrum ease in, exactly as a window would.
    openOffscreen(width, height);
    advance(45);
    capture(path);
}

} // namespace vl::ui
