// SPDX-License-Identifier: AGPL-3.0-or-later
#include "SampleStore.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace ts {

namespace {
const juce::Identifier kSamplePcmProp{"TesseraSamplePcm"};
const juce::Identifier kSampleNameProp{"TesseraSampleName"};
const juce::Identifier kSampleRateProp{"TesseraSampleRate"};

constexpr double kMinImportRate = 8000.0;
constexpr double kMaxImportRate = 384000.0;
constexpr unsigned int kMaxImportChannels = 8u;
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

SampleStore::SampleStore(juce::AudioProcessorValueTreeState& state, Engine& engine) : state_(state), engine_(engine) {
    formats_.registerBasicFormats();
}

bool SampleStore::isSupportedFile(const juce::File& file) {
    if (!file.existsAsFile())
        return false;
    const auto ext = file.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac" || ext == ".ogg" || ext == ".mp3";
}

bool SampleStore::importFile(const juce::File& file) {
    if (!isSupportedFile(file))
        return false;
    std::unique_ptr<juce::AudioFormatReader> reader(formats_.createReaderFor(file));
    if (!reader)
        return false;

    const double sr = reader->sampleRate;
    if (!std::isfinite(sr) || sr < kMinImportRate || sr > kMaxImportRate)
        return false;
    if (reader->numChannels < 1u || reader->numChannels > kMaxImportChannels)
        return false;

    const auto maxFrames =
        static_cast<juce::int64>(std::min<double>(sr * kMaxImportSeconds, static_cast<double>(kMaxStoredFrames)));
    const juce::int64 frames = std::min(reader->lengthInSamples, maxFrames);
    if (frames < static_cast<juce::int64>(kMinImportFrames))
        return false;

    const int n = static_cast<int>(frames);
    juce::AudioBuffer<float> buf(static_cast<int>(std::min(reader->numChannels, 2u)), n);
    if (!reader->read(&buf, 0, n, 0, true, reader->numChannels > 1u))
        return false;

    std::vector<float> left(static_cast<std::size_t>(n));
    std::vector<float> right(static_cast<std::size_t>(n));
    const float* srcL = buf.getReadPointer(0);
    const float* srcR = buf.getNumChannels() > 1 ? buf.getReadPointer(1) : srcL;
    for (int i = 0; i < n; ++i) {
        const float l = std::isfinite(srcL[i]) ? std::clamp(srcL[i], -4.0f, 4.0f) : 0.0f;
        const float r = std::isfinite(srcR[i]) ? std::clamp(srcR[i], -4.0f, 4.0f) : 0.0f;
        left[static_cast<std::size_t>(i)] = l;
        right[static_cast<std::size_t>(i)] = r;
    }

    return loadRawPcm(file.getFileNameWithoutExtension().toStdString(), sr, left, right, true);
}

bool SampleStore::loadRawPcm(std::string name, double sampleRate, const std::vector<float>& left,
                             const std::vector<float>& right, bool switchSource, bool writeState) {
    const std::size_t n = std::min({left.size(), right.size(), kMaxStoredFrames});
    if (n < kMinImportFrames || !std::isfinite(sampleRate) || sampleRate < kMinImportRate)
        return false;

    Terrain analyzed;
    analyzed.name = name.empty() ? "User Sample" : std::move(name);
    analyzed.sampleRate = std::clamp(sampleRate, kMinImportRate, kMaxImportRate);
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

    if (switchSource) {
        if (auto* p = state_.getParameter(std::string(specOf(ParamId::source).key))) {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(SourceKind::userSample)));
            p->endChangeGesture();
        }
    }
    return true;
}

void SampleStore::clear() {
    Terrain empty{};
    empty.generation = generation_.load(std::memory_order_relaxed) + 1u;
    publishTerrain(std::move(empty));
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
    auto clearLoaded = [this] {
        Terrain empty{};
        empty.generation = generation_.load(std::memory_order_relaxed) + 1u;
        publishTerrain(std::move(empty));
    };
    if (!state_.state.hasProperty(kSamplePcmProp)) {
        clearLoaded();
        return;
    }
    juce::MemoryBlock decoded;
    if (!decodeSafeBase64(state_.state.getProperty(kSamplePcmProp).toString(), decoded)) {
        clearLoaded();
        return;
    }
    const std::size_t n = decoded.getSize() / (2u * sizeof(std::int16_t));
    if (n < kMinImportFrames || n > kMaxStoredFrames) {
        clearLoaded();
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
                                 kMinImportRate, kMaxImportRate);
    const std::string sampleName = state_.state.getProperty(kSampleNameProp, "User Sample").toString().toStdString();
    if (!loadRawPcm(sampleName, sr, left, right, false, false))
        clearLoaded();
}

} // namespace ts
