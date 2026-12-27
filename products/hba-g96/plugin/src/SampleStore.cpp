// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "SampleStore.h"

#include <hba/host/audio_file_loader.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace ts {

namespace {
const juce::Identifier kSamplePcmProp{"HBAG96SamplePcm"};
const juce::Identifier kSampleNameProp{"HBAG96SampleName"};
const juce::Identifier kSampleRateProp{"HBAG96SampleRate"};

constexpr double kMaxImportSeconds = 24.0;
constexpr std::size_t kMinImportFrames = 256u;
// Stored session PCM is bounded cleanly to ~48 kHz * 16 s (~3 MB stereo int16) to guard against forged sessions.
constexpr std::size_t kMaxStoredFrames = 768000u;

bool decodeSafeBase64(const juce::String& encoded, juce::MemoryBlock& out) {
    constexpr std::size_t kMinBytes = kMinImportFrames * 2u * sizeof(std::int16_t);
    constexpr std::size_t kMaxBytes = kMaxStoredFrames * 2u * sizeof(std::int16_t);
    const int dot = encoded.indexOfChar('.');
    if (dot < 1 || dot > 8)
        return false;
    const auto prefix = encoded.substring(0, dot);
    if (!prefix.containsOnly("0123456789"))
        return false;
    const auto declared = static_cast<std::size_t>(prefix.getLargeIntValue());
    if (declared < kMinBytes || declared > kMaxBytes || (declared % (2u * sizeof(std::int16_t))) != 0u)
        return false;
    return out.fromBase64Encoding(encoded);
}
} // namespace

SampleStore::SampleStore(juce::AudioProcessorValueTreeState& state, Engine& engine) : state_(state), engine_(engine) {}

bool SampleStore::importFile(const juce::File& file, std::string* error) {
    auto loaded = hba::host::loadAudioFile(
        file, {.maxSeconds = kMaxImportSeconds, .maxFrames = static_cast<std::int64_t>(kMaxStoredFrames)});
    const auto name = file.getFileName().toStdString();
    if (loaded.ok() && loaded.audio.sampleRate > kMaxSourceRate)
        loaded.error = name + " has a sample rate above 384 kHz; HBA-G96 loads files from 8 kHz to 384 kHz.";
    else if (loaded.ok() && loaded.audio.frames() < kMinImportFrames)
        loaded.error = name + " is too short to load.";
    if (!loaded.ok()) {
        if (error != nullptr)
            *error = loaded.error;
        return false;
    }

    const auto bounded = [](const std::vector<float>& in) {
        std::vector<float> out(in.size());
        std::ranges::transform(in, out.begin(), [](float x) { return std::clamp(x, -4.0f, 4.0f); });
        return out;
    };
    return loadRawPcm(loaded.audio.name, loaded.audio.sampleRate, bounded(loaded.audio.channels[0]),
                      bounded(loaded.audio.channels[1]), true);
}

bool SampleStore::loadRawPcm(std::string name, double sampleRate, const std::vector<float>& left,
                             const std::vector<float>& right, bool switchSource, bool writeState) {
    {
        const std::lock_guard<std::mutex> lock(loadMutex_);
        if (!load(std::move(name), sampleRate, left, right, writeState))
            return false;
    }
    if (switchSource) {
        if (auto* p = state_.getParameter(std::string(spec(ParamId::source).key))) {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(SourceKind::userSample)));
            p->endChangeGesture();
        }
    }
    return true;
}

bool SampleStore::load(std::string name, double sampleRate, const std::vector<float>& left,
                       const std::vector<float>& right, bool writeState) {
    const std::size_t n = std::min({left.size(), right.size(), kMaxStoredFrames});
    if (n < kMinImportFrames || !std::isfinite(sampleRate) || sampleRate < kMinSourceRate)
        return false;

    Terrain analyzed;
    analyzed.name = name.empty() ? "User Sample" : std::move(name);
    analyzed.sampleRate = std::clamp(sampleRate, kMinSourceRate, kMaxSourceRate);
    analyzed.sourceKind = SourceKind::userSample;
    analyzed.isUserSample = true;
    analyzed.left.assign(left.begin(), left.begin() + static_cast<std::ptrdiff_t>(n));
    analyzed.right.assign(right.begin(), right.begin() + static_cast<std::ptrdiff_t>(n));

    // Gentle peak-safe normalization so quiet field recordings and loud mastered loops play consistently.
    if (writeState) {
        float peak = 0.0f;
        for (std::size_t i = 0u; i < n; ++i)
            peak = std::max({peak, std::abs(analyzed.left[i]), std::abs(analyzed.right[i])});
        if (peak > 1.0e-4f) {
            const float g = 0.88f / peak;
            for (std::size_t i = 0u; i < n; ++i) {
                analyzed.left[i] *= g;
                analyzed.right[i] *= g;
            }
        }
    }

    const std::uint64_t nextGen = generation_.load(std::memory_order_relaxed) + 1u;
    analyzeTerrain(analyzed, nextGen);
    if (writeState)
        writeToState(analyzed);
    publishTerrain(std::move(analyzed));
    return true;
}

void SampleStore::unload() {
    Terrain empty{};
    empty.generation = generation_.load(std::memory_order_relaxed) + 1u;
    publishTerrain(std::move(empty));
}

void SampleStore::clear() {
    const std::lock_guard<std::mutex> lock(loadMutex_);
    unload();
    state_.state.removeProperty(kSamplePcmProp, nullptr);
    state_.state.removeProperty(kSampleNameProp, nullptr);
    state_.state.removeProperty(kSampleRateProp, nullptr);
}

bool SampleStore::hasSample() const {
    const auto snap = uiTerrainSnapshot();
    return snap && snap->valid() && snap->isUserSample;
}

std::string SampleStore::name() const {
    const auto snap = uiTerrainSnapshot();
    return snap ? snap->name : std::string{};
}

std::shared_ptr<const Terrain> SampleStore::uiTerrainSnapshot() const {
    std::lock_guard<std::mutex> lock(uiMutex_);
    return uiTerrain_;
}

void SampleStore::publishTerrain(Terrain&& analyzed) {
    const std::uint64_t gen = analyzed.generation;
    auto shared = std::make_shared<Terrain>(analyzed);
    {
        std::lock_guard<std::mutex> lock(uiMutex_);
        uiTerrain_ = std::move(shared);
    }
    auto& dst = engine_.writableUserTerrain();
    dst = std::move(analyzed);
    engine_.publishUserTerrain();
    generation_.store(gen, std::memory_order_release);
}

void SampleStore::writeToState(const Terrain& terrain) {
    if (!terrain.valid() || !terrain.isUserSample)
        return;
    const std::size_t n = std::min(terrain.frameCount(), kMaxStoredFrames);
    juce::MemoryBlock raw(n * 2u * sizeof(std::int16_t));
    auto* dst = static_cast<std::int16_t*>(raw.getData());
    for (std::size_t i = 0u; i < n; ++i) {
        const float l = std::clamp(terrain.left[i], -1.0f, 1.0f);
        const float r = std::clamp(terrain.right[i], -1.0f, 1.0f);
        dst[2u * i] = static_cast<std::int16_t>(std::lround(l * 32767.0f));
        dst[2u * i + 1u] = static_cast<std::int16_t>(std::lround(r * 32767.0f));
    }
    state_.state.setProperty(kSamplePcmProp, raw.toBase64Encoding(), nullptr);
    state_.state.setProperty(kSampleNameProp, juce::String(terrain.name), nullptr);
    state_.state.setProperty(kSampleRateProp, terrain.sampleRate, nullptr);
}

void SampleStore::reloadFromState() {
    const std::lock_guard<std::mutex> lock(loadMutex_);
    if (!state_.state.hasProperty(kSamplePcmProp)) {
        unload();
        return;
    }
    juce::MemoryBlock decoded;
    if (!decodeSafeBase64(state_.state.getProperty(kSamplePcmProp).toString(), decoded)) {
        unload();
        return;
    }
    const std::size_t n = decoded.getSize() / (2u * sizeof(std::int16_t));
    if (n < kMinImportFrames || n > kMaxStoredFrames) {
        unload();
        return;
    }
    const auto* src = static_cast<const std::int16_t*>(decoded.getData());
    std::vector<float> left(n), right(n);
    constexpr float kInv = 1.0f / 32767.0f;
    for (std::size_t i = 0u; i < n; ++i) {
        left[i] = static_cast<float>(src[2u * i]) * kInv;
        right[i] = static_cast<float>(src[2u * i + 1u]) * kInv;
    }
    const double sr = std::clamp(static_cast<double>(state_.state.getProperty(kSampleRateProp, 48000.0)),
                                 kMinSourceRate, kMaxSourceRate);
    const std::string sampleName = state_.state.getProperty(kSampleNameProp, "User Sample").toString().toStdString();
    if (!load(sampleName, sr, left, right, false))
        unload();
}

} // namespace ts
