// SPDX-License-Identifier: GPL-3.0-or-later
// The deck every studio editor shows under its stage, as one context: the product's own model, its stations, Motion
// (the modulators' pages, then the matrix, then the responses) and the library, where each was left, and where the
// kit's modulation menus and source chips take the player. A product's Context derives from StudioContext with its
// Model and its Focus, whose stations come first, then `motion`, then `library`, and says which Motion page shows
// each source (sourcePage) and which sources a station shows instead (sourceStation).
#pragma once

#include "context.h"
#include "library.h"
#include "top_bar.h"

#include <hba/core/hash.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

namespace hba::kit {

template <typename F>
concept DeckFocus = std::is_enum_v<F> && requires {
    F::motion;
    F::library;
};

template <DeckFocus F> struct DeckPlan {
    F home;        // the station the editor opens on
    int matrixTab; // Motion's matrix tab: the modulators' pages come before it, the responses after it
    // The station that holds the voicing; without one the macro bar's voicing summary is not a button.
    // Initialized, so a plan without one can leave it out (-Wmissing-designated-field-initializers).
    std::optional<F> voicing = {};
};

template <class ModelT, DeckFocus F> struct StudioContext : Context {
    StudioContext(ModelT& m, float hue, const DeckPlan<F>& plan)
        : Context(m), model(m), focus(plan.home), beforeLibrary(plan.home), matrixTab(plan.matrixTab) {
        theme.accent = oklchArgb(hue);
        showMatrix = [this] { openMotion(matrixTab); };
        openMapping = [this](int source, int slot) {
            mapSource = source;
            mapSlot = slot;
            openMotion(matrixTab + 1);
        };
        if (plan.voicing)
            openVoicing = [this, station = *plan.voicing] {
                turnTo = kVoiceGroup;
                openStation(station);
            };
        openSource = [this](int source) {
            if (const auto station = sourceStation(source)) {
                turnTo = sourceGroup(source);
                openStation(*station);
            } else
                openMotion(sourcePage(source));
        };
        isSourceOpen = [this](int source) {
            if (const auto station = sourceStation(source))
                return focus == *station;
            if (focus != F::motion)
                return false;
            if (source == kNoSource)
                return motionTab == matrixTab;
            const int page = sourcePage(source);
            return page < matrixTab && page == motionTab;
        };
    }
    StudioContext(const StudioContext&) = delete;
    StudioContext& operator=(const StudioContext&) = delete;

    ModelT& model;
    F focus;
    F beforeLibrary;
    int motionTab = 0;
    const int matrixTab;

    // The Motion tab of a source's own page: its modulator's, or matrixTab for a source that has none.
    virtual int sourcePage(int source) const = 0;
    // The station that shows a source in place of Motion (an envelope drawn on a station's page).
    virtual std::optional<F> sourceStation(int /*source*/) const { return std::nullopt; }
    // The group of that station's controls that holds it (Page::group), which a narrow window turns to.
    virtual std::string sourceGroup(int /*source*/) const { return {}; }

    // Keeps the page up with something else: a press on the stage that plays or sets what the page shows, a host, a
    // script. A page the player opens for its own sake is openStation's or openMotion's.
    void setFocus(F f) {
        if (f == focus)
            return;
        focus = f;
        focusChanged();
    }
    void setMotion(int tab) {
        if (focus == F::motion && tab == motionTab)
            return;
        motionTab = tab;
        focus = F::motion;
        focusChanged();
    }
    // Opens a page the player asked to see, and has a deck put away brought back for it (Context::deckAsked), even
    // when the page is the one open already: its tab is lit while nothing of it shows.
    void openStation(F f) {
        setFocus(f);
        deckAsked = true;
    }
    void openMotion(int tab) {
        setMotion(tab);
        deckAsked = true;
    }
    void toggleLibrary() {
        if (focus == F::library && !deckHidden()) {
            setFocus(beforeLibrary);
            return;
        }
        if (focus != F::library)
            beforeLibrary = focus;
        openStation(F::library);
    }
    // The top bar's wordmark, About and library button; the meter and the mark are the product's own.
    TopBarConfig topBar(std::string wordmark, std::function<void()> showAbout) {
        TopBarConfig config;
        config.wordmark = std::move(wordmark);
        config.showAbout = std::move(showAbout);
        config.toggleLibrary = [this] { toggleLibrary(); };
        config.libraryOpen = [this] { return focus == F::library; };
        return config;
    }
    // The library, each preset's fingerprint measured by the model and drawn in `colour` (0 the lowest band).
    std::unique_ptr<Panel> library(std::function<unsigned(float t)> colour) {
        LibraryPrints prints;
        prints.prepare = [this](int index, std::uint64_t& key, std::function<Print()>& job) {
            return model.presetPrint(index, key, job);
        };
        prints.colour = std::move(colour);
        return hba::kit::makeLibrary(*this, std::move(prints));
    }
    // A focus by number, as the off-screen harness and the plug-in's tests give it: a station, Motion's `tab`, or the
    // library.
    void show(int f, int tab) {
        if (f == static_cast<int>(F::library))
            setFocus(F::library);
        else if (f == static_cast<int>(F::motion))
            setMotion(std::clamp(tab, 0, matrixTab + 1));
        else
            setFocus(static_cast<F>(std::clamp(f, 0, static_cast<int>(F::motion) - 1)));
    }

  protected:
    // After the focus or Motion's tab changes: what a product keeps in step with the page shown.
    virtual void focusChanged() {}
};

// A choice parameter's index, kept inside its choices.
template <class ModelT, class F, ParamEnum E> int choiceOf(const StudioContext<ModelT, F>& ctx, E id) {
    const auto& p = ctx.model.param(id);
    return std::clamp(static_cast<int>(std::lround(ctx.model.get(id))), 0,
                      std::max(0, static_cast<int>(p.choices.size()) - 1));
}
template <class ModelT, class F, ParamEnum E> bool flagOf(const StudioContext<ModelT, F>& ctx, E id) {
    return ctx.model.get(id) >= 0.5f;
}

// What a picture is drawn from, hashed to a float a frame can keep and compare to know when to draw again.
class Key : public hba::core::Fnv1a {
  public:
    float asFloat() const { return static_cast<float>(value() % 16777213ull); }
};

} // namespace hba::kit
