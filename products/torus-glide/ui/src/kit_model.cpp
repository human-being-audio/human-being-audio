// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Torus Glide beyond its tables: the scales with ticks of their own, the matrix's
// groups, what plays at rest (the pad's world and Möbius' morph with the routes), storing through it, and the
// engine's telemetry.
#include "tg/ui/model.h"

#include "tg/manifold.h"
#include "tg/pad.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>

namespace tg::ui {

namespace {

bool padPlays(const Params& set) { return set.flag(ParamId::padTouch) || set.flag(ParamId::padHold); }

Params restOf(const Params& set, const ModRoutes& routes, const ModSourceValues& sources, bool withPad) {
    // The engine's order: every route, the pad's world (fully engaged, where the pad is), the ranges, then Möbius'
    // morph (an offset round the torus, not held to 0..1).
    Params rest = applySumsUnclamped(set, modSums(routes, sources));
    if (withPad)
        (void)pad::apply(static_cast<PadProgram>(set.choice(ParamId::padProgram)), 1.0,
                         std::clamp(static_cast<double>(set[ParamId::padX]), 0.0, 1.0),
                         std::clamp(static_cast<double>(set[ParamId::padY]), 0.0, 1.0), rest);
    const double morphBeforeClamp = static_cast<double>(rest[ParamId::morph]);
    clampDestinations(rest);
    if (manifold::modeOf(set) == Mode::mobius)
        rest[ParamId::morph] = static_cast<float>(mobiusMorph(set, routes, sources, morphBeforeClamp));
    for (const auto& info : kModDests) // phases shown wrapped, as the telemetry reports them
        if (info.scale == ModScale::wrap)
            rest[info.param] =
                static_cast<float>(hba::dsp::frac(static_cast<double>(rest[info.param]) / 360.0) * 360.0);
    for (int m = 0; m < kModCount; ++m) { // a swept speed plays its step
        const ParamId speed = modParam(m, ModField::speed);
        rest[speed] = static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(rest[speed])));
    }
    return rest;
}

} // namespace

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    engrave(ParamId::detune, 10.0f, 1.0f);
    engrave(ParamId::outputDb, 6.0f, 1.0f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

Params Kit::rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources) {
    return ui::restOf(set, routes, sources, padPlays(set));
}

ModSourceValues Model::sourcesAtRest(const Params& set) const {
    return restingSources(set, 0.95, static_cast<int>(std::lround(rootMidi())));
}

Params Model::restOf(const Params& set, const ModRoutes& routes, bool withPad) const {
    return ui::restOf(set, routes, sourcesAtRest(set), withPad);
}

Params Model::restFrom(const Params& set) const { return restOf(set, routesNow(), padPlays(set)); }

hba::kit::LaneReport Model::reportedLane(int m) const {
    const auto& v = visuals();
    const auto i = static_cast<std::size_t>(m);
    return {v.modPhase[i], v.modClock[i], v.modValue[i], v.modTime[i]};
}

float Model::throughRoutes(ParamId id, double target, bool wrap) const {
    return throughRoutes(setValues(), id, target, wrap);
}

float Model::throughRoutes(const Params& from, ParamId id, double target, bool wrap) const {
    const auto& p = param(static_cast<int>(id));
    Params set = from;
    const ModRoutes routes = routesNow();
    const bool pad = padPlays(set);
    const auto at = [&](double v) {
        set[id] = static_cast<float>(v);
        return static_cast<double>(restOf(set, routes, pad)[id]);
    };
    const double fLo = at(p.min), fHi = at(p.max);
    if (!(std::abs(fHi - fLo) > 1.0e-7 * std::max(1.0, std::abs(fHi))))
        return from[id]; // held: nothing stored here plays
    const double reachLo = std::min(fLo, fHi), reachHi = std::max(fLo, fHi);
    if (wrap) { // the whole turn nearest what can be reached
        double best = target, miss = 1.0e30;
        for (int k = -3; k <= 3; ++k) {
            const double t = target + k;
            const double d = t < reachLo ? reachLo - t : (t > reachHi ? t - reachHi : 0.0);
            if (d < miss - 1.0e-12) {
                miss = d;
                best = t;
            }
        }
        target = best;
    }
    return hba::kit::throughRoutes(p, target, at).value_or(from[id]);
}

bool Model::heldByPad(ParamId id) const {
    if ((get(ParamId::padTouch) < 0.5f && get(ParamId::padHold) < 0.5f) || !modDestFor(id))
        return false;
    Params set = setValues();
    const auto& p = param(static_cast<int>(id));
    const ModRoutes routes = routesNow();
    const auto spread = [&](bool withPad) {
        set[id] = p.min;
        const double lo = restOf(set, routes, withPad)[id];
        set[id] = p.max;
        return std::abs(static_cast<double>(restOf(set, routes, withPad)[id]) - lo);
    };
    return spread(true) <= 1.0e-6 * std::max(1.0, static_cast<double>(std::abs(p.max))) && spread(false) > 1.0e-6;
}

float Model::sceneMorph(int scene) const {
    Params set = setValues();
    set[ParamId::morphAuto] = 0.0f;
    const bool mobius = manifold::modeOf(set) == Mode::mobius;
    const int segs = mobius ? kSceneCount : kSceneCount - 1;
    const double target = static_cast<double>(std::clamp(scene, 0, kSceneCount - 1)) / segs;
    return throughRoutes(set, ParamId::morph, target, mobius);
}

std::string Model::format(int id, float real) const {
    const auto pid = static_cast<ParamId>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1));
    if (pid == ParamId::quality || pid == ParamId::mode || pid == ParamId::padProgram || pid == ParamId::voicingPack) {
        const auto& labels = param(id).choices;
        return std::string(labels[static_cast<std::size_t>(
            std::clamp(static_cast<int>(std::lround(real)), 0, static_cast<int>(labels.size()) - 1))]);
    }
    return formatValue(spec(pid), real);
}

std::optional<float> Model::parse(int id, std::string_view text) const {
    const auto pid = static_cast<ParamId>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1));
    if (pid == ParamId::quality) {
        for (std::size_t i = 0; i < choices::quality.size(); ++i)
            if (text == choices::quality[i] || (!text.empty() && text[0] == "248"[i]))
                return static_cast<float>(i);
    }
    return parseValueText(spec(pid), text);
}

std::string_view Model::destGroup(int param) const {
    switch (spec(static_cast<ParamId>(param)).section) {
    case Section::spiral:
        return "Spiral";
    case Section::copedent:
        return "Chords";
    case Section::tone:
        return "Sound";
    case Section::sub:
        return "Sub";
    case Section::filter:
    case Section::drive:
        return "Shape";
    case Section::space:
        return "Space";
    case Section::envelope:
    case Section::play:
        return "Play & Output";
    case Section::motion:
        return "Motion";
    default:
        return "Play & Output";
    }
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Play & Output", "Spiral", "Chords", "Sound", "Sub", "Shape", "Space", "Motion"};
}

} // namespace tg::ui
