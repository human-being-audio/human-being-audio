// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kindred's modulation on the studio's shared matrix (hba/core/matrix.h): its sources (the four Motion modulators, the
// pad's velocity, a random value, its amp envelope, the wheel and the eight macros), the destinations derived from the
// parameter table, and the routes a new kit starts with.
//
// Velocity, Random and Envelope are a pad's own: a route from one of them reads the pad its destination belongs to
// (padOf), and for one of the kit's own destinations the pad hit last. Every destination is read every block while its
// pad sounds; Classic takes Start at each hit, the other engines scrub with it.
#pragma once

#include "kd/params.h"

#include <hba/core/matrix.h>
#include <hba/core/modulation.h>
#include <hba/core/motion.h>
#include <hba/dsp/curve.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace kd {

enum class ModSource : std::uint8_t {
    off,
    mod1, // the Motion modulators: their shape times their depth, -1..1, bar-synced
    mod2,
    mod3,
    mod4,
    vel,   // the pad's last hit, 0..1
    rnd,   // new at each hit of the pad, -1..1
    env,   // the pad's amp envelope, 0..1
    wheel, // CC1, 0..1
    macro1,
    macro2,
    macro3,
    macro4,
    macro5,
    macro6,
    macro7,
    macro8,
    count
};
inline constexpr int kModSourceCount = static_cast<int>(ModSource::count);

constexpr ModSource modulatorSource(int mod) noexcept {
    return static_cast<ModSource>(static_cast<int>(ModSource::mod1) + std::clamp(mod, 0, kModCount - 1));
}
constexpr ModSource macroSource(int macro) noexcept {
    return static_cast<ModSource>(static_cast<int>(ModSource::macro1) + std::clamp(macro, 0, kMacroCount - 1));
}
// The sources each pad has its own value of.
constexpr bool isPadSource(ModSource s) noexcept {
    return s == ModSource::vel || s == ModSource::rnd || s == ModSource::env;
}

struct ModSourceInfo {
    std::string_view name;
    std::string_view tag; // the source strip's short label
    bool bipolar = false; // -1..1; otherwise 0..1
};

inline constexpr std::array<ModSourceInfo, kModSourceCount> kModSources{{
    {"Off", "", false},
    {"Mod 1", "M1", true},
    {"Mod 2", "M2", true},
    {"Mod 3", "M3", true},
    {"Mod 4", "M4", true},
    {"Velocity", "Vel", false},
    {"Random", "Rnd", true},
    {"Envelope", "Env", false},
    {"Wheel", "Whl", false},
    {"Macro 1", "1", false},
    {"Macro 2", "2", false},
    {"Macro 3", "3", false},
    {"Macro 4", "4", false},
    {"Macro 5", "5", false},
    {"Macro 6", "6", false},
    {"Macro 7", "7", false},
    {"Macro 8", "8", false},
}};

constexpr const ModSourceInfo& modSourceInfo(ModSource source) noexcept {
    return kModSources[std::min(static_cast<std::size_t>(source), kModSources.size() - 1)];
}

inline constexpr int kModSlotCount = 32;
// Nine pads of engine rows take the destinations past 256: the matrix indexes them in 16 bits.
using Matrix =
    hba::core::ModMatrix<ParamId, ModSource, kParams, kModSources, kModSlotCount, hba::core::KeepDests, std::uint16_t>;
using ModDest = Matrix::Dest;
using ModDestInfo = Matrix::DestInfo;
using ModRoute = Matrix::Route;
using ModRoutes = Matrix::Routes;
using ModSends = Matrix::Sends;
using ModSourceValues = Matrix::SourceValues;
using ModSums = Matrix::Sums;
using MacroNames = std::array<std::string, kMacroCount>;
inline constexpr int kModDestCount = Matrix::kDestCount;

constexpr std::optional<ModDest> modDestFor(ParamId id) noexcept { return Matrix::destFor(id); }
constexpr const ModDestInfo& modDestInfo(ModDest dest) noexcept { return Matrix::destInfo(dest); }

namespace detail {
// Every continuous parameter is a destination but the macros (sources) and the tempo; no choice or toggle is.
constexpr bool destinationsAreTheContinuous() {
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        const bool shouldBe =
            kParams[i].kind == ParamKind::continuous && kParams[i].section != Section::macro && id != ParamId::tempo;
        if (modDestFor(id).has_value() != shouldBe)
            return false;
    }
    return true;
}
} // namespace detail
static_assert(detail::destinationsAreTheContinuous(),
              "every continuous parameter is a matrix destination but the macros and the tempo: give a new one "
              "`mod = ModScale::none` only with a reason");
static_assert(modDestInfo(*modDestFor(ParamId::pad1Speed)).scale == ModScale::linear &&
                  modDestInfo(*modDestFor(ParamId::pad1Speed)).reach == 1.0 &&
                  modDestInfo(*modDestFor(ParamId::speed)).scale == ModScale::linear,
              "a full route moves Speed by 100%, in a straight line so it reaches 0 (a freeze or a tape stop)");
static_assert(modDestInfo(*modDestFor(ParamId::pad9Release)).scale == ModScale::octaves, "a release moves in octaves");
static_assert(modDestInfo(*modDestFor(ParamId::pad1Tune)).reach == 24.0 &&
                  modDestInfo(*modDestFor(ParamId::pad1Start)).reach == 1.0,
              "a full route moves Tune two octaves and a region point the whole file");

// The Motion modulators, as hba/core/motion.h runs them.
struct MotionTraits {
    using Matrix = kd::Matrix;
    static constexpr int count = kModCount;
    static constexpr const auto& rates = kModRateQuarters;
    using Field = ModField;
    static constexpr ModSource source(int mod) noexcept { return modulatorSource(mod); }
};
using ModCurves = hba::core::ModCurves<MotionTraits>;
using ModConfigs = hba::core::ModConfigs<MotionTraits>;

// The modulators as shared lanes, from the parameters (as set, or as the routes move them).
inline ModConfigs modConfigs(const Params& params) noexcept HBA_NONBLOCKING {
    return hba::core::modConfigs<MotionTraits>(params);
}

inline ModCurves defaultModCurves() {
    ModCurves curves;
    curves.fill(hba::dsp::curves::sine());
    return curves;
}

inline std::optional<ModSource> findModSource(std::string_view name) {
    for (std::size_t i = 0; i < kModSources.size(); ++i)
        if (kModSources[i].name == name || (!kModSources[i].tag.empty() && kModSources[i].tag == name))
            return static_cast<ModSource>(i);
    return std::nullopt;
}
inline std::optional<ModDest> findModDest(std::string_view key) {
    const auto id = findParam(key);
    return id ? modDestFor(*id) : std::nullopt;
}

// Sources at rest, nothing sounding: the macros where they are set, everything else 0.
inline ModSourceValues restingSources(const Params& params) noexcept HBA_NONBLOCKING {
    ModSourceValues s{};
    for (int k = 0; k < kMacroCount; ++k)
        s[static_cast<std::size_t>(macroSource(k))] = std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);
    return s;
}

// What a new kit's macros do, each from rest (0) where the kit plays as set: the whole kit down an octave, at half
// speed, swung, a deeper and slower kick, a higher and faster snare and clap, slower and higher hats, the Air bus (the
// hats) with the Body bus 12 dB down and the output 3 dB up, and the Body bus with the Air bus 12 dB down.
inline MacroNames defaultMacroNames() { return {"Drop", "Slow", "Swing", "Boom", "Crack", "Sizzle", "Air", "Body"}; }

inline ModRoutes defaultRoutes() noexcept {
    using S = ModSource;
    using P = ParamId;
    const std::array<ModRoute, 14> list{{
        Matrix::route(S::macro1, P::tune, -0.5f),      // -12 st
        Matrix::route(S::macro2, P::speed, -0.5f),     // 50%
        Matrix::route(S::macro3, P::swing, 0.6f),      // 60%
        Matrix::route(S::macro4, P::pad1Tune, -0.25f), // -6 st
        Matrix::route(S::macro4, P::pad1Speed, -0.3f), // 70%
        Matrix::route(S::macro5, P::pad2Tune, 0.125f), // +3 st
        Matrix::route(S::macro5, P::pad3Tune, 0.125f), // +3 st
        Matrix::route(S::macro5, P::pad2Speed, 0.4f),  // 140%
        Matrix::route(S::macro6, P::pad4Speed, -0.3f), // 70%
        Matrix::route(S::macro6, P::pad5Speed, -0.3f), // 70%
        Matrix::route(S::macro6, P::pad4Tune, 0.125f), // +3 st
        Matrix::route(S::macro7, P::bodyLevel, -0.5f), // -12 dB
        Matrix::route(S::macro7, P::level, 0.125f),    // +3 dB
        Matrix::route(S::macro8, P::airLevel, -0.5f),  // -12 dB
    }};
    ModRoutes routes{};
    std::copy(list.begin(), list.end(), routes.begin());
    return routes;
}

} // namespace kd
