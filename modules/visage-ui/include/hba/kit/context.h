// SPDX-License-Identifier: GPL-3.0-or-later
// What every frame of a kit editor shares: the product's model, the scale, the clock, the product's
// light, and the modulation state that lets a source and a control see each other.
#pragma once

#include "leaves.h"
#include "model.h"

#include <hba/ui/menu.h>
#include <hba/ui/theme.h>
#include <hba/ui/touch_router.h>

#include <visage/ui.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace hba::kit {

using hba::ui::Live;
using hba::ui::Weight;

// Ink on near-black, and one light: the product's own hue.
struct Theme {
    unsigned bg = 0xff09090bu;     // chrome and deck
    unsigned ink = 0xfff3f1ecu;    // every line of type and line work
    unsigned accent = 0xffff5a2au; // the index line, the selected thing, the product's light
    unsigned field = 0xff141417u;  // a text field's well
    unsigned alert = 0xffff453au;  // clipping and limiting only

    unsigned inkA(float alpha) const { return hba::ui::colour::withAlpha(ink, alpha); }
    unsigned accentA(float alpha) const { return hba::ui::colour::withAlpha(accent, alpha); }
    unsigned bgA(float alpha) const { return hba::ui::colour::withAlpha(bg, alpha); }
};

// The accent for an OKLCH hue (degrees) at the studio's lightness and chroma, as the website draws
// a product's hue. Out-of-gamut colours are brought in by lowering chroma, as CSS Color 4 does.
unsigned oklchArgb(float hueDegrees, float lightness = 0.72f, float chroma = 0.17f);

// The smallest text an editor draws, in pixels. Without it the 8 px captions come out at 6.4 px at 80 %, the size a
// 1366 x 768 screen opens an editor at, too small to read at a glance. Text designed smaller is drawn as designed.
inline constexpr float kMinTextPx = 7.5f;

struct Context {
    explicit Context(Model& m) : model(m) {}
    virtual ~Context() = default;

    Model& model;
    Theme theme;
    float scale = 1.0f;
    float dt = 1.0f / 60.0f; // seconds since the previous tick, clamped
    double now = 0.0;        // seconds since the editor opened
    std::vector<Live*> live;

    float px(float designPixels) const { return designPixels * scale; }

    // Played by fingers (an iPad's editor, or a script's `touch on`): the layouts give every control a finger's square.
#if defined(__APPLE__) && TARGET_OS_IOS
    bool touch = true;
#else
    bool touch = false;
#endif
    // In the narrow layout (narrow.h): the window sets it before it lays its frames out.
    bool narrow = false;
    // Whether the deck is put away for want of room (Shell::showDeck). Its pages are then out of sight, but for the
    // narrow layout, which places them itself.
    bool deckAway = false;
    bool deckHidden() const { return deckAway && !narrow; }
    // The player opened a page. The shell asks for its deck at the next tick, not in the press: showing it moves the
    // window's frames, and the finger is still on one.
    bool deckAsked = false;
    // How far an iPad window's own controls reach in from the editor's top-left corner, in logical pixels: what the
    // narrow layout's first row leaves clear (EditorBase::setCornerInset).
    float cornerInset = 0.0f;
    // A control's size across: px(designPixels), and with fingers at least the square Apple asks of a touch target.
    float touchPx(float designPixels) const {
        return touch ? std::max(px(designPixels), hba::ui::TouchRouter::kTarget) : px(designPixels);
    }
    // How much of a deck's foot the pictures leave clear, in design pixels: `designed`, and with fingers what the
    // macros under it lack of a target's height between there and the window's edge.
    float footPx(float designed) const {
        constexpr float kMacroTop = 14.0f, kMacroToEdge = 38.0f; // from the deck's foot, and down to the window's
        const float lacks = touch ? (hba::ui::TouchRouter::kTarget + 1.0f) / scale - kMacroToEdge : 0.0f;
        return px(std::max(designed, 2.0f * lacks - kMacroTop));
    }
    // A text size: scaled with the editor, but not below kMinTextPx.
    float textPx(float designSize) const { return std::max(px(designSize), std::min(designSize, kMinTextPx)); }

    // The editor's window, which its host sets (hba::ui::StudioEditorWindow), and its display's scale: what text is
    // measured at (hba::ui::fontPx).
    // Read from the window each time, not kept: when a display's scale changes, Visage lays the window's children out
    // again before it tells the window, and they must measure at the new one.
    const visage::Frame* window = nullptr;
    float displayScale() const { return window != nullptr ? window->dpiScale() : 1.0f; }

    // Controls a carried source can land on.
    struct ModTarget {
        visage::Frame* frame = nullptr;
        int param = -1;
        std::function<bool(float, float)> contains; // frame-local pixels; empty means the whole frame
    };
    std::vector<ModTarget> modTargets;
    // Removes `frame`'s targets. dropTarget indexes modTargets, so it is cleared when any go; the next
    // carryMove finds the target again.
    void eraseModTargets(const visage::Frame* frame) {
        if (std::erase_if(modTargets, [frame](const ModTarget& t) { return t.frame == frame; }) > 0)
            dropTarget = -1;
    }

    // A control still gliding after a flick holds its parameter's gesture open; anything else about
    // to take hold of that parameter asks it to let go first, so gestures never nest.
    struct Settler {
        virtual ~Settler() = default;
        virtual void settle(int param) = 0;
    };
    std::vector<Settler*> settlers;
    void settle(int param) {
        for (Settler* s : settlers)
            s->settle(param);
    }
    template <ParamEnum E> void settle(E param) { settle(static_cast<int>(param)); }

    int hoverSource = kNoSource; // a source under the pointer: its targets light up
    int hoverParam = -1;         // a control under the pointer: its sources light up
    int selectedSource = kNoSource;
    int dragSource = kNoSource;         // a source being carried onto a control
    visage::Point dragFrom{}, dragAt{}; // window pixels
    int dropTarget = -1;                // index into modTargets while a carried source is over one
    int mapSource = kNoSource;          // the response editor's source and selected route
    int mapSlot = -1;
    std::optional<hba::dsp::MapCurve> mapClipboard; // a response copied, to paste onto another route

    // The target a carried source is over, or null: read dropTarget only through this.
    const ModTarget* landingTarget() const {
        return dropTarget >= 0 && static_cast<std::size_t>(dropTarget) < modTargets.size()
                   ? &modTargets[static_cast<std::size_t>(dropTarget)]
                   : nullptr;
    }

    // The hover text (tip.h): the description of the control the pointer has rested on for kTipDelay. A press, a
    // wheel turn or a key hides it until the pointer leaves that control.
    static constexpr double kTipDelay = 0.6;
    struct Tip {
        const visage::Frame* owner = nullptr;
        int param = -1;
        std::string text; // a copy: callers build it in the call, and it is drawn frames later
        double restingSince = 0.0;
        bool held = false;
    };
    Tip tip;
    bool tipDue() const {
        return tip.owner != nullptr && !tip.held && !tip.text.empty() && now - tip.restingSince >= kTipDelay;
    }
    // The pointer is over `owner` (entered or moved): until the tip shows, every move starts the wait again. A frame
    // that describes several parts (chips, tabs) gives each its own text or parameter, and each is a tip of its own.
    void hoverTip(const visage::Frame& owner, int param, std::string_view text) {
        if (tip.owner != &owner || tip.param != param || tip.text != text)
            tip = {&owner, param, std::string(text), now, false};
        else if (!tipDue())
            tip.restingSince = now;
    }
    void leaveTip(const visage::Frame& owner) {
        if (tip.owner == &owner)
            tip = {};
    }
    void hideTip() { tip.held = tip.owner != nullptr; }

    // MIDI learn as the editor shows it (learn.h): the control waiting for a controller and where it sits, and what
    // the editor last said about it.
    struct Learning {
        int param = -1;                     // armed, waiting for a controller
        int index = -1;                     // the host's index of that parameter, as the MIDI learn table knows it
        visage::Bounds at;                  // the control, window pixels
        visage::Frame* focusBack = nullptr; // had the keyboard before the waiting took it
        std::weak_ptr<bool> focusAlive;
        float scale = 0.0f;
        std::uint32_t serial = 0; // the table's last report the editor has read
        double lostSince = -1.0;  // when the table stopped waiting without a report
        std::string notice;
        visage::Bounds noticeAt;
        double noticeUntil = 0.0;
        // The overlay, told at once when a control starts or stops waiting: the very next click is its.
        std::function<void()> changed;
    };
    Learning learning;

    // The off-screen harness keeps the menu last opened on a control so a script can choose from it.
    bool keepMenus = false;
    std::optional<visage::PopupMenu> shownMenu;
    hba::ui::MenuLook menuLook() const { return {theme.field, theme.ink, theme.accent, theme.bg}; }
    void showMenu(visage::PopupMenu& menu, visage::Frame& anchor, visage::Point at) {
        if (keepMenus)
            shownMenu = menu;
        hba::ui::Menu::show(menu, anchor, menuLook(), touch, at);
    }
    void showMenu(visage::PopupMenu& menu, visage::Frame& anchor) {
        if (keepMenus)
            shownMenu = menu;
        hba::ui::Menu::show(menu, anchor, menuLook(), touch);
    }

    // Type a value or a name over a frame: one shared text field at `anchor`'s local bounds.
    struct EditTextOp {
        std::function<void(visage::Frame&, float, float, float, float, const std::string&, float,
                           std::function<void(const std::string&)>, bool)>
            fn;
        explicit operator bool() const noexcept { return static_cast<bool>(fn); }
        void operator()(visage::Frame& anchor, float x, float y, float w, float h, const std::string& text,
                        float designSize, std::function<void(const std::string&)> commit,
                        bool commitUnchanged = false) const {
            fn(anchor, x, y, w, h, text, designSize, std::move(commit), commitUnchanged);
        }
        EditTextOp& operator=(std::nullptr_t) noexcept {
            fn = nullptr;
            return *this;
        }
        template <typename F> EditTextOp& operator=(F&& f) {
            fn = std::forward<F>(f);
            return *this;
        }
    };
    EditTextOp editText;
    std::function<void()> showMatrix;
    // Opens the response editor on `source`'s routes, with `slot` selected (-1: its first).
    std::function<void(int source, int slot)> openMapping;
    // Opens the page with the voicing (voice mode, glide, bend, octave, oversampling).
    std::function<void()> openVoicing;
    // Lays the window out again: what changes the rows a narrow window shows (another deck page, a cover) calls it.
    std::function<void()> relayout;
    // The leaves the page showing turns in a narrow window (narrow.h), for the off-screen harness: their tabs' names,
    // which one shows, turning to one, and the names of the page's frames that stand on none.
    struct Leaves {
        std::function<std::vector<std::string>()> names;
        std::function<int()> shown;
        std::function<void(int)> show;
        std::function<std::vector<std::string>()> strays;
    };
    Leaves leaves;
    // The group of a page's controls that what opens the page is after (the voicing, an envelope): a narrow window
    // turns the page to its leaf. The deck forgets it once the page shows.
    std::string turnTo;
    // Opens a source's own page (kNoSource: the matrix). isSourceOpen says whether it is showing.
    std::function<void(int source)> openSource;
    std::function<bool(int source)> isSourceOpen;
};

// The group of a page's controls that says how notes are played, in every product (voicing.h): what the macro bar's
// summary opens.
inline constexpr const char* kVoiceGroup = "Voice";

// A frame that ticks with the editor and owns its children.
class Panel : public visage::Frame, public Live {
  public:
    explicit Panel(Context& context) : context_(context) { context_.live.push_back(this); }
    ~Panel() override { std::erase(context_.live, static_cast<Live*>(this)); }

    void tick() override {}

    // How tall it is in a narrow window, `width` design pixels across, where it lays itself out for one: the least it
    // needs and the most it can use, in design pixels.
    virtual Span narrowHeight(float /*width*/) const { return {}; }

  protected:
    template <class Child, class... Args> Child& add(Args&&... args) {
        auto child = std::make_unique<Child>(std::forward<Args>(args)...);
        auto* raw = child.get();
        addChild(raw);
        owned_.push_back(std::move(child));
        return *raw;
    }

    float px(float designPixels) const { return context_.px(designPixels); }

    Context& context_;

  private:
    std::vector<std::unique_ptr<visage::Frame>> owned_;
};

} // namespace hba::kit
