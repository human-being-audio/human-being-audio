// SPDX-License-Identifier: GPL-3.0-or-later
#include "cut_colours.h"
#include "phrase.h"
#include "performance.h"

#include "engine/EngineTelemetry.h"
#include "engine/Forecast.h"

#include <hba/kit/text.h>
#include <lc/slice_envelope.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <unordered_map>

namespace lc::ui {

namespace {

using livecut::engine::ForecastInput;

void hashParams(Key& k, const Params& p) {
    for (const float v : p.values)
        k(static_cast<double>(v));
}
void hashRoutes(Key& k, const ModRoutes& routes) {
    for (const auto& r : routes) {
        k(static_cast<double>(r.source))(static_cast<double>(r.dest))(static_cast<double>(r.amount))(
            static_cast<double>(r.via));
        k(static_cast<double>(r.map.count));
        for (int i = 0; i < r.map.count; ++i) {
            const auto& pt = r.map.points[static_cast<std::size_t>(i)];
            k(static_cast<double>(pt.x))(static_cast<double>(pt.y))(static_cast<double>(pt.tension))(
                static_cast<double>(pt.segment));
        }
    }
}
void hashCurves(Key& k, const ModCurves& curves) {
    for (const auto& c : curves) {
        k(static_cast<double>(c.count));
        for (int i = 0; i < c.count; ++i) {
            const auto& pt = c.points[static_cast<std::size_t>(i)];
            k(static_cast<double>(pt.x))(static_cast<double>(pt.y))(static_cast<double>(pt.tension))(
                static_cast<double>(pt.segment));
        }
    }
}

// The sources the forecast reads as they stand: every one, as the engine reported it (the modulators, Phrase and
// Random are read again at each block's own start by the forecast itself); stopped, the macros where they are.
ModSourceValues standing(const Telemetry& t, const Params& set) {
    if (!t.cutting)
        return restingSources(set);
    ModSourceValues live{};
    for (std::size_t i = 0; i < live.size(); ++i)
        live[i] = static_cast<double>(t.sources[i]);
    return live;
}

// The forecast's inputs for the phrase the engine is cutting, or (stopped) the one that will start where the host
// stands.
ForecastInput inputNow(const Context& ctx) {
    const auto& t = ctx.model.visuals();
    ForecastInput in;
    in.params = ctx.model.setValues();
    in.routes = ctx.model.routesNow();
    in.curves = ctx.model.curvesNow();
    in.live = standing(t, in.params);
    in.sampleRate = std::max(8000.0, t.sampleRate);
    if (t.cutting && t.phrase.bars > 0) {
        in.bar = t.phrase.bar;
        in.startPpq = t.phrase.startPpq;
        in.bpm = t.phrase.bpm;
        in.beatsPerBar = static_cast<double>(t.phrase.beatsPerBar);
        in.startUnits = static_cast<double>(t.phrase.startUnits);
        in.freeSec = t.phrase.freeSec;
        in.origins = livecut::engine::motionOrigins(t.mods, t.phrase.bar);
        in.carry.tapeSpinUp = t.phrase.tapeSpinUp != 0;
        in.carry.loopHeard = t.phrase.loopHeard != 0;
        in.carry.fractureOrdinal = t.phrase.fractureOrdinal;
    } else {
        // Stopped: the phrase that starts when the host plays from here, on the next unit of the grid (as the
        // Cutter starts one).
        in.beatsPerBar = std::max(0.5, t.beatsPerBar);
        const double ppq = std::max(0.0, t.hostPpq);
        in.bar = static_cast<std::int64_t>(std::floor(ppq / in.beatsPerBar + 1.0e-9));
        in.startPpq = static_cast<double>(in.bar) * in.beatsPerBar;
        const int unitsPerBar = kGridUnits[static_cast<std::size_t>(in.params.choice(ParamId::grid))];
        const double units = (ppq - in.startPpq) / in.beatsPerBar * unitsPerBar;
        in.startUnits = std::min(std::ceil(units - 1.0e-6), static_cast<double>(unitsPerBar - 1));
        in.bpm = std::max(20.0, t.bpm);
    }
    return in;
}

bool sameBlock(const PhraseReport& a, int i, const PhraseReport& b) {
    const auto& x = a.blocks[static_cast<std::size_t>(i)];
    const auto& y = b.blocks[static_cast<std::size_t>(i)];
    if (x.start != y.start || x.end != y.end || x.cutCount != y.cutCount || x.kind != y.kind)
        return false;
    for (int c = 0; c < x.cutCount; ++c) {
        const auto& p = a.cuts[static_cast<std::size_t>(x.firstCut + c)];
        const auto& q = b.cuts[static_cast<std::size_t>(y.firstCut + c)];
        if (p.start != q.start || p.units != q.units || p.gate != q.gate || p.amp != q.amp || p.cents != q.cents ||
            p.pan != q.pan)
            return false;
    }
    return true;
}

} // namespace

std::uint64_t Forecaster::key(const Context& ctx) {
    const auto& t = ctx.model.visuals();
    Key k;
    hashParams(k, ctx.model.setValues());
    hashRoutes(k, ctx.model.routesNow());
    hashCurves(k, ctx.model.curvesNow());
    k(t.cutting ? 1.0 : 0.0);
    if (t.cutting) {
        k(static_cast<double>(t.phrase.bar))(t.phrase.startPpq)(t.phrase.bpm)(t.phrase.freeSec)(
            static_cast<double>(t.phrase.serial))(static_cast<double>(t.phrase.beatsPerBar))(
            static_cast<double>(t.phrase.startUnits))(static_cast<double>(t.phrase.fractureOrdinal))(
            static_cast<double>(t.phrase.tapeSpinUp))(static_cast<double>(t.phrase.loopHeard));
        for (const auto& lane : t.mods)
            k(lane.origin.seconds)(lane.origin.cycles);
        for (const auto s : {ModSource::wheel, ModSource::pressure, ModSource::slide})
            k(static_cast<double>(t.sources[static_cast<std::size_t>(s)]));
    } else {
        k(t.hostPpq)(t.bpm)(t.beatsPerBar);
    }
    return k.value();
}

const PhrasePicture& Forecaster::now(const Context& ctx) {
    const auto& t = ctx.model.visuals();
    const auto k = key(ctx);
    if (k == nowKey_ && nowKey_ != 0) {
        // What the engine learns as a planned cut starts (that it started, a reverse, an attack align and the source it
        // moved to) arrives without a new plan: take it on every frame.
        if (now_.live && t.phrase.bar == now_.phrase.bar)
            for (int i = 0; i < std::min<int>(t.phrase.cutCount, now_.phrase.cutCount); ++i) {
                auto& cut = now_.phrase.cuts[static_cast<std::size_t>(i)];
                if (cut.block >= now_.planned)
                    break;
                cut.flags = t.phrase.cuts[static_cast<std::size_t>(i)].flags;
                cut.source = t.phrase.cuts[static_cast<std::size_t>(i)].source;
            }
        return now_;
    }
    nowKey_ = k;
    const auto in = inputNow(ctx);
    const PhraseReport forecast = livecut::engine::forecastPhrase(in, &nowNext_);
    PhrasePicture& p = now_;
    if (!(t.cutting && t.phrase.bars > 0)) {
        p.phrase = forecast;
        p.planned = 0;
        p.live = false;
        p.exact = true;
        return p;
    }
    p.phrase = t.phrase;
    p.planned = t.phrase.blockCount;
    p.live = true;
    // The rest of the phrase as it will cut, where the forecast agrees with everything the engine planned (it does
    // unless a value changed during the phrase: then the engine's blocks alone are drawn, until the next phrase).
    p.exact = forecast.blockCount >= p.planned;
    for (int i = 0; p.exact && i < p.planned; ++i)
        p.exact = sameBlock(t.phrase, i, forecast);
    if (!p.exact)
        return p;
    for (int i = p.planned; i < forecast.blockCount && p.phrase.blockCount < kMaxPhraseBlocks; ++i) {
        const auto& from = forecast.blocks[static_cast<std::size_t>(i)];
        auto block = from;
        block.planned = 0;
        block.firstCut = p.phrase.cutCount;
        block.cutCount = 0;
        for (int c = 0; c < from.cutCount && p.phrase.cutCount < kMaxPhraseCuts; ++c) {
            auto cut = forecast.cuts[static_cast<std::size_t>(from.firstCut + c)];
            cut.block = static_cast<std::uint8_t>(p.phrase.blockCount);
            p.phrase.cuts[p.phrase.cutCount++] = cut;
            ++block.cutCount;
        }
        p.phrase.blocks[p.phrase.blockCount++] = block;
    }
    return p;
}

const PhraseReport& Forecaster::with(const Context& ctx, Procedure procedure, int ahead) {
    const auto& t = ctx.model.visuals();
    auto& slot = with_[static_cast<std::size_t>(procedure)][static_cast<std::size_t>(std::clamp(ahead, 0, 2))];
    Key k;
    k(static_cast<double>(key(ctx)))(static_cast<double>(procedure))(static_cast<double>(ahead));
    if (t.cutting)
        k(static_cast<double>(t.phrase.bar + t.phrase.bars));
    const auto value = k.value();
    if (value == slot.key && slot.key != 0)
        return slot.report;
    slot.key = value;
    ForecastInput in = inputNow(ctx);
    in.params[ParamId::procedure] = static_cast<float>(procedure);
    if (t.cutting && t.phrase.bars > 0) { // from the next phrase line, with what it takes over from this one
        (void)now(ctx);
        in.bar = t.phrase.bar + t.phrase.bars;
        in.startPpq = t.phrase.startPpq + static_cast<double>(t.phrase.bars) * in.beatsPerBar;
        in.startUnits = 0.0;
        in.freeSec += static_cast<double>(t.phrase.bars) * in.beatsPerBar * 60.0 / std::max(in.bpm, 1.0);
        in.carry = nowNext_;
    }
    livecut::engine::PhraseCarry next{};
    PhraseReport report = livecut::engine::forecastPhrase(in, &next);
    for (int a = 0; a < ahead && report.bars > 0; ++a) {
        in.bar += report.bars;
        in.startPpq += static_cast<double>(report.bars) * in.beatsPerBar;
        in.freeSec += static_cast<double>(report.bars) * in.beatsPerBar * 60.0 / std::max(in.bpm, 1.0);
        in.startUnits = 0.0;
        in.carry = next;
        report = livecut::engine::forecastPhrase(in, &next);
    }
    slot.report = report;
    return slot.report;
}

Forecaster& forecaster(const Context& ctx) {
    // One per editor (its context), made on first use, gone with it.
    if (!ctx.forecast)
        ctx.forecast = std::make_shared<Forecaster>();
    return *ctx.forecast;
}

float inputAt(const Telemetry& t, const PhraseReport& phrase, double units) {
    if (!t.cutting || t.phrase.bar != phrase.bar || units > t.position + 1.0e-6 ||
        units < static_cast<double>(phrase.startUnits))
        return -1.0f;
    const int bin = livecut::engine::PhraseWaves::binOf(units, phrase.unitsPerBar);
    if (bin < 0)
        return -1.0f;
    return t.inputWave[static_cast<std::size_t>(bin)];
}

std::optional<int> cutAt(const PhraseReport& phrase, double units) {
    for (int i = 0; i < phrase.cutCount; ++i) {
        const auto& c = phrase.cuts[static_cast<std::size_t>(i)];
        if (units >= static_cast<double>(c.start) && units < static_cast<double>(c.start + c.units))
            return i;
    }
    return std::nullopt;
}

std::string describeCut(const PhraseReport& phrase, int index) {
    const auto& c = phrase.cuts[static_cast<std::size_t>(index)];
    const auto& b = phrase.blocks[std::min<std::size_t>(c.block, kMaxPhraseBlocks - 1)];
    const int upb = std::max<int>(1, phrase.unitsPerBar);
    std::string s = blockLabel(phrase, c.block);
    if (b.cutCount > 1)
        s += ", " + std::to_string(c.repeat + 1) + " of " + std::to_string(b.cutCount);
    const double bar = std::floor(static_cast<double>(c.source) / upb);
    const double beat =
        (static_cast<double>(c.source) - bar * upb) / upb * static_cast<double>(phrase.beatsPerBar) + 1.0;
    char buf[160];
    const int pan = static_cast<int>(std::lround(static_cast<double>(c.pan) * 100.0));
    const std::string panText = pan == 0 ? std::string("C") : std::to_string(std::abs(pan)) + (pan < 0 ? "L" : "R");
    std::snprintf(buf, sizeof buf, ": %s bar %lld beat %.2f, %.0f%%, %s",
                  (c.flags & kCutLive) != 0 ? "plays" : "replays",
                  static_cast<long long>(phrase.bar + static_cast<std::int64_t>(bar) + 1), beat,
                  100.0 * static_cast<double>(c.amp), panText.c_str());
    s += buf;
    if (std::abs(c.cents) >= 5.0f) {
        std::snprintf(buf, sizeof buf, ", %+.1f st", static_cast<double>(c.cents) / 100.0);
        s += buf;
    }
    if (c.gate < 0.999f) {
        std::snprintf(buf, sizeof buf, ", gate %.0f%%", 100.0 * static_cast<double>(c.gate));
        s += buf;
    }
    if ((c.flags & kCutReversed) != 0)
        s += ", reversed";
    return s;
}

std::string blockLabel(const PhraseReport& phrase, int block) {
    const auto& b = phrase.blocks[static_cast<std::size_t>(block)];
    std::string name(kBlockKindNames[static_cast<std::size_t>(
        std::min(static_cast<int>(b.kind), static_cast<int>(BlockKind::count) - 1))]);
    if (b.cutCount > 1 && b.kind != BlockKind::track && b.kind != BlockKind::grain)
        name += " \xc3\x97" + std::to_string(b.cutCount);
    if (b.cutCount > 0) { // a pitch the block ends on
        const auto& last = phrase.cuts[static_cast<std::size_t>(b.firstCut + b.cutCount - 1)];
        const int st = static_cast<int>(std::lround(static_cast<double>(last.cents) / 100.0));
        if (st != 0 && (b.kind == BlockKind::ratchet || b.kind == BlockKind::rush))
            name += (st > 0 ? " +" : " ") + std::to_string(st) + " st";
    }
    return name;
}

void drawPhrase(visage::Canvas& canvas, const Context& ctx, const PhraseLayout& L, const PhrasePicture& picture,
                const PhraseStyle& style) {
    const auto& phrase = picture.phrase;
    const auto& theme = ctx.theme;
    const auto& t = ctx.model.visuals();
    const float a = style.presence;
    const float one = std::max(1.0f, ctx.px(1.0f));
    const int upb = std::max<int>(1, phrase.unitsPerBar);
    const int bars = std::max<int>(1, phrase.bars);
    const double beatsPerBar = std::max(0.5, static_cast<double>(phrase.beatsPerBar));
    const double unitsPerBeat = static_cast<double>(upb) / beatsPerBar;
    const float laneBottom = L.y + L.h;

    const bool performance = fourBarGrid(ctx) && L.inH > 0;
    if (style.ruler && !performance) {
        for (int bar = 0; bar <= bars; ++bar) {
            const float x = L.unitX(static_cast<double>(bar * upb));
            vline(canvas, x, L.y, L.h, one, theme.inkA(0.20f * a));
            if (L.inH > 0.0f)
                vline(canvas, x, L.inY, L.inH, one, theme.inkA(0.14f * a));
            if (bar < bars) {
                caps(canvas, ctx, std::to_string(phrase.bar + bar + 1), x + ctx.px(5.0f), L.y - ctx.px(15.0f),
                     ctx.px(12.0f), 0.42f * a, 8.5f);
                for (double beat = 1.0; beat < beatsPerBar - 1.0e-9; beat += 1.0) {
                    const float bx = L.unitX(static_cast<double>(bar * upb) + beat * unitsPerBeat);
                    vline(canvas, bx, L.y, L.h, one, theme.inkA(0.07f * a));
                }
            }
        }
        hline(canvas, L.x, laneBottom, L.w, one, theme.inkA(0.10f * a));
    }

    // The input heard so far this phrase, and the slices the cuts read from it.
    if (L.inH > 0.0f && style.waves && picture.live) {
        const float mid = L.inY + L.inH * 0.5f;
        const int columns = static_cast<int>(L.w);
        canvas.setColor(theme.inkA(0.34f * a));
        for (int c = 0; c < columns; ++c) {
            const double u = L.xUnit(L.x + static_cast<float>(c));
            const float level = inputAt(t, phrase, u);
            if (level < 0.0f)
                continue;
            const float h = std::max(one, std::min(1.0f, level) * L.inH * 0.92f);
            canvas.rectangle(L.x + static_cast<float>(c), mid - h * 0.5f, one, h);
        }
    }

    if (performance) {
        drawPerformance(canvas, ctx, L, picture);
        return;
    }
    const double recorded = picture.live ? t.position : -1.0;
    const auto current = style.playhead >= 0.0 ? cutAt(phrase, style.playhead) : std::nullopt;

    for (int bi = 0; bi < phrase.blockCount; ++bi) {
        const auto& block = phrase.blocks[static_cast<std::size_t>(bi)];
        const bool forecast = bi >= picture.planned;
        const float bx0 = L.unitX(static_cast<double>(block.start)), bx1 = L.unitX(static_cast<double>(block.end));
        canvas.setColor(theme.inkA((bi % 2 == 0 ? 0.035f : 0.06f) * a * (forecast ? 0.6f : 1.0f)));
        canvas.rectangle(bx0, L.y, std::max(one, bx1 - bx0), L.h);
        if (style.labels && block.cutCount > 0) { // its name, or its kind alone, where either fits
            std::string label = blockLabel(phrase, bi);
            const float room = bx1 - bx0 - ctx.px(8.0f);
            if (hba::kit::capsWidth(ctx, label, 8.0f) > room)
                label = std::string(kBlockKindNames[std::min<std::size_t>(static_cast<std::size_t>(block.kind),
                                                                          kBlockKindNames.size() - 1)]);
            if (hba::kit::capsWidth(ctx, label, 8.0f) <= room)
                caps(canvas, ctx, label, bx0 + ctx.px(4.0f), L.y + ctx.px(3.0f), ctx.px(12.0f),
                     (forecast ? 0.58f : 0.84f) * a, 8.0f, visage::Font::kLeft, room,
                     block.cutCount > 1 ? tint(blockFamily(block.kind)) : theme.ink);
        }
        for (int ci = 0; ci < block.cutCount; ++ci) {
            const int index = block.firstCut + ci;
            const auto& cut = phrase.cuts[static_cast<std::size_t>(index)];
            const float x0 = L.unitX(static_cast<double>(cut.start));
            const float x1 = L.unitX(static_cast<double>(cut.start + cut.units));
            const float xg = L.unitX(static_cast<double>(cut.start + cut.units * std::clamp(cut.gate, 0.0f, 1.0f)));
            const float gap = std::min(ctx.px(1.5f), (x1 - x0) * 0.2f);
            const bool live = (cut.flags & kCutLive) != 0;
            const bool isCurrent = current && *current == index;
            // Height: the cut's gain (1 fills the lane's card height).
            const float cardTop = L.y + ctx.px(17.0f), cardH = L.h - ctx.px(21.0f);
            const float gain = std::clamp(cut.amp, 0.0f, 1.25f) / 1.25f;
            const float h = std::max(ctx.px(3.0f), cardH * gain);
            const float mid = cardTop + cardH * 0.5f;
            const auto family = (cut.flags & kCutReversed) != 0 ? Family::reverse : blockFamily(block.kind);
            const unsigned colour = live ? theme.ink : tint(family);
            // A cut still to come (a forecast, or planned and not yet heard) is drawn as an outline.
            const bool ahead = forecast || (picture.live && static_cast<double>(cut.start) > recorded + 1.0e-6);
            const float strength = (forecast ? 0.42f : (isCurrent ? 1.0f : 0.8f)) * a;
            // The sounding part, and the gated rest as a hairline.
            const float w = std::max(one, xg - x0 - gap);
            const float fill = style.solid ? (live ? 0.34f : 0.5f) : (ahead ? 0.0f : 0.12f);
            canvas.setColor(hba::ui::colour::withAlpha(colour, fill * strength));
            canvas.rectangle(x0 + gap * 0.5f, mid - h * 0.5f, w, h);
            canvas.setColor(hba::ui::colour::withAlpha(colour, (ahead ? 0.5f : 0.7f) * strength));
            canvas.rectangle(x0 + gap * 0.5f, mid - h * 0.5f, one, h);
            if (ahead && !style.solid) {
                canvas.setColor(hba::ui::colour::withAlpha(colour, 0.32f * strength));
                canvas.rectangle(x0 + gap * 0.5f, mid - h * 0.5f, w, one);
                canvas.rectangle(x0 + gap * 0.5f, mid + h * 0.5f - one, w, one);
            }
            if (xg < x1 - gap) {
                canvas.setColor(theme.inkA(0.16f * a));
                canvas.rectangle(xg, mid, x1 - gap * 0.5f - xg, one);
            }
            // Inside: the stretch of input it replays, read at its rate from its source (heard ones only), tapered by
            // the slice envelope so Attack/Release visibly shape the waveform on the stage.
            if (style.waves && !forecast && recorded >= 0.0) {
                const int columns = static_cast<int>(std::max(0.0f, w - one));
                const double units =
                    static_cast<double>(cut.units) * std::clamp(static_cast<double>(cut.gate), 0.0, 1.0);
                const bool reversed = (cut.flags & kCutReversed) != 0;
                const bool transformed = (cut.flags & (kCutReversed | kCutAligned)) != 0;
                const auto& blk = phrase.blocks[std::min<std::size_t>(cut.block, kMaxPhraseBlocks - 1)];
                const bool noFadeBlock =
                    blk.kind == BlockKind::track || blk.kind == BlockKind::rush || blk.kind == BlockKind::loop ||
                    (blk.reader == 2 && choiceOf(ctx, ParamId::tapeLayout) == static_cast<int>(TapeLayout::stops));
                const double sr = std::max(8000.0, t.sampleRate);
                const double secPerUnit = (60.0 / std::max(20.0, phrase.bpm)) * beatsPerBar / static_cast<double>(upb);
                const int cutFrames = std::max(1, static_cast<int>(std::lround(units * secPerUnit * sr)));
                const auto played = ctx.model.playedParams();
                const int declickF = std::max(0, static_cast<int>(std::lround(played[ParamId::declick] * 0.001 * sr)));
                const int attackF =
                    std::max(0, static_cast<int>(std::lround(played[ParamId::sliceAttack] * 0.001 * sr)));
                const int releaseF =
                    std::max(0, static_cast<int>(std::lround(played[ParamId::sliceRelease] * 0.001 * sr)));
                const bool fracture = blk.reader != 0;
                const int effAttackF =
                    noFadeBlock ? 0 : (transformed || fracture ? std::max(attackF, declickF) : attackF);
                const int effReleaseF =
                    noFadeBlock
                        ? 0
                        : ((transformed || fracture || cut.gate < 0.999f) ? std::max(releaseF, declickF) : releaseF);
                const auto curve = static_cast<lc::SliceCurve>(
                    std::clamp(static_cast<int>(std::lround(played[ParamId::sliceCurve])), 0, 2));
                const bool applyEnv = effAttackF > 0 || effReleaseF > 0;
                canvas.setColor(hba::ui::colour::withAlpha(colour, 0.85f * strength));
                for (int c = 0; c < columns; ++c) {
                    const double frac = static_cast<double>(c) / std::max(1.0, static_cast<double>(w));
                    const double into = units * frac;
                    if (static_cast<double>(cut.start) + into > recorded)
                        break;
                    const double read = static_cast<double>(cut.rate) * (reversed ? units - into : into);
                    const float level = inputAt(t, phrase, static_cast<double>(cut.source) + read);
                    if (level < 0.0f)
                        continue;
                    float env = 1.0f;
                    if (applyEnv) {
                        const int pos =
                            std::clamp(static_cast<int>(std::lround(frac * (cutFrames - 1))), 0, cutFrames - 1);
                        env = lc::sliceEnvelope(pos, effAttackF, effReleaseF, cutFrames, curve);
                    }
                    const float lh = std::max(one, std::min(1.0f, level * env) * h * 0.92f);
                    canvas.rectangle(x0 + gap * 0.5f + one + static_cast<float>(c), mid - lh * 0.5f, one, lh);
                }
            }
            const int st10 = static_cast<int>(std::lround(static_cast<double>(cut.cents) / 10.0));
            if (st10 != 0 && x1 - x0 > ctx.px(22.0f)) {
                char buf[16];
                std::snprintf(buf, sizeof buf, "%+.1f", static_cast<double>(cut.cents) / 100.0);
                text(canvas, ctx, buf, x0 + ctx.px(2.0f), mid + h * 0.5f + ctx.px(1.0f), x1 - x0, ctx.px(12.0f), 8.5f,
                     0.5f * a);
            }
            // Its pan: a tick on its top edge, left of centre for left.
            if (cut.pan != 0.0f && x1 - x0 > ctx.px(8.0f)) {
                const float px = x0 + (x1 - x0) * (0.5f + 0.45f * std::clamp(cut.pan, -1.0f, 1.0f));
                canvas.setColor(hba::ui::colour::withAlpha(colour, 0.9f * strength));
                canvas.rectangle(px - one, mid - h * 0.5f - ctx.px(3.0f), 2.0f * one, ctx.px(3.0f));
            }
            if (style.threads && L.inH > 0.0f && !live && !forecast) {
                const float sx = L.unitX(static_cast<double>(cut.source));
                canvas.setColor(tint(family, (isCurrent ? 0.75f : 0.32f) * a));
                visage::Path path;
                path.moveTo(x0 + gap * 0.5f, laneBottom);
                path.lineTo(sx, L.inY);
                canvas.stroke(path, 0.0f, 0.0f, canvas.width(), canvas.height(), isCurrent ? 1.5f * one : one);
            }
            if (isCurrent) {
                canvas.setColor(theme.accentA(0.9f * a));
                canvas.rectangle(x0 + gap * 0.5f, mid + h * 0.5f + ctx.px(2.0f), w, ctx.px(2.0f));
            }
        }
    }

    if (L.inH > 0.0f) {
        for (int i = 0; i < phrase.cutCount; ++i) {
            const auto& cut = phrase.cuts[static_cast<std::size_t>(i)];
            if ((cut.flags & kCutLive) != 0 || cut.block >= picture.planned)
                continue;
            const double span = static_cast<double>(cut.units * cut.gate * cut.rate);
            const float sx0 = L.unitX(static_cast<double>(cut.source));
            const float sx1 = L.unitX(static_cast<double>(cut.source) + span);
            const auto family =
                (cut.flags & kCutReversed) != 0 ? Family::reverse : blockFamily(phrase.blocks[cut.block].kind);
            canvas.setColor(tint(family, 0.07f * a));
            canvas.rectangle(sx0, L.inY, std::max(one, sx1 - sx0), L.inH);
            canvas.setColor(tint(family, 0.45f * a));
            canvas.rectangle(sx0, L.inY, one, L.inH);
        }
    }

    if (style.playhead >= 0.0) {
        const float x = L.unitX(style.playhead);
        canvas.setColor(theme.accent);
        canvas.rectangle(x - one * 0.5f, L.y - ctx.px(4.0f), one * 1.5f,
                         (L.inH > 0.0f ? L.inY + L.inH : laneBottom) - L.y + ctx.px(4.0f));
    }
}

} // namespace lc::ui
