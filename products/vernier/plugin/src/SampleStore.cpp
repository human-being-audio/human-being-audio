// SPDX-License-Identifier: AGPL-3.0-or-later
#include "SampleStore.h"

#include <hba/host/audio_file_loader.h>
#include <hba/host/audio_files.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vn {

namespace {

constexpr int kStateVersion = 1;
constexpr double kMinRate = 8000.0;
constexpr double kMaxRate = 384000.0;
// The session keeps the source as 24-bit FLAC: the mono is set to that grid before it is built, so a recalled
// session rebuilds exactly the sample that played.
constexpr int kBits = 24;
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
        note_ = "Reading " + file.getFileName().toStdString();
    }
    loader_.addJob([this, file, token] {
        Source source;
        if (std::string why = decode(file, source); !why.empty()) {
            if (request_.load(std::memory_order_acquire) == token) {
                const std::lock_guard<std::mutex> guard(lock_);
                note_ = std::move(why);
            }
            return;
        }
        ImportReport report;
        auto sample = buildUserSample(source.mono, source.rate, source.name, &report);
        if (request_.load(std::memory_order_acquire) != token)
            return; // a newer file or a recalled session won
        std::string note = describe(source, report);
        publish(std::move(sample), std::move(source), std::move(note), true, token);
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
    auto loaded = hba::host::loadAudioFile(file, {.maxSeconds = kMaxImportSeconds, .mono = true});
    if (!loaded.ok())
        return loaded.error;
    const std::string name = file.getFileName().toStdString();
    if (loaded.audio.sampleRate > kMaxRate)
        return name + " has a sample rate above 384 kHz; Kymogram plays files from 8 kHz to 384 kHz.";
    std::vector<float>& mono = loaded.audio.channels.front();
    float peak = 0.0f;
    for (const float v : mono)
        peak = std::max(peak, std::abs(v));
    if (peak < 1.0e-6f)
        return name + " is silent.";
    // Full scale, then the 24-bit grid the session keeps (buildUserSample sets the level it plays at).
    const float gain = 1.0f / peak;
    for (float& v : mono)
        v = static_cast<float>(toCode(v * gain)) / kFullScale;
    out.mono = std::move(mono);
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
        std::snprintf(pitch, sizeof pitch, "no pitch, played as C4");
    const double seconds = static_cast<double>(source.mono.size()) / source.rate;
    const bool cut = seconds >= kMaxImportSeconds - 1.0e-6;
    std::snprintf(buf, sizeof buf, "%s  \xc2\xb7  %.2f s%s  \xc2\xb7  %s  \xc2\xb7  %d slice%s", source.name.c_str(),
                  seconds, cut ? " (the first)" : "", pitch, report.slices, report.slices == 1 ? "" : "s");
    return buf;
}

void SampleStore::publish(std::shared_ptr<const SampleData> sample, Source source, std::string note, bool loaded,
                          std::uint32_t token) {
    {
        const std::lock_guard<std::mutex> guard(lock_);
        // Checked again under the lock: a session recalled since the decode's own check must not be replaced.
        if (token != 0 && request_.load(std::memory_order_acquire) != token)
            return;
        ++generation_;
        if (current_ != nullptr)
            retired_.push_back({std::move(current_), generation_});
        current_ = std::move(sample);
        source_ = std::move(source);
        note_ = std::move(note);
        engine_.setUserSample(current_.get(), generation_);
    }
    if (loaded)
        loads_.fetch_add(1, std::memory_order_acq_rel);
    collect();
}

void SampleStore::collect() {
    const std::lock_guard<std::mutex> guard(lock_);
    const std::uint32_t taken = engine_.userSampleAck();
    std::erase_if(retired_, [taken](const Retired& r) { return taken >= r.until; });
}

void SampleStore::appendState(juce::ValueTree& session) const {
    Source source;
    {
        const std::lock_guard<std::mutex> guard(lock_);
        if (current_ == nullptr || source_.mono.empty())
            return;
        source = source_;
    }
    juce::MemoryBlock flac;
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream>(flac, false);
        juce::FlacAudioFormat format;
        auto writer = format.createWriterFor(
            stream,
            juce::AudioFormatWriterOptions{}.withSampleRate(source.rate).withNumChannels(1).withBitsPerSample(kBits));
        if (writer == nullptr)
            return;
        std::vector<int> codes(source.mono.size());
        for (std::size_t i = 0; i < codes.size(); ++i)
            codes[i] = toCode(source.mono[i]) * 256; // left-justified, as JUCE's integer writers take them
        const int* channels[] = {codes.data(), nullptr};
        if (!writer->write(channels, static_cast<int>(codes.size())))
            return;
    }
    juce::ValueTree child(kChildName);
    child.setProperty("version", kStateVersion, nullptr);
    child.setProperty("rate", source.rate, nullptr);
    child.setProperty("frames", static_cast<int>(source.mono.size()), nullptr);
    child.setProperty("name", juce::String(source.name), nullptr);
    child.setProperty("flac", flac, nullptr);
    session.appendChild(child, nullptr);
}

void SampleStore::restoreState(juce::ValueTree& session) {
    request_.fetch_add(1, std::memory_order_acq_rel); // a load still reading loses to the session
    const auto child = session.getChildWithName(kChildName);
    if (child.isValid())
        session.removeChild(child, nullptr);

    Source source;
    bool ok = false;
    if (child.isValid() && static_cast<int>(child["version"]) == kStateVersion) {
        source.rate = child["rate"];
        source.name = child["name"].toString().toStdString();
        const int frames = child["frames"];
        const auto* flac = child["flac"].getBinaryData();
        const auto cap = static_cast<int>(std::ceil(kMaxImportSeconds * kMaxRate));
        if (flac != nullptr && !flac->isEmpty() && source.rate >= kMinRate && source.rate <= kMaxRate && frames > 0 &&
            frames <= cap) {
            juce::FlacAudioFormat format;
            std::unique_ptr<juce::AudioFormatReader> reader(
                format.createReaderFor(new juce::MemoryInputStream(*flac, false), true));
            if (reader != nullptr && reader->numChannels == 1 && reader->lengthInSamples == frames) {
                std::vector<int> codes(static_cast<std::size_t>(frames));
                int* channels[] = {codes.data()};
                if (reader->read(channels, 1, 0, frames, false)) {
                    source.mono.resize(codes.size());
                    for (std::size_t i = 0; i < codes.size(); ++i)
                        source.mono[i] = static_cast<float>(codes[i] / 256) / kFullScale;
                    ok = true;
                }
            }
        }
    }
    if (!ok) {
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
    ImportReport report;
    auto sample = buildUserSample(source.mono, source.rate, source.name, &report);
    std::string note = describe(source, report);
    publish(std::move(sample), std::move(source), std::move(note), false);
}

} // namespace vn
