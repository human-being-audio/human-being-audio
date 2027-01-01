// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "SampleStore.h"

#include "PartialState.h"

#include <hba/host/audio_file_loader.h>
#include <hba/host/audio_files.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vn {

namespace {

constexpr int kStateVersion = 2;
constexpr double kMinRate = 8000.0;
constexpr double kMaxRate = 384000.0;
// The session keeps the source as 24-bit FLAC: each side is set to that grid before it is built, so a recalled
// session rebuilds exactly the sample that played.
constexpr int kBits = 24;
constexpr int kChunk = 8192;
constexpr float kFullScale = 8388608.0f; // 2^23

int toCode(float x) noexcept {
    return static_cast<int>(std::lround(std::clamp(x, -1.0f, 1.0f - 1.0f / kFullScale) * kFullScale));
}

const char* kChildName = "UserSample";

} // namespace

SampleStore::SampleStore(Engine& engine) : engine_(engine) {}

SampleStore::~SampleStore() {
    *alive_ = false;
    request_.fetch_add(1, std::memory_order_acq_rel);
    loader_.removeAllJobs(true, 10000);
}

bool SampleStore::load(const juce::File& file) {
    if (!hba::host::isAudioFile(file.getFileName().toStdString()))
        return false;
    const std::uint32_t token = request_.fetch_add(1, std::memory_order_acq_rel) + 1;
    {
        const std::lock_guard<std::mutex> guard(lock_);
        selectWhenReady_ = true;
        note_ = "Reading " + file.getFileName().toStdString();
    }
    loader_.addJob([this, file, token] {
        const auto cancelled = [this, token] { return request_.load(std::memory_order_acquire) != token; };
        const auto fail = [&](std::string why) {
            const std::lock_guard<std::mutex> guard(lock_);
            if (!cancelled())
                note_ = std::move(why);
        };
        if (cancelled())
            return;
        Source source;
        if (std::string why = decode(file, source); !why.empty())
            return fail(std::move(why));
        ImportReport report;
        auto sample = buildUserSample(source.left, source.right, source.rate, source.name, &report, {}, cancelled);
        if (cancelled())
            return;
        if (!sample)
            return fail("Could not analyse " + source.name);
        const auto packed = pack(source, *sample->partials);
        if (!packed.isValid())
            return fail("Could not save " + source.name + " in the session");
        publish(std::move(sample), packed, describe(source, report), true, token);
    });
    return true;
}

void SampleStore::choose() {
    chooser_ = std::make_unique<juce::FileChooser>("Load a sample into Kymogram", juce::File{},
                                                   hba::host::audioFileWildcards());
    const auto alive = alive_;
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, alive](const juce::FileChooser& fc) {
                              if (!*alive)
                                  return;
                              const auto file = fc.getResult();
                              if (file.existsAsFile())
                                  load(file);
                          });
}

std::shared_ptr<const SampleData> SampleStore::current() const {
    const std::lock_guard<std::mutex> guard(lock_);
    return current_;
}

std::string SampleStore::note() const {
    const std::lock_guard<std::mutex> guard(lock_);
    return note_;
}

std::string SampleStore::decode(const juce::File& file, Source& out) {
    auto loaded = hba::host::loadAudioFile(file, {.maxSeconds = kMaxImportSeconds});
    if (!loaded.ok())
        return loaded.error;
    const std::string name = file.getFileName().toStdString();
    if (loaded.audio.sampleRate > kMaxRate)
        return name + " has a sample rate above 384 kHz; Kymogram plays files from 8 kHz to 384 kHz.";
    auto& channels = loaded.audio.channels;
    float peak = 0.0f;
    for (const auto& channel : channels)
        for (const auto v : channel)
            peak = std::max(peak, std::abs(v));
    if (peak < 1.0e-6f)
        return name + " is silent.";
    // One gain for both sides preserves the balance. A mono file decodes as two identical planes.
    const float gain = 1.0f / peak;
    for (auto& channel : channels)
        for (auto& v : channel)
            v = static_cast<float>(toCode(v * gain)) / kFullScale;
    out.left = std::move(channels[0]);
    if (channels[1] != out.left)
        out.right = std::move(channels[1]);
    out.rate = loaded.audio.sampleRate;
    out.name = std::move(loaded.audio.name);
    return {};
}

std::string SampleStore::describe(const Source& source, const ImportReport& report) {
    char buf[160];
    char pitch[32];
    if (report.detectedHz > 0.0)
        std::snprintf(pitch, sizeof pitch, "%.1f Hz", report.detectedHz);
    else
        std::snprintf(pitch, sizeof pitch, "no pitch (C4)");
    const double seconds = static_cast<double>(source.left.size()) / source.rate;
    const bool cut = seconds >= kMaxImportSeconds - 1.0e-6;
    std::snprintf(buf, sizeof buf, "%s%.2f s \xc2\xb7 %d slice%s \xc2\xb7 %s", cut ? "First " : "", seconds,
                  report.slices, report.slices == 1 ? "" : "s", pitch);
    return source.name + "  \xc2\xb7  " + buf;
}

void SampleStore::publish(std::shared_ptr<const SampleData> sample, const juce::ValueTree& packed, std::string note,
                          bool loaded, std::uint32_t token) {
    {
        const std::lock_guard<std::mutex> guard(lock_);
        // Checked again under the lock: a session recalled since the decode's own check must not be replaced.
        if (token != 0 && request_.load(std::memory_order_acquire) != token)
            return;
        ++generation_;
        current_ = std::move(sample);
        packed_ = packed;
        note_ = std::move(note);
        engine_.setUserSample(current_, generation_);
        if (loaded) {
            selectLoaded_.store(selectWhenReady_, std::memory_order_release);
            loads_.fetch_add(1, std::memory_order_acq_rel);
        }
    }
}

void SampleStore::keepPresetSource() {
    const std::lock_guard<std::mutex> guard(lock_);
    selectWhenReady_ = false;
    selectLoaded_.store(false, std::memory_order_release);
}

void SampleStore::appendState(juce::ValueTree& session) const {
    juce::ValueTree packed;
    {
        const std::lock_guard<std::mutex> guard(lock_);
        packed = packed_;
    }
    if (packed.isValid())
        session.appendChild(packed.createCopy(), nullptr);
}

juce::ValueTree SampleStore::pack(const Source& source, const hba::dsp::PartialModel& model) {
    const int frames = static_cast<int>(source.left.size());
    const int sides = source.right.empty() ? 1 : 2;
    juce::MemoryBlock flac;
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream>(flac, false);
        juce::FlacAudioFormat format;
        // FLAC packs integer samples. The exact source rate lives beside the stream, including rates outside
        // FLAC's streamable subset.
        auto writer = format.createWriterFor(
            stream,
            juce::AudioFormatWriterOptions{}.withSampleRate(48000).withNumChannels(sides).withBitsPerSample(kBits));
        if (writer == nullptr)
            return {};
        std::array<int, kChunk> left{}, right{};
        const int* channels[] = {left.data(), sides == 2 ? right.data() : nullptr, nullptr};
        for (int pos = 0; pos < frames; pos += kChunk) {
            const int count = std::min(kChunk, frames - pos);
            for (int i = 0; i < count; ++i) {
                const auto at = static_cast<std::size_t>(pos + i);
                left[static_cast<std::size_t>(i)] = toCode(source.left[at]) * 256;
                if (sides == 2)
                    right[static_cast<std::size_t>(i)] = toCode(source.right[at]) * 256;
            }
            if (!writer->write(channels, count))
                return {};
        }
    }
    juce::ValueTree child(kChildName);
    child.setProperty("version", kStateVersion, nullptr);
    child.setProperty("rate", source.rate, nullptr);
    child.setProperty("frames", frames, nullptr);
    child.setProperty("name", juce::String(source.name), nullptr);
    child.setProperty("partials", partial_state::save(model, flac), nullptr);
    child.setProperty("flac", std::move(flac), nullptr);
    return child;
}

bool SampleStore::unpack(const juce::ValueTree& child, Source& source) {
    const int version = child["version"];
    if (version != 1 && version != kStateVersion)
        return false;
    source.rate = child["rate"];
    source.name = child["name"].toString().toStdString();
    const int frames = child["frames"];
    const auto* flac = child["flac"].getBinaryData();
    if (!flac || flac->isEmpty() || !(source.rate >= kMinRate && source.rate <= kMaxRate) || frames <= 0 ||
        frames > std::ceil(kMaxImportSeconds * source.rate))
        return false;
    juce::FlacAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(
        format.createReaderFor(new juce::MemoryInputStream(*flac, false), true));
    if (!reader || reader->lengthInSamples != frames || reader->bitsPerSample != kBits ||
        !(reader->numChannels == 1 || (version == kStateVersion && reader->numChannels == 2)))
        return false;
    const int sides = static_cast<int>(reader->numChannels);
    source.left.resize(static_cast<std::size_t>(frames));
    if (sides == 2)
        source.right.resize(source.left.size());
    std::array<int, kChunk> left{}, right{};
    int* channels[] = {left.data(), right.data()};
    for (int pos = 0; pos < frames; pos += kChunk) {
        const int count = std::min(kChunk, frames - pos);
        if (!reader->read(channels, sides, pos, count, false))
            return false;
        for (int i = 0; i < count; ++i) {
            const auto at = static_cast<std::size_t>(pos + i);
            source.left[at] = static_cast<float>(left[static_cast<std::size_t>(i)] / 256) / kFullScale;
            if (sides == 2)
                source.right[at] = static_cast<float>(right[static_cast<std::size_t>(i)] / 256) / kFullScale;
        }
    }
    return true;
}

void SampleStore::restoreState(juce::ValueTree& session) {
    request_.fetch_add(1, std::memory_order_acq_rel); // a load still reading loses to the session
    {
        const std::lock_guard<std::mutex> guard(lock_);
        takeLoad();
    }
    auto child = session.getChildWithName(kChildName);
    if (child.isValid())
        session.removeChild(child, nullptr);

    Source source;
    if (!child.isValid() || !unpack(child, source)) {
        bool had = false;
        {
            const std::lock_guard<std::mutex> guard(lock_);
            had = current_ != nullptr;
            if (!had)
                note_ = child.isValid() ? "The session's sample could not be read" : std::string();
        }
        if (had)
            publish(nullptr, {}, child.isValid() ? "The session's sample could not be read" : std::string(), false);
        return;
    }
    const auto& flac = *child["flac"].getBinaryData();
    std::shared_ptr<const hba::dsp::PartialModel> saved;
    if (const auto* cache = child["partials"].getBinaryData())
        saved = partial_state::restore(*cache, flac, source.rate, std::max(512, static_cast<int>(source.left.size())),
                                       source.right.empty() ? 1 : 2);
    ImportReport report;
    auto sample = buildUserSample(source.left, source.right, source.rate, source.name, &report, saved);
    if (sample->partials != saved) {
        child.setProperty("version", kStateVersion, nullptr);
        child.setProperty("partials", partial_state::save(*sample->partials, flac), nullptr);
    }
    publish(std::move(sample), child, describe(source, report), false);
}

} // namespace vn
