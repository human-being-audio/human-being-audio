// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cn/modulation.h"
#include "cn/modulators.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace cn {

std::optional<ModSource> findModSource(std::string_view name) {
    std::string needle;
    needle.reserve(name.size());
    for (const char c : name)
        needle.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    for (std::size_t i = 0; i < kModSources.size(); ++i) {
        std::string cand;
        cand.reserve(kModSources[i].name.size());
        for (const char c : kModSources[i].name)
            cand.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        if (cand == needle)
            return static_cast<ModSource>(i);
    }
    return std::nullopt;
}

ModRoute makeRoute(ModSource source, ParamId param, float amount, hba::dsp::MapCurve map, ModSource via) noexcept {
    const auto dest = modDestFor(param);
    if (!dest)
        return {};
    ModRoute r{};
    r.source = source;
    r.dest = *dest;
    r.amount = std::clamp(amount, -1.0f, 1.0f);
    r.map = map;
    r.via = via;
    return r;
}

namespace {
// The macro responses tools/assign_macros.py writes: a send heard mostly in its first half (EARLY), one heard about
// evenly (EVEN), and a glide time, whose first milliseconds already change the most (LATE).
hba::dsp::MapCurve response(float half) noexcept {
    using hba::dsp::Segment;
    hba::dsp::MapCurve map;
    map.points[0] = {0.0f, 0.0f, 0.0f, Segment::smooth};
    map.points[1] = {0.5f, half, 0.0f, Segment::smooth};
    map.points[2] = {1.0f, 1.0f, 0.0f, Segment::smooth};
    map.count = 3;
    return map;
}
} // namespace

// The Init preset's routes, as presets/init.json carries them (a core test holds the two together).
ModRoutes defaultRoutes() noexcept {
    const auto early = response(0.75f);
    const auto even = response(0.62f);
    const auto late = response(0.2f);
    ModRoutes routes{};
    int n = 0;
    const auto add = [&](ModSource source, ParamId param, float amount, hba::dsp::MapCurve map = {},
                         ModSource via = ModSource::off) {
        routes[static_cast<std::size_t>(n++)] = makeRoute(source, param, amount, map, via);
    };
    add(ModSource::wheel, ParamId::morph, -0.6f);
    add(ModSource::pressure, ParamId::reach, 0.5f);
    add(ModSource::macro1, ParamId::morph, -1.0f, even); // Loosen
    add(ModSource::macro1, ParamId::reach, -0.8f);
    add(ModSource::macro1, ParamId::stretch, -0.16f);
    add(ModSource::macro1, ParamId::texture, -0.78f);
    add(ModSource::macro2, ParamId::glide, 0.9f, late); // Slide
    add(ModSource::macro2, ParamId::texture, -0.65f);
    add(ModSource::mod1, ParamId::shift, 0.13f, {}, ModSource::macro2);
    add(ModSource::macro3, ParamId::reach, 1.0f, even); // Spread
    add(ModSource::macro3, ParamId::width, 0.77f);
    add(ModSource::macro4, ParamId::detune, 0.8f); // Detune
    add(ModSource::macro4, ParamId::width, 0.64f);
    add(ModSource::mod2, ParamId::shift, 0.07f, {}, ModSource::macro4);
    add(ModSource::macro4, ParamId::outputGain, -0.063f);
    add(ModSource::macro5, ParamId::echo, 1.0f, early); // Echo
    add(ModSource::macro5, ParamId::feedback, 0.444f);
    add(ModSource::macro5, ParamId::resolve, 0.6f);
    add(ModSource::macro5, ParamId::tilt, 0.47f);
    add(ModSource::macro6, ParamId::climb, 0.583f); // Climb
    add(ModSource::macro6, ParamId::echo, 1.0f, early);
    add(ModSource::macro6, ParamId::feedback, 0.333f);
    add(ModSource::macro7, ParamId::shift, 0.5f); // Rise
    add(ModSource::macro8, ParamId::width, 0.6f); // Wide
    add(ModSource::macro8, ParamId::detune, 0.4f);
    add(ModSource::macro8, ParamId::outputGain, -0.08f);
    return routes;
}

MacroNames defaultMacroNames() { return {"Loosen", "Slide", "Spread", "Detune", "Echo", "Climb", "Rise", "Wide"}; }

ModSourceValues restingSources(const Params& params) noexcept {
    ModSourceValues s{};
    for (int k = 0; k < kMacroCount; ++k)
        s[static_cast<std::size_t>(macroSource(k))] = static_cast<double>(params[macroParam(k)]);
    return s;
}

ModSourceValues restingSources(const Params& params, const ModSourceValues& held) noexcept {
    ModSourceValues s = restingSources(params);
    for (const ModSource m : kHeldMidiSources)
        s[static_cast<std::size_t>(m)] = held[static_cast<std::size_t>(m)];
    return s;
}

} // namespace cn
