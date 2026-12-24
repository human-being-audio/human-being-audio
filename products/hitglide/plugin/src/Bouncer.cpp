// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Bouncer.h"

#include <hba/core/note_name.h>
#include <hba/core/smf.h>
#include <hba/dsp/ballistic.h>
#include <hba/host/preset_bank.h>
#include <hba/host/stereo_bounce.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace rc {

constexpr int kMinBounceRate = 22050;

namespace {
// Readies `engine` for the phrase and returns the settings either file plays.
Params preparePhrase(Engine& engine, const BounceRequest& req, double sampleRate, int blockSize) {
    engine.prepare(sampleRate, blockSize);
    engine.setRoutes(req.routes);
    engine.setModCurves(req.curves);
    engine.setModWheel(req.wheel);
    if (req.userSample.valid())
        engine.setUserSample(req.userSample);
    if (req.frozenLive.valid())
        engine.restoreFrozenLiveSample(req.frozenLive);

    Params p = req.params;
    // The file starts on the beat. Perform would shorten two bars to the next bar line.
    // A MIDI trigger without a held note runs the full span once and honours the release.
    p[ParamId::trigger] = static_cast<float>(TriggerMode::midi);
    p[ParamId::latch] = 0.0f;
    p[ParamId::mix] = 1.0f;
    p[ParamId::dryDuck] = 0.0f;
    // If Live-only with no frozen live hit captured, fall back cleanly to Auto so bounce always sounds.
    if (static_cast<SourceMode>(p.choice(ParamId::source)) == SourceMode::live && !req.frozenLive.valid())
        p[ParamId::source] = static_cast<float>(SourceMode::automatic);
    return p;
}
} // namespace

std::vector<float> renderBounce(const BounceRequest& req, const std::function<bool()>& cancelled) {
    const hba::host::StereoBounce wav(req.sampleRate, req.bpm, kMinBounceRate);
    const double sr = wav.sampleRate;
    const double spanBeats = resolvedSpanBeats(req.params.choice(ParamId::span));
    const double phraseSec = std::max(0.05, spanBeats * 60.0 / wav.bpm);
    const int phraseFrames = static_cast<int>(std::llround(phraseSec * sr));

    Engine engine;
    Params p = preparePhrase(engine, req, sr, wav.blockSize);

    const double tailSec = std::min(kBounceMaxTailSeconds, engine.releaseSeconds(p, req.routes));
    const int tailFrames = static_cast<int>(std::llround(tailSec * sr));
    const int totalFrames = phraseFrames + tailFrames;

    auto interleaved = wav.render(totalFrames, cancelled, [&](hba::host::BounceBlock& block) {
        if (block.start < phraseFrames)
            block.frames = std::min(block.frames, phraseFrames - block.start);
        std::fill_n(block.left, block.frames, 0.f);
        std::fill_n(block.right, block.frames, 0.f);
        // Stutter needs a gate for the whole phrase.
        p[ParamId::fire] = block.start < phraseFrames ? 1.f : 0.f;
        engine.process(p, Transport{wav.bpm, block.ppq, true}, block.left, block.right, block.frames);
    });
    if (interleaved.empty())
        return {};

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

    wav.fadeOut(interleaved, kBounceEndFadeSeconds);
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
    if (!worker_.start(request, directory_.getChildFile(name),
                       hba::host::StereoBounce::rate(request.sampleRate, kMinBounceRate)))
        return false;
    key_ = key;
    return true;
}

juce::File Bouncer::writeMidiClip(const BounceRequest& req) {
    constexpr std::uint16_t kPpq = 480u;
    constexpr double kSampleRate = 48000.0;
    // Short enough to hold one hit at the solver's fastest, 4 kHz: a block reports its last.
    constexpr int kBlock = Engine::kControlInterval;
    const double bpm = std::clamp(req.bpm, kMinBpm, kMaxBpm);
    const double spanBeats = resolvedSpanBeats(req.params.choice(ParamId::span));
    const double beatsPerSample = bpm / 60.0 / kSampleRate;
    const auto endTick = static_cast<std::uint32_t>(std::max<std::int64_t>(1, std::llround(spanBeats * kPpq)));

    struct Note {
        std::uint32_t tick;
        std::uint8_t note, velocity;
    };
    std::vector<Note> hits;
    hits.reserve(256);
    Engine engine;
    Params p = preparePhrase(engine, req, kSampleRate, kBlock);
    p[ParamId::fire] = 1.0f;
    std::array<float, kBlock> left{}, right{};
    for (int at = 0; at * beatsPerSample < spanBeats; at += kBlock) {
        const int fired = engine.telemetry().phraseHit.count;
        left.fill(0.0f);
        right.fill(0.0f);
        engine.process(p, Transport{bpm, at * beatsPerSample, true}, left.data(), right.data(), kBlock);
        const PhraseHit& hit = engine.telemetry().phraseHit;
        if (hit.count == fired)
            continue;
        const auto tick = static_cast<std::uint32_t>(std::clamp<std::int64_t>(
            std::llround((at + hit.offset) * beatsPerSample * kPpq), 0, static_cast<std::int64_t>(endTick) - 1));
        if (hits.empty() || tick > hits.back().tick)
            hits.push_back(
                {tick, static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(hit.note)), 24, 84)),
                 static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(104.0f * hit.gain)), 20, 127))});
    }

    std::vector<hba::core::SmfEvent> events;
    events.reserve(hits.size() * 2u + 2u);
    for (std::size_t i = 0; i < hits.size(); ++i) {
        const std::uint32_t start = hits[i].tick;
        const std::uint32_t nextStart = (i + 1u < hits.size()) ? hits[i + 1u].tick : endTick;
        const std::uint32_t gate = std::max<std::uint32_t>(1u, std::min<std::uint32_t>(nextStart - start, 60u));
        const std::uint32_t off = std::min<std::uint32_t>(endTick, start + gate);
        events.push_back(hba::core::SmfEvent::msg(start, 1, 0x90u, hits[i].note, hits[i].velocity));
        events.push_back(hba::core::SmfEvent::msg(off, 0, 0x80u, hits[i].note, 0u));
    }

    const std::string title = req.presetName.empty() ? "Hitglide" : req.presetName;
    const int note = static_cast<int>(std::lround(req.params[ParamId::targetNote]));
    const std::string stem =
        title + "_" + hba::core::midiNoteName(note, false) + "_" + std::to_string(hits.size()) + "hits.mid";
    const auto safe = juce::File::createLegalFileName(juce::String::fromUTF8(stem.c_str()));
    const auto bytes =
        hba::core::encodeSmf(std::array{hba::core::SmfTrack{title, std::move(events)}}, kPpq, bpm, endTick);
    return hba::host::writeTempMidiFile("Hitglide", safe, bytes);
}

} // namespace rc
