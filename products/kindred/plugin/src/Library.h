// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include <kd/search.h>
#include <hba/host/audio_file_loader.h>
#include <juce_core/juce_core.h>
#include <algorithm>
#include <memory>
#include <type_traits>
#include <stdexcept>

namespace kd {
const Model& installedModel();
constexpr double kPreviewSeconds = 30;
using Waveform = std::array<std::uint8_t, 192>;
using Digest = std::array<std::uint8_t, 32>;

struct Clip {
    std::int64_t bytes{}, modified{};
    Digest digest{};
    Waveform wave{};
    int rate{}, frames{}, waveStart{}, waveEnd{};
    float wavePosition(float position) const {
        return (position * static_cast<float>(frames) - static_cast<float>(waveStart)) /
               static_cast<float>(waveEnd - waveStart);
    }
    // Automatic picks only. Browsing, manual pins and the model score are unchanged.
    float kitScore(float oneShot) const;
    float gain{};
    std::uint32_t reserved{}; // Previously implicit tail padding in the 264-byte cache record.
    bool operator==(const Clip&) const = default;
};

struct Sound {
    juce::File path;
    juce::String relative, title, source, variation, search;
    bool showSource{};
    Clip clip;
    std::size_t root{};
    Point point;
    Scores scores{};
    std::size_t label() const;
    float confidence() const;
    juce::String role() const;
    juce::String caption() const;
    juce::String details() const;
};

struct PreviewStats {
    std::size_t predicted{}, promoted{}, pendingBytes{}, totalBytes{}, joined{};
};

// A library has one fixed, contiguous analysis table. A gigabyte-scale
// value-initialisation on the loader would touch every page twice. Give each
// decoder its own rows to construct directly. Cancelled rows need no teardown.
class FeaturesBySound {
    static_assert(std::is_trivially_destructible_v<Analysis>);
    struct Release {
        std::size_t capacity{};
        void operator()(Analysis* p) const noexcept { std::allocator<Analysis>{}.deallocate(p, capacity); }
    };
    std::unique_ptr<Analysis[], Release> rows{nullptr, Release{}};
    std::size_t count{};

  public:
    void allocate(std::size_t n) {
        rows = {n ? std::allocator<Analysis>{}.allocate(n) : nullptr, Release{n}};
        count = n;
    }
    Analysis& construct(std::size_t i) { return *std::construct_at(rows.get() + i); }
    void truncate(std::size_t n) { count = std::min(count, n); }
    std::size_t size() const { return count; }
    Analysis* begin() { return rows.get(); }
    const Analysis* begin() const { return rows.get(); }
    Analysis* end() { return begin() + count; }
    const Analysis* end() const { return begin() + count; }
    const Analysis& front() const { return rows[0]; }
    Analysis& operator[](std::size_t i) { return rows[i]; }
    const Analysis& operator[](std::size_t i) const { return rows[i]; }
};

struct Library {
    juce::File location;
    juce::String mapId, mapName, mapRevision;
    std::vector<juce::File> roots;
    std::vector<Sound> sounds;
    FeaturesBySound audio;
    std::size_t hits{}, duplicates{}, failures{};
    std::vector<juce::String> issues;
    juce::String notice;
    std::vector<Neighbor> nearby(std::size_t pin, Match match, std::span<const std::uint8_t> filter = {},
                                 const Cancel& cancel = {}) const;
};
enum class Stage { discover, analyze, arrange, save, opening, qualify };
using Progress = std::function<void(Stage, std::size_t, std::size_t)>;

enum class ScanMode { open, recall, rebuild };
struct DamagedIndex : std::runtime_error {
    using std::runtime_error::runtime_error;
};
std::shared_ptr<Library> scan(const juce::File& root, const juce::File& cache, const Cancel& cancel,
                              const Progress& progress, ScanMode mode = ScanMode::open);
std::vector<std::uint8_t> matches(const Library& library, const juce::String& text);
void describe(Sound& sound);
void finishLibrary(Library&, const Cancel& = {});
bool arrange(Library&, const Cancel&, std::span<const Point> previous);
Digest checksum(const void* data, std::size_t bytes);
Digest audioDigest(const hba::host::LoadedAudio&);
void measure(Analyzer&, Sound&, Analysis&, hba::host::LoadedAudio* keep = nullptr);
float checkOneShot(const Sound&);
bool current(const Sound& sound);
} // namespace kd
