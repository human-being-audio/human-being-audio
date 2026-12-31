// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "engine_pictures.h"

#include "drawn.h"
#include "vn/sample_engine.h"

#include <hba/host/latest_render.h>

namespace vn::ui::pictures {
namespace {
using F = hba::core::SampleField;
using Source = std::shared_ptr<const SampleData>;
constexpr int id(F f) { return static_cast<int>(sampleParam(f)); }

const VoiceTelemetry* lead(Context& ctx) {
    const auto& t = ctx.model.visuals();
    if (!t.active || t.leadVoice < 0 || static_cast<int>(t.leadEngine) != choiceOf(ctx, ParamId::engine))
        return nullptr;
    return &t.voices[static_cast<std::size_t>(t.leadVoice)];
}

Source source(Context& ctx) {
    const auto* voice = lead(ctx);
    const int i = voice ? voice->source : choiceOf(ctx, ParamId::source);
    return i == kUserSource ? ctx.model.userSource() : vault()[static_cast<std::size_t>(i)];
}

float keyOf(Context& ctx, const Source& s) {
    Key key;
    key.add(reinterpret_cast<std::uintptr_t>(s.get()));
    if (s && s->user)
        key.add(ctx.model.visuals().userGeneration);
    return key.asFloat();
}

kit::Sound sound(Context& ctx) {
    const auto s = source(ctx);
    if (!s)
        return {};
    kit::Sound result{.seconds = s->seconds()};
    bool reverse = false, looped = false, pingPong = false;
    if (const auto* voice = lead(ctx)) {
        const auto& t = ctx.model.visuals();
        result.start = voice->windowStart;
        result.end = voice->windowEnd;
        result.head = voice->playhead;
        result.pitch = t.leadPitch;
        reverse = t.leadReverse;
        looped = t.leadLoop;
        pingPong = t.leadPingPong;
    } else {
        const auto& p = ctx.model.restParams();
        const auto span = windowOf(s.get(), p, ctx.sliceInView(s->sliceCount));
        result.start = span.a;
        result.end = span.b;
        result.pitch = std::exp2((p[ParamId::tune] + 0.01 * p[ParamId::fine]) / 12.0 + p[ParamId::octave]);
        const auto dir = static_cast<Direction>(p.choice(ParamId::direction));
        reverse = dir == Direction::reverse;
        pingPong = dir == Direction::pingPong;
        looped = dir != Direction::oneShot &&
                 !(static_cast<PlayMode>(p.choice(ParamId::playMode)) == PlayMode::slice &&
                   static_cast<SliceTrigger>(p.choice(ParamId::sliceTrigger)) == SliceTrigger::oneShot);
    }
    if (reverse)
        std::swap(result.start, result.end);
    if (looped) {
        result.loop = result.start;
        if (pingPong)
            result.pingPongFrames = s->length;
    }
    return result;
}

double clockRate(Context& ctx) {
    return lead(ctx) ? ctx.model.visuals().leadRate : ctx.model.restParams()[ParamId::dacClock];
}

// Apply the exact cut, pitch, Shift and band limit the bank hears. The kit needs each point's
// untransposed Hz for its Shift handle, and draws the first Partials tracks in the light.
kit::PartialModel tracks(Context& ctx) {
    const auto s = source(ctx);
    kit::PartialModel model;
    if (!s || !s->partials || !s->partials->slots)
        return model;
    auto p = partialParams(ctx.model.playedParams());
    p.partials = hba::dsp::kPartialLimit;
    const auto hit = sound(ctx);
    const double clock = clockRate(ctx);
    const double pitch = std::max(1.0e-9, hit.pitch);
    const auto cut = [&](double fraction) {
        return static_cast<std::size_t>(std::round(std::clamp(fraction, 0.0, 1.0) * s->length));
    };
    hba::dsp::PartialView view{s->partials.get(), sampleView(*s)};
    view.file.first = cut(hit.lo());
    view.file.frames = cut(hit.hi());
    constexpr std::size_t columns = 192;
    model.partials.resize(static_cast<std::size_t>(view.model->slots));
    for (auto& track : model.partials) {
        track.hz.resize(columns);
        track.level.resize(columns);
    }
    float peak = 0.0f;
    std::array<hba::dsp::PartialPoint, hba::dsp::kPartialLimit> points{};
    for (std::size_t col = 0; col < columns; ++col) {
        const double at = (static_cast<double>(col) + 0.5) * s->length / columns;
        const int count = hba::dsp::partialPicture(view, at, p, pitch, clock, points.data(), view.model->slots);
        for (int j = 0; j < count; ++j) {
            const auto& point = points[static_cast<std::size_t>(j)];
            auto& track = model.partials[static_cast<std::size_t>(point.slot)];
            track.hz[col] = static_cast<float>((point.hz - p.shift) / pitch);
            track.level[col] = std::max(point.levelL, point.levelR);
            peak = std::max(peak, track.level[col]);
        }
    }
    if (peak > 0)
        for (auto& track : model.partials)
            for (auto& v : track.level)
                v /= peak;
    return model;
}

struct Spectrum {
    Source file;
    hba::dsp::hit::Cells db{};
};

std::shared_ptr<const Spectrum> measure(const Source& s) {
    auto out = std::make_shared<Spectrum>();
    out->file = s;
    const bool stereo = !s->stereo[0][0].empty();
    auto power = std::make_unique<hba::dsp::hit::Cells>();
    hba::dsp::hit::measure(stereo ? s->stereo[0][0] : s->mips[0], stereo ? s->stereo[1][0] : s->mips[0], s->rate,
                           s->seconds(), *power, nullptr);
    hba::dsp::hit::toDb(*power, *std::max_element(power->begin(), power->end()), out->db);
    return out;
}

struct SpectrumCache {
    hba::host::LatestRender<Source, Spectrum> worker{measure};
    Source requested;
    std::shared_ptr<const Spectrum> display;
    float update(Context& ctx, const Source& s) {
        if (requested != s) {
            requested = s;
            if (s)
                worker.request(s);
        }
        const auto latest = worker.latest();
        display = latest && latest->file == s ? latest : nullptr;
        return display ? keyOf(ctx, s) : -1.0f;
    }
};
} // namespace

kit::GranularSetup granular(Context& ctx) {
    kit::GranularSetup setup;
    setup.size = id(F::size);
    setup.spacing = id(F::spacing);
    setup.taps = id(F::taps);
    setup.taper = id(F::taper);
    setup.density = id(F::density);
    setup.sound = [&ctx] { return sound(ctx); };
    setup.key = [&ctx] { return keyOf(ctx, source(ctx)); };
    setup.wave = [&ctx] {
        kit::Wave wave;
        if (const auto s = source(ctx)) {
            wave.low.assign(s->overviewMin.begin(), s->overviewMin.end());
            wave.high.assign(s->overviewMax.begin(), s->overviewMax.end());
        }
        return wave;
    };
    setup.grains = [&ctx] {
        std::vector<kit::Grain> result;
        const auto& t = ctx.model.visuals();
        if (lead(ctx))
            for (int i = 0; i < t.grainCount; ++i) {
                const auto& g = t.grains[static_cast<std::size_t>(i)];
                result.push_back({g.at, g.seconds, g.level, g.age, g.taper, g.tap});
            }
        return result;
    };
    setup.tapShares = [&ctx] {
        const auto& shares = ctx.model.visuals().tapShare;
        return lead(ctx) ? std::vector<float>(shares.begin(), shares.end()) : std::vector<float>{};
    };
    setup.tapSeconds = [](double spacing, double) { return hba::dsp::grainTapOffset(1, spacing, 1.0); };
    setup.tapGain = hba::dsp::grainTapGain;
    setup.window = [](int taper, double x) {
        return hba::dsp::GrainWindows::exact(static_cast<hba::dsp::GrainTaper>(taper), x);
    };
    setup.grainSeconds = [&ctx](double size, double pitch) {
        const auto s = source(ctx);
        const double rate = clockRate(ctx);
        const double fileRate = s ? s->rate : rate;
        const double rho = pitch * fileRate / rate;
        return hba::dsp::grainLength(size * 1000.0, rate, rho, fileRate) * rho / fileRate;
    };
    return setup;
}

kit::AdditiveSetup additive(Context& ctx) {
    return {.partials = id(F::partials),
            .shift = id(F::shift),
            .sound = [&ctx] { return sound(ctx); },
            .model = [&ctx] { return tracks(ctx); },
            .key =
                [&ctx] {
                    Key key;
                    key.add(keyOf(ctx, source(ctx)));
                    const auto hit = sound(ctx);
                    key.add(hit.lo());
                    key.add(hit.hi());
                    key.add(hit.pitch);
                    key.add(clockRate(ctx));
                    for (auto f : {F::wobble, F::oddEven, F::inharmonic, F::formant, F::shift})
                        key.add(ctx.model.played(id(f)));
                    return key.asFloat();
                }};
}

kit::SpectralSetup spectral(Context& ctx) {
    auto cache = std::make_shared<SpectrumCache>();
    kit::SpectralSetup setup;
    setup.low = id(F::low);
    setup.high = id(F::high);
    setup.sift = id(F::sift);
    setup.comb = id(F::comb);
    setup.formant = id(F::formant);
    setup.sound = [&ctx] { return sound(ctx); };
    setup.key = [&ctx, cache] { return cache->update(ctx, source(ctx)); };
    setup.spectrum = [cache] {
        return cache->display ? std::shared_ptr<const hba::dsp::hit::Cells>(cache->display, &cache->display->db)
                              : nullptr;
    };
    setup.siftGain = hba::dsp::spectralSiftGain;
    setup.bandGain = hba::dsp::spectralBandGain;
    setup.combGain = [cache](double hz, double comb, double pitch) {
        const double root =
            cache->display ? static_cast<float>(cache->display->file->rootHz) : hba::dsp::kSpectralCombRootHz;
        return hba::dsp::spectralCombGain(hz, root * pitch, comb);
    };
    setup.live = [&ctx] {
        kit::LiveSpectrum live;
        if (lead(ctx)) {
            const auto& level = ctx.model.visuals().spectralLevel;
            live.db.assign(level.begin(), level.end());
            for (int i = 0; i < hba::dsp::SpectralEngine::kReportBands; ++i)
                live.hz.push_back(static_cast<float>(hba::dsp::SpectralEngine::reportHz(i)));
        }
        return live;
    };
    setup.hue = kHue;
    return setup;
}

void populate(hba::kit::PageOf<Context>& p, Context& ctx, visage::Frame& classic) {
    using namespace hba::kit;
    std::array<std::vector<visage::Frame*>, 4> views;
    const auto scanning = [&ctx] { return scansFrames(ctx); };
    const auto windowed = [scanning] { return !scanning(); };
    const auto grained = [&ctx] { return classicGrains(ctx); };
    auto& fade = p.valueAt(ParamId::loopXfade, "CROSSFADE", 0, 0);
    auto& length = p.valueAt(ParamId::loopLength, "LOOP LENGTH", 1, 0);
    fade.setRelevant(windowed);
    length.setRelevant(windowed);
    const auto choice = [&p](ParamId param, const char* label, int column) -> Tape& {
        auto& tape = p.valueAt(param, label, column, 2);
        tape.setGrid([param] {
            std::vector<Tape::GridTick> ticks;
            for (auto word : spec(param).choices)
                ticks.push_back({static_cast<float>(ticks.size()), std::string(word)});
            return ticks;
        });
        return tape;
    };
    auto& mode = choice(ParamId::timeMode, "CLASSIC MODE", 0);
    mode.setRelevant([&ctx] { return timeActs(ctx); });
    auto& scan = choice(ParamId::scanMode, "SCAN", 1);
    scan.setRelevant(scanning);
    auto& grain = p.valueAt(ParamId::timeGrain, "GRAIN", 0, 3);
    auto& smooth = p.valueAt(ParamId::timeSmooth, "SMOOTH", 1, 3);
    grain.setRelevant(grained);
    smooth.setRelevant(grained);
    views[0] = {&classic,
                &fade,
                &length,
                &p.valueAt(ParamId::tune, "TUNE", 0, 1),
                &p.valueAt(ParamId::fine, "FINE", 1, 1),
                &mode,
                &scan,
                &grain,
                &smooth};
    auto add = [&](SampleEngine e, hba::core::SampleEngineBit bit, visage::Frame& picture) {
        p.place(picture, kCentreX, kPlotTop, kCentreW, kPlotH);
        auto& view = views[static_cast<std::size_t>(e)];
        view.push_back(&picture);
        int n = 0;
        for (auto field : hba::core::kSampleOrder) {
            if (!hba::core::readBy(field, bit))
                continue;
            const auto param = sampleParam(field);
            const auto caption = capsText(std::string(hba::core::kSampleWords[static_cast<std::size_t>(field)]));
            auto& tape = p.valueAt(param, caption.c_str(), n % 2, n / 2);
            view.push_back(&tape);
            ++n;
            if (spec(param).kind == ParamKind::choice || spec(param).whole)
                tape.setGrid([param] {
                    const auto& row = spec(param);
                    std::vector<Tape::GridTick> ticks;
                    for (int i = static_cast<int>(row.min); i <= static_cast<int>(row.max); ++i)
                        ticks.push_back({static_cast<float>(i),
                                         row.choices.empty() ? std::string{}
                                                             : std::string(row.choices[static_cast<std::size_t>(i)])});
                    return ticks;
                });
        }
    };
    add(SampleEngine::granular, hba::core::kGranularBit, p.own<kit::GranularPicture>(ctx, granular(ctx)));
    add(SampleEngine::additive, hba::core::kAdditiveBit, p.own<kit::AdditivePicture>(ctx, additive(ctx)));
    add(SampleEngine::spectral, hba::core::kSpectralBit, p.own<kit::SpectralPicture>(ctx, spectral(ctx)));
    p.onTick = [&ctx, views = std::move(views), previous = -1]() mutable {
        const bool acts = timeActs(ctx);
        const int selected = acts ? choiceOf(ctx, ParamId::engine) : 0;
        const int key = selected;
        if (previous == key)
            return false;
        previous = key;
        for (std::size_t i = 0; i < views.size(); ++i)
            for (auto* item : views[i])
                item->setVisible(i == static_cast<std::size_t>(selected));
        return true;
    };
    p.onTick();
}

} // namespace vn::ui::pictures
