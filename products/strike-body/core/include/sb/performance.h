// SPDX-License-Identifier: AGPL-3.0-or-later
// What the performance parameters (Punch, Tight, Metal, Smack) do, and how the time parameters become the
// engine's time constants. The engine plays these functions and reports every parameter as played through
// them, and the editor draws their moves (kPerformanceMoves), so nothing they do is hidden.
#pragma once

#include "sb/params.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace sb {

// A decay's -60 dB point is ln(1000) one-pole time constants.
inline constexpr double kLn1000 = 6.907755278982137;

// The four performance parameters, as played: punch, metal and smack 0..1, tight -1..1.
struct Performance {
    double punch = 0.0;
    double tight = 0.0;
    double metal = 0.0;
    double smack = 0.0;
};

namespace perf {

// Tight scales every decay: x0.41 at +100% (a 174 BPM snap), x2.45 at -100% (a halftime boom).
inline double decayScale(double tight) noexcept HBA_NONBLOCKING {
    return std::pow(2.45, -std::clamp(tight, -1.0, 1.0));
}

// ---- Body ----------------------------------------------------------------------------------------
inline double pitchDropSt(double drop, double punch) noexcept HBA_NONBLOCKING {
    return std::clamp(drop + punch * 6.0, 0.0, 36.0);
}
// The drop's curve 0..1, and the exponent it shapes the pitch envelope with: offset = drop * env^exponent.
inline double pitchCurve(double curve, double punch) noexcept HBA_NONBLOCKING {
    return std::clamp(curve + punch * 0.25, 0.0, 1.0);
}
inline double pitchCurveExponent(double curvePlayed) noexcept HBA_NONBLOCKING { return 1.0 + 2.4 * curvePlayed; }
// The pitch envelope's time constant for a Drop Time (ms, the drop at -60 dB of its depth with `curve` (the
// drop's own curve, 0..1, without Punch) shaping it). Punch shortens it by up to 35%.
inline double dropTauSeconds(double dropTimeMs, double curve, double punch) noexcept HBA_NONBLOCKING {
    const double tau = dropTimeMs * 0.001 * pitchCurveExponent(std::clamp(curve, 0.0, 1.0)) / kLn1000;
    return std::max(0.0005, tau * (1.0 - 0.35 * punch));
}
// The Drop Time a time constant and a played curve give (ms): what the drop's -60 dB point is.
inline double dropTimeMs(double tauSeconds, double curvePlayed) noexcept HBA_NONBLOCKING {
    return tauSeconds * kLn1000 / pitchCurveExponent(curvePlayed) * 1000.0;
}
// Body Decay (ms to -60 dB) as the body envelope's time constant, Tight applied.
inline double bodyTauSeconds(double decayMs, double tight) noexcept HBA_NONBLOCKING {
    return std::max(0.018, decayMs * 0.001 / kLn1000 * decayScale(tight));
}
inline double bodyFm(double fm, double punch, double metal) noexcept HBA_NONBLOCKING {
    return std::clamp(fm + punch * 0.14 + metal * 0.12, 0.0, 1.0);
}
inline double bodyLevel(double level, double punch, double metal) noexcept HBA_NONBLOCKING {
    return std::clamp(level * (1.0 + 0.12 * punch - 0.25 * metal), 0.0, 1.15);
}

// ---- Shell ---------------------------------------------------------------------------------------
inline double shellTuneSt(double tune, double metal) noexcept HBA_NONBLOCKING { return tune + metal * 3.5; }
inline double shellTension(double tension, double punch, double metal) noexcept HBA_NONBLOCKING {
    return std::clamp(tension + metal * 0.38 + punch * 0.14, 0.0, 1.0);
}
inline double shellStretch(double stretch, double metal) noexcept HBA_NONBLOCKING {
    return std::clamp(stretch + metal * 0.28, -0.5, 1.0);
}
// Strike position before the articulation's shift and Humanize's offset.
inline double strikePos(double pos, double metal) noexcept HBA_NONBLOCKING { return pos + metal * 0.34; }
// Shell Decay (ms, the fundamental to -60 dB) as the fundamental's time constant, Tight and Metal applied.
inline double shellTauSeconds(double decayMs, double tight, double metal) noexcept HBA_NONBLOCKING {
    return std::max(0.018, decayMs * 0.001 / kLn1000 * decayScale(tight) * (1.0 + 0.35 * metal));
}
inline double shellDamp(double damp, double metal) noexcept HBA_NONBLOCKING {
    return std::clamp(damp - metal * 0.28, 0.0, 1.0);
}
inline double shellSpread(double spread, double metal) noexcept HBA_NONBLOCKING {
    return std::clamp(spread + metal * 0.18, 0.0, 1.0);
}
inline double shellLevel(double level, double metal) noexcept HBA_NONBLOCKING {
    return std::clamp(level * (1.0 + 0.38 * metal), 0.0, 1.35);
}

// ---- Wire and Click ------------------------------------------------------------------------------
inline double clickAmount(double click, double punch) noexcept HBA_NONBLOCKING {
    return std::clamp(click + punch * 0.32, 0.0, 1.25);
}
inline double wireDuck(double duck, double punch) noexcept HBA_NONBLOCKING {
    return std::clamp(duck + punch * 0.22, 0.0, 1.0);
}
// Duck Time (ms for the duck to recover to within 0.1%) as the duck envelope's time constant.
inline double duckTauSeconds(double duckMs) noexcept HBA_NONBLOCKING {
    return std::max(0.002, duckMs * 0.001 / kLn1000);
}
inline double wireTauSeconds(double decayMs, double tight) noexcept HBA_NONBLOCKING {
    return std::max(0.015, decayMs * 0.001 / kLn1000 * decayScale(tight));
}

// ---- Punch bus -----------------------------------------------------------------------------------
inline double disperserAmount(double amount, double smack) noexcept HBA_NONBLOCKING {
    return std::clamp(amount + smack * 0.55, 0.0, 1.0);
}
inline double scoopAmount(double scoop, double punch, double smack) noexcept HBA_NONBLOCKING {
    return std::clamp(scoop + smack * 0.25 + punch * 0.12, -1.0, 1.0);
}
inline double driveAmount(double drive, double punch, double smack) noexcept HBA_NONBLOCKING {
    return std::clamp(drive + smack * 0.42 + punch * 0.18, 0.0, 1.0);
}
// The room's feedback for its amount (0..1), Tight shortening or lengthening it.
inline double roomFeedback(double room, double tight) noexcept HBA_NONBLOCKING {
    return std::clamp((0.24 + 0.38 * room) * std::clamp(decayScale(tight), 0.45, 1.25), 0.12, 0.72);
}

// ---- Played values back to the engine's constants (no performance moves: the values already carry them) ----

// A decay or duck time as played (ms to -60 dB) as its time constant (s).
inline double t60TauSeconds(double t60Ms) noexcept HBA_NONBLOCKING { return t60Ms * 0.001 / kLn1000; }
// The pitch envelope's time constant for a Drop Time and a Drop Curve as played.
inline double dropTauPlayedSeconds(double dropTimeMs, double curvePlayed) noexcept HBA_NONBLOCKING {
    return std::max(0.0005, dropTimeMs * 0.001 * pitchCurveExponent(std::clamp(curvePlayed, 0.0, 1.0)) / kLn1000);
}

} // namespace perf

// What each performance parameter moves at 100% (Tight at -100%), in the moved parameter's own units, or
// as a factor (`factor`) for the times and levels it scales: what the editor shows as their wired routes.
// The functions in sb::perf are the exact rule (clamps included); this table names the moves.
struct PerformanceMove {
    ParamId from;
    ParamId to;
    double move;
    bool factor = false;
};
inline constexpr std::array<PerformanceMove, 27> kPerformanceMoves{{
    {ParamId::punch, ParamId::pitchDrop, 6.0},
    {ParamId::punch, ParamId::pitchCurve, 0.25},
    {ParamId::punch, ParamId::pitchTime, 0.65, true}, // the time constant; the curve's move shortens it more
    {ParamId::punch, ParamId::bodyFm, 0.14},
    {ParamId::punch, ParamId::bodyLevel, 1.12, true},
    {ParamId::punch, ParamId::shellTension, 0.14},
    {ParamId::punch, ParamId::clickAmt, 0.32},
    {ParamId::punch, ParamId::wireDuck, 0.22},
    {ParamId::punch, ParamId::scoopAmt, 0.12},
    {ParamId::punch, ParamId::drive, 0.18},
    {ParamId::tight, ParamId::bodyDecay, 2.45, true}, // at -100%; x0.41 at +100%
    {ParamId::tight, ParamId::shellDecay, 2.45, true},
    {ParamId::tight, ParamId::wireDecay, 2.45, true},
    {ParamId::metal, ParamId::bodyFm, 0.12},
    {ParamId::metal, ParamId::bodyLevel, 0.75, true},
    {ParamId::metal, ParamId::shellTune, 3.5},
    {ParamId::metal, ParamId::shellTension, 0.38},
    {ParamId::metal, ParamId::strikePos, 0.34},
    {ParamId::metal, ParamId::shellStretch, 0.28},
    {ParamId::metal, ParamId::shellDecay, 1.35, true},
    {ParamId::metal, ParamId::shellDamp, -0.28},
    {ParamId::metal, ParamId::shellSpread, 0.18},
    {ParamId::metal, ParamId::shellLevel, 1.38, true},
    {ParamId::smack, ParamId::disperserAmt, 0.55},
    {ParamId::smack, ParamId::scoopAmt, 0.25},
    {ParamId::smack, ParamId::drive, 0.42},
    {ParamId::tight, ParamId::roomAmt, 0.0}, // the room's feedback (not its amount): x0.45..x1.25 of it
}};

// Every parameter as played, from the values the routes leave (`routed`, the parameters' units) and the
// performance parameters as played: what the engine reports to the editor for its live dots. Times are
// what the engine's time constants make them (Tight and Metal included); levels are before the layer
// mutes. The articulations' own scaling (Ghost, Rim, Roll) and Humanize's per-hit spread are not included.
inline void applyPerformance(std::array<float, kParamCount>& played, const Performance& perf) noexcept {
    const auto at = [&played](ParamId id) -> float& { return played[static_cast<std::size_t>(id)]; };
    const auto v = [&played](ParamId id) { return static_cast<double>(played[static_cast<std::size_t>(id)]); };
    const double curve = v(ParamId::pitchCurve);
    const double curvePlayed = perf::pitchCurve(curve, perf.punch);
    at(ParamId::pitchTime) = static_cast<float>(
        perf::dropTimeMs(perf::dropTauSeconds(v(ParamId::pitchTime), curve, perf.punch), curvePlayed));
    at(ParamId::pitchDrop) = static_cast<float>(perf::pitchDropSt(v(ParamId::pitchDrop), perf.punch));
    at(ParamId::pitchCurve) = static_cast<float>(curvePlayed);
    at(ParamId::bodyDecay) =
        static_cast<float>(perf::bodyTauSeconds(v(ParamId::bodyDecay), perf.tight) * kLn1000 * 1000.0);
    at(ParamId::bodyFm) = static_cast<float>(perf::bodyFm(v(ParamId::bodyFm), perf.punch, perf.metal));
    at(ParamId::bodyLevel) = static_cast<float>(perf::bodyLevel(v(ParamId::bodyLevel), perf.punch, perf.metal));
    at(ParamId::shellTune) = static_cast<float>(perf::shellTuneSt(v(ParamId::shellTune), perf.metal));
    at(ParamId::shellTension) =
        static_cast<float>(perf::shellTension(v(ParamId::shellTension), perf.punch, perf.metal));
    at(ParamId::strikePos) =
        static_cast<float>(std::clamp(perf::strikePos(v(ParamId::strikePos), perf.metal), 0.0, 1.0));
    at(ParamId::shellStretch) = static_cast<float>(perf::shellStretch(v(ParamId::shellStretch), perf.metal));
    at(ParamId::shellDecay) =
        static_cast<float>(perf::shellTauSeconds(v(ParamId::shellDecay), perf.tight, perf.metal) * kLn1000 * 1000.0);
    at(ParamId::shellDamp) = static_cast<float>(perf::shellDamp(v(ParamId::shellDamp), perf.metal));
    at(ParamId::shellSpread) = static_cast<float>(perf::shellSpread(v(ParamId::shellSpread), perf.metal));
    at(ParamId::shellLevel) = static_cast<float>(perf::shellLevel(v(ParamId::shellLevel), perf.metal));
    at(ParamId::clickAmt) = static_cast<float>(perf::clickAmount(v(ParamId::clickAmt), perf.punch));
    at(ParamId::wireDuck) = static_cast<float>(perf::wireDuck(v(ParamId::wireDuck), perf.punch));
    at(ParamId::wireDuckMs) = static_cast<float>(perf::duckTauSeconds(v(ParamId::wireDuckMs)) * kLn1000 * 1000.0);
    at(ParamId::wireDecay) =
        static_cast<float>(perf::wireTauSeconds(v(ParamId::wireDecay), perf.tight) * kLn1000 * 1000.0);
    at(ParamId::disperserAmt) = static_cast<float>(perf::disperserAmount(v(ParamId::disperserAmt), perf.smack));
    at(ParamId::scoopAmt) = static_cast<float>(perf::scoopAmount(v(ParamId::scoopAmt), perf.punch, perf.smack));
    at(ParamId::drive) = static_cast<float>(perf::driveAmount(v(ParamId::drive), perf.punch, perf.smack));
}

// The parameters as the engine plays them at rest (no routes moving them): `set` with the performance
// parameters' moves applied. While a hit sounds, the engine's telemetry `played` is the same thing with the
// routes applied too.
inline Params playedParams(const Params& set) noexcept {
    Params played = set;
    Performance perf;
    perf.punch = static_cast<double>(set[ParamId::punch]);
    perf.tight = static_cast<double>(set[ParamId::tight]);
    perf.metal = static_cast<double>(set[ParamId::metal]);
    perf.smack = static_cast<double>(set[ParamId::smack]);
    applyPerformance(played.values, perf);
    return played;
}

} // namespace sb
