// SPDX-License-Identifier: GPL-3.0-or-later
// The modulation matrix's routes and the macros' names as the session keeps them: in the APVTS state tree (so the host
// saves them with the session) and, for the routes, in a mailbox the audio thread pulls from. The product says what
// they are, how they read and write as text and what a session without routes recalls, through a codec of static
// functions:
//   struct RouteCodec {
//       using Routes = ModRoutes;
//       using Names = MacroNames;
//       static constexpr auto defaultRoutes = &product::defaultRoutes;           // Routes()
//       static constexpr auto missingRoutes = &product::defaultRoutes;           // Routes(): or empty routes
//       static constexpr auto defaultNames = &product::defaultMacroNames;        // Names()
//       static constexpr auto writeRoutes = &product::serialiseRoutes;           // std::string(const Routes&)
//       static constexpr auto readRoutes = &product::parseRoutes;                // Routes(std::string_view)
//       static constexpr auto writeNames = &product::serialiseMacroNames;        // std::string(const Names&)
//       static constexpr auto readNames = &product::parseMacroNames;             // optional<Names>(std::string_view)
//       // Optional: override the APVTS property names ("modMatrix" and "macroNames" by default):
//       // static constexpr const char* routesProperty = "KickStencilRoutesJson";
//       // static constexpr const char* namesProperty = "KickStencilMacroNamesJson";
//   };
#pragma once

#include <hba/host/state_mailbox.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <cstdint>

namespace hba::host {

// Message thread for everything except pull(), which is the audio thread's.
template <class Codec> class RouteStore {
  public:
    using Routes = typename Codec::Routes;
    using Names = typename Codec::Names;

    explicit RouteStore(juce::AudioProcessorValueTreeState& state) : state_(state) {
        setRoutes(Codec::defaultRoutes());
        setMacroNames(Codec::defaultNames());
    }

    Routes routes() const { return mailbox_.get(); }
    void setRoutes(const Routes& routes) {
        mailbox_.set(routes);
        state_.state.setProperty(routesProp(), juce::String(Codec::writeRoutes(routes)), nullptr);
        revision_.fetch_add(1, std::memory_order_release);
    }

    Names macroNames() const {
        const juce::ScopedLock sl(namesLock_);
        return names_;
    }
    void setMacroNames(const Names& names) {
        {
            const juce::ScopedLock sl(namesLock_);
            names_ = names;
        }
        state_.state.setProperty(namesProp(), juce::String(Codec::writeNames(names)), nullptr);
        revision_.fetch_add(1, std::memory_order_release);
    }

    // After the host restores a session: what it carries, and the codec's missing routes and the default names where
    // it carries none.
    void reloadFromState() {
        mailbox_.set(state_.state.hasProperty(routesProp())
                         ? Codec::readRoutes(state_.state.getProperty(routesProp()).toString().toStdString())
                         : Codec::missingRoutes());
        Names parsed = Codec::defaultNames();
        if (state_.state.hasProperty(namesProp()))
            if (const auto names = Codec::readNames(state_.state.getProperty(namesProp()).toString().toStdString()))
                parsed = *names;
        {
            const juce::ScopedLock sl(namesLock_);
            names_ = parsed;
        }
        revision_.fetch_add(1, std::memory_order_release);
    }

    // Changes with every edit (routes or names): what an editor watches to redraw.
    std::uint64_t revision() const noexcept { return revision_.load(std::memory_order_acquire); }

    bool pull(Routes& destination) noexcept { return mailbox_.pull(destination); }

  private:
    static const juce::Identifier& routesProp() {
        if constexpr (requires { Codec::routesProperty; }) {
            static const juce::Identifier id{Codec::routesProperty};
            return id;
        } else {
            static const juce::Identifier id{"modMatrix"};
            return id;
        }
    }
    static const juce::Identifier& namesProp() {
        if constexpr (requires { Codec::namesProperty; }) {
            static const juce::Identifier id{Codec::namesProperty};
            return id;
        } else {
            static const juce::Identifier id{"macroNames"};
            return id;
        }
    }

    juce::AudioProcessorValueTreeState& state_;
    StateMailbox<Routes> mailbox_{Codec::defaultRoutes()};
    mutable juce::CriticalSection namesLock_;
    Names names_ = Codec::defaultNames();
    std::atomic<std::uint64_t> revision_{1};
};

namespace detail {

// Where the processor keeps the matrix's routes and the macros' names: behind its own routes() and macroNames() (whose
// setters tell its renders of a change), else in its `modulation` (a RouteStore) or its `matrix`.
template <class P>
concept HasRouteStore = requires(P& p) { p.modulation.routes(); } || requires(P& p) { p.matrix.routes(); };

template <HasRouteStore P> auto& routeStore(P& p) {
    if constexpr (requires { p.modulation.routes(); })
        return p.modulation;
    else
        return p.matrix;
}

template <class P> auto routesOf(const P& p) {
    if constexpr (requires { p.routes(); })
        return p.routes();
    else
        return routeStore(p).routes();
}

} // namespace detail

} // namespace hba::host
