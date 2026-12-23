// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Bouncer.h"

#include <hba/core/note_name.h>
#include <hba/core/smf.h>
#include <hba/dsp/ballistic.h>
#include <hba/host/preset_bank.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace rc {

std::vector<float> renderBounce(const BounceRequest& req, const std::function<bool()>& cancelled) {
    const double sr = std::clamp(req.sampleRate, 22050.0, 192000.0);
    const double bpm = std::clamp(req.bpm, kMinBpm, kMaxBpm);
    const double spanBeats = resolvedSpanBeats(req.params.choice(ParamId::span));
    const double phraseSec = std::max(0.08, spanBeats * 60.0 / bpm);
    const int phraseFrames = static_cast<int>(std::llround(phraseSec * sr));

    Engine engine;
    engine.prepare(sr, 256);
    engine.setRoutes(req.routes);
    engine.setModCurves(req.curves);
    if (req.userSample.valid())
        engine.setUserSample(req.userSample);
    if (req.frozenLive.valid())
        engine.restoreFrozenLiveSample(req.frozenLive);

    Params p = req.params;
    p[ParamId::trigger] = static_cast<float>(TriggerMode::perform);
    p[ParamId::latch] = 0.0f;
    p[ParamId::mix] = 1.0f;
    p[ParamId::dryDuck] = 0.0f;
    // If Live-only with no frozen live hit captured, fall back cleanly to Auto so bounce always sounds.
    if (static_cast<SourceMode>(p.choice(ParamId::source)) == SourceMode::live && !req.frozenLive.valid())
        p[ParamId::source] = static_cast<float>(SourceMode::automatic);

    const double tailSec = std::min(kBounceMaxTailSeconds, engine.releaseSeconds(p, req.routes));
    const int tailFrames = static_cast<int>(std::llround(tailSec * sr));
    const int totalFrames = phraseFrames + tailFrames;

    std::vector<float> interleaved(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    std::vector<float> blockL(256, 0.0f);
    std::vector<float> blockR(256, 0.0f);

    double ppq = 0.0;
    const double beatsPerSample = bpm / 60.0 / sr;
    int done = 0;
    while (done < totalFrames) {
        if (cancelled())
            return {};
        const int n = std::min(256, totalFrames - done);
        std::fill_n(blockL.data(), n, 0.0f);
        std::fill_n(blockR.data(), n, 0.0f);
        // Trigger fire on first block only so the phrase runs one exact Beat-1-locked span then rings out.
        p[ParamId::fire] = (done == 0) ? 1.0f : 0.0f;
        engine.process(p, Transport{bpm, ppq, true}, blockL.data(), blockR.data(), n);
        for (int i = 0; i < n; ++i) {
            const auto outIdx = static_cast<std::size_t>(done + i) * 2u;
            interleaved[outIdx] = blockL[static_cast<std::size_t>(i)];
            interleaved[outIdx + 1u] = blockR[static_cast<std::size_t>(i)];
        }
        done += n;
        ppq += beatsPerSample * static_cast<double>(n);
    }

    // Trim trailing silence below -72 dBFS (always preserving at least the exact Beat-1 phrase length).
    int keep = phraseFrames;
    for (int i = totalFrames - 1; i >= phraseFrames; --i) {
        const float l = std::abs(interleaved[static_cast<std::size_t>(i) * 2u]);
        const float r = std::abs(interleaved[static_cast<std::size_t>(i) * 2u + 1u]);
        if (std::max(l, r) > 2.5e-4f) {
            keep = std::min(totalFrames, i + static_cast<int>(0.015 * sr));
            break;
        }
    }
    interleaved.resize(static_cast<std::size_t>(keep) * 2u);

    const int fadeFrames = std::min(keep, static_cast<int>(std::llround(kBounceEndFadeSeconds * sr)));
    for (int i = 0; i < fadeFrames; ++i) {
        const double gain = 0.5 * (1.0 + std::cos(3.14159265358979323846 * (i + 1) / static_cast<double>(fadeFrames)));
        const auto frame = static_cast<std::size_t>(keep - fadeFrames + i);
        interleaved[frame * 2u] = static_cast<float>(interleaved[frame * 2u] * gain);
        interleaved[frame * 2u + 1u] = static_cast<float>(interleaved[frame * 2u + 1u] * gain);
    }
    return interleaved;
}

juce::File Bouncer::directory() { return hba::host::studioUserDirectory("Hitglide", "Bounces"); }

Bouncer::Bouncer()
    : worker_("Hitglide bounce", [](const BounceRequest& req, const hba::host::RenderCancel& cancel) {
          return renderBounce(req, [&cancel] { return cancel.requested(); });
      }) {}

bool Bouncer::startWav(const BounceRequest& request, std::uint64_t key) {
    const int note = static_cast<int>(std::lround(request.params[ParamId::targetNote]));
    const std::string stem = (request.presetName.empty() ? std::string("Hitglide") : request.presetName) + "_" +
                             hba::core::midiNoteName(note, false) + "_" +
                             std::to_string(static_cast<int>(std::lround(request.bpm))) + "bpm";
    const auto safe = juce::File::createLegalFileName(juce::String::fromUTF8(stem.c_str()));
    const auto name = safe + "_" + juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S") + ".wav";
    if (!worker_.start(request, directory_.getChildFile(name), juce::roundToInt(request.sampleRate)))
        return false;
    key_ = key;
    return true;
}

juce::File Bouncer::writeMidiClip(const Params& params, double bpm, const std::string& presetName) {
    constexpr std::uint16_t kPpq = 480u;
    const double safeBpm = std::clamp(bpm, kMinBpm, kMaxBpm);
    const double spanBeats = resolvedSpanBeats(params.choice(ParamId::span));
    const double durSec = std::max(0.05, spanBeats * 60.0 / safeBpm);
    constexpr double kSimSr = 48000.0;
    const auto durFrames = std::max<std::int64_t>(128, static_cast<std::int64_t>(std::llround(durSec * kSimSr)));

    hba::dsp::BallisticSolver solver;
    solver.prepare(kSimSr);
    const auto bp = params.ballisticParams(safeBpm);
    solver.launch(durFrames, bp);

    const auto note =
        static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(params[ParamId::targetNote])), 24, 84));
    const double dyn = static_cast<double>(params[ParamId::dynamics]);
    const auto endTick = static_cast<std::uint32_t>(std::max<std::int64_t>(1, std::llround(spanBeats * kPpq)));

    std::vector<std::pair<std::uint32_t, std::uint8_t>> hits;
    hits.reserve(256);
    for (std::int64_t f = 0; f < durFrames && solver.active(); ++f) {
        const auto st = solver.step(bp);
        if (st.triggered) {
            const double u = (static_cast<double>(f) + st.triggerFrac) / static_cast<double>(durFrames);
            const auto tick = static_cast<std::uint32_t>(std::clamp<std::int64_t>(
                std::llround(u * static_cast<double>(endTick)), 0, static_cast<std::int64_t>(endTick) - 1));
            const double g = ballisticDynamicsGain(u, dyn);
            const auto vel = static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(104.0 * g)), 20, 127));
            if (hits.empty() || tick > hits.back().first)
                hits.emplace_back(tick, vel);
        }
    }

    std::vector<hba::core::SmfEvent> events;
    events.reserve(hits.size() * 2u + 2u);
    for (std::size_t i = 0; i < hits.size(); ++i) {
        const std::uint32_t start = hits[i].first;
        const std::uint32_t nextStart = (i + 1u < hits.size()) ? hits[i + 1u].first : endTick;
        const std::uint32_t gate = std::max<std::uint32_t>(1u, std::min<std::uint32_t>(nextStart - start, 60u));
        const std::uint32_t off = std::min<std::uint32_t>(endTick, start + gate);
        events.push_back(hba::core::SmfEvent::msg(start, 1, 0x90u, note, hits[i].second));
        events.push_back(hba::core::SmfEvent::msg(off, 0, 0x80u, note, 0u));
    }

    const std::string stem = (presetName.empty() ? std::string("Hitglide") : presetName) + "_" +
                             hba::core::midiNoteName(note, false) + "_" + std::to_string(hits.size()) + "hits.mid";
    const auto safe = juce::File::createLegalFileName(juce::String::fromUTF8(stem.c_str()));
    const auto bytes = hba::core::encodeSmf(
        std::array{hba::core::SmfTrack{presetName.empty() ? "Hitglide" : presetName, std::move(events)}}, kPpq, safeBpm,
        endTick);
    return hba::host::writeTempMidiFile("Hitglide", safe, bytes);
}

} // namespace rc
