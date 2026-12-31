// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Library.h"
#include "Parallel.h"
#include <unordered_map>
#include <kd/oneshot_gate.h>
#include "IndexRecord.h"
#include "KindredData.h"
#include <hba/host/audio_file_loader.h>
#include <hba/host/audio_files.h>
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <thread>
#if JUCE_MAC
#include <CommonCrypto/CommonDigest.h>
#endif

namespace kd {
const Model& installedModel() {
    static const Model shared({reinterpret_cast<const unsigned char*>(KindredData::Kindred_kdm),
                               static_cast<std::size_t>(KindredData::Kindred_kdmSize)});
    return shared;
}
namespace {
using File = juce::File;
using String = juce::String;
using Index = std::size_t;

} // namespace
Digest checksum(const void* data, Index bytes) {
    Digest sum{};
#if JUCE_MAC
    CC_SHA256(data, static_cast<CC_LONG>(bytes), sum.data());
#else
    juce::SHA256(data, bytes).getRawData().copyTo(sum.data(), 0, sum.size());
#endif
    return sum;
}
namespace {
Digest key(const String& name) { return checksum(name.toRawUTF8(), name.getNumBytesAsUTF8()); }

// Only compare complete decoded stereo waveforms. Equal beginnings of longer files are not duplicates.
Digest signature(const hba::host::LoadedAudio& audio, const File& f) {
    if (static_cast<double>(audio.frames()) >= audio.sampleRate * kPreviewSeconds) {
        Digest d{};
        juce::SHA256(f).getRawData().copyTo(d.data(), 0, d.size());
        return d;
    }
    return audioDigest(audio);
}
} // namespace
Digest audioDigest(const hba::host::LoadedAudio& audio) {
    std::array<Digest, 3> chunks;
    for (Index i = 0; i < 2; ++i)
        chunks[i] = checksum(audio.channels[i].data(), audio.frames() * sizeof(float));
    chunks[2] = checksum(&audio.sampleRate, sizeof audio.sampleRate);
    return checksum(chunks.data(), sizeof chunks);
}

namespace {
// The same mono fold and digital padding convention for full scans and
// targeted upgrades of an older map.
std::span<const float> signalOf(hba::host::LoadedAudio& audio) {
    auto& left = audio.channels[0];
    const auto& right = audio.channels[1];
    for (Index i = 0; i < left.size(); ++i)
        left[i] = .5f * (left[i] + right[i]);
    const auto start = std::find_if(left.begin(), left.end(), [](float v) { return v != 0.f; });
    return {start, left.end()};
}
} // namespace
std::vector<Neighbor> Library::nearby(std::size_t pin, Match match, std::span<const std::uint8_t> filter,
                                      const Cancel& cancel) const {
    return installedModel().nearby(audio, pin, match, filter, cancel,
                                   [&](Index a, Index b) { return sounds[a].clip.digest < sounds[b].clip.digest; });
}
float Clip::kitScore(float oneShot) const {
    if (oneShot < kOneShotThresholdDefault || rate <= 0 || waveEnd <= waveStart)
        return oneShot;
    // The 192 peak bins cover the active region, not the file's padded length.
    // Their power curve (amplitude ^ .48) maps -20, -12 and -33 dB to these codes.
    constexpr std::uint8_t strong = 85, attack = 130, valley = 42;
    const double seconds = (static_cast<double>(waveEnd) - waveStart) / rate;
    if (seconds <= .4)
        return oneShot;
    const double step = seconds / static_cast<double>(wave.size());
    double onset = -1, first = -1, last = -1;
    int pulses = 0;
    bool armed = true;
    for (Index i = 0; i < wave.size(); ++i) {
        const auto time = static_cast<double>(i) * step;
        if (wave[i] >= strong) {
            if (onset < 0)
                onset = time;
            if (time - onset >= 4.)
                return 0.f;
        }
        if (wave[i] < valley)
            armed = true;
        if (armed && wave[i] >= attack) {
            armed = false;
            if (time - last >= .12) {
                if (pulses == 0)
                    first = time;
                last = time;
                if (++pulses >= 3 && time - first > .4)
                    return 0.f;
            }
        }
    }
    return oneShot;
}

float checkOneShot(const Sound& sound) {
    if (!current(sound))
        return kUncheckedShot;
    auto result = hba::host::loadAudioFile(sound.path, {.maxSeconds = kPreviewSeconds});
    if (!result.ok() || !current(sound) || signature(result.audio, sound.path) != sound.clip.digest)
        return kUncheckedShot;
    auto signal = signalOf(result.audio);
    if (signal.empty())
        return kUncheckedShot;
    return evaluateOneShotGate(signal, sound.clip.rate);
}
void measure(Analyzer& worker, Sound& sound, Analysis& analysis, hba::host::LoadedAudio* keep) {
    auto result = hba::host::loadAudioFile(sound.path, {.maxSeconds = kPreviewSeconds});
    if (!result.ok())
        throw std::invalid_argument(result.error);
    auto& audio = result.audio;
    auto& clip = sound.clip;
    clip.digest = signature(audio, sound.path);
    clip.rate = static_cast<int>(std::round(audio.sampleRate));
    clip.frames = static_cast<int>(audio.frames());
    auto& mono = audio.channels[0];
    const auto& right = audio.channels[1];
    float peak = 0;
    double rms = 0;
    const auto level = [&](Index i) { return std::max(std::abs(mono[i]), std::abs(right[i])); };
    for (Index i = 0; i < mono.size(); ++i) {
        const float v = level(i);
        peak = std::max(peak, v);
        rms += static_cast<double>(v) * v;
    }
    // Draw the active part down to -60 dB, with a short margin on each side. Playback stays whole.
    Index first = 0, last = mono.size();
    while (first < last && level(first) < peak * .001f)
        ++first;
    while (last > first && level(last - 1) < peak * .001f)
        --last;
    clip.waveStart = std::max(0, static_cast<int>(first) - clip.rate / 200);
    clip.waveEnd = std::min(clip.frames, static_cast<int>(last) + clip.rate / 100);
    const auto length = static_cast<Index>(clip.waveEnd - clip.waveStart);
    std::array<float, 192> wave{};
    for (Index i = 0; i < length; ++i) {
        auto& bin = wave[i * wave.size() / length];
        bin = std::max(bin, level(static_cast<Index>(clip.waveStart) + i));
    }
    // File padding must not set the resampler phase or shift the 5 ms of attack
    // context. Keep quiet samples and the original stereo preview intact.
    std::vector<float> left;
    if (keep)
        left = mono;
    const auto signal = signalOf(audio);
    if (signal.empty())
        throw std::invalid_argument("The mono mix is silent.");
    analysis = worker.analyze(signal, clip.rate);
    rms = std::sqrt(rms / static_cast<double>(mono.size()));
    clip.gain = std::min({1.f, .84f / peak, static_cast<float>(.115 / rms)});
    for (Index i = 0; i < wave.size(); ++i)
        clip.wave[i] = static_cast<std::uint8_t>(std::lround(255.f * std::pow(wave[i] / peak, .48f)));
    if (!current(sound))
        throw std::invalid_argument("Changed during indexing. Choose Map again in Maps to include this file.");
    if (keep) {
        mono.swap(left);
        *keep = std::move(audio);
    }
}

namespace {
using disk::Record;

bool valid(const disk::Saved& s) {
    const auto& c = s.clip;
    // The loader limits using the file's exact rate, which may round down in Clip.
    if (c.rate < hba::host::kMinLoadSampleRate || c.rate > hba::host::kMaxLoadSampleRate || c.waveStart < 0 ||
        c.waveEnd <= c.waveStart || c.waveEnd > c.frames || c.frames > std::ceil((c.rate + .5) * kPreviewSeconds) ||
        !(c.gain > 0 && c.gain <= 1))
        return false;
    if (!(std::abs(s.point.x) <= kMapBounds.x && std::abs(s.point.y) <= kMapBounds.y))
        return false;
    const auto distribution = [](const Scores& v) {
        return std::all_of(v.begin(), v.end(), [](float f) { return f >= 0 && f <= 1; }) &&
               std::abs(std::accumulate(v.begin(), v.end(), 0.f) - 1.f) < 1.e-4f;
    };
    const auto unit = [](const auto& v) {
        return std::abs(std::inner_product(v.begin(), v.end(), v.begin(), 0.f) - 1.f) < 1.e-4f;
    };
    const auto& a = s.audio;
    const auto& p = a.profile;
    return a.oneShot >= 0.f && a.oneShot <= 1.f && distribution(s.scores) && distribution(a.probability) &&
           distribution(a.category) && unit(a.instrument) && unit(a.peers) && unit(a.tone) && unit(a.overall) &&
           unit(p.bass.peak) && unit(p.bass.sustain) && unit(p.spectrum.peak) && unit(p.spectrum.sustain) &&
           unit(p.cepstrum) && std::all_of(a.character.begin(), a.character.end(), unit);
}

class Cache {
  public:
    explicit Cache(const File& path, ScanMode mode, const Cancel& cancel) : file(path) {
        if (mode == ScanMode::rebuild)
            return;
        if (!file.existsAsFile()) {
            if (mode == ScanMode::recall)
                throw std::invalid_argument("Choose the saved sample folder to reopen this map.");
            return;
        }
        mapping = std::make_unique<juce::MemoryMappedFile>(file, juce::MemoryMappedFile::readOnly);
        const auto* data = static_cast<const unsigned char*>(mapping->getData());
        const Index size = mapping->getSize();
        if (!data || size == 0 || size % sizeof(Record) != 0)
            throw DamagedIndex("The saved index is unreadable. Rebuild it from your sounds.");
        for (Index offset = 0; offset < size; offset += sizeof(Record)) {
            if (cancel && cancel())
                return;
            // Check the key too. A damaged path must never turn into a new-file miss.
            Record row;
            std::memcpy(&row, data + offset, sizeof row);
            if (checksum(&row.saved, sizeof row.saved) != row.sum || !valid(row.saved))
                throw DamagedIndex("The index is damaged. Rebuild it from your sounds.");
            if (!rows.emplace(row.saved.path, data + offset).second)
                throw DamagedIndex("The index has conflicting entries. Rebuild it from your sounds.");
        }
    }
    bool restore(Sound& sound, Analysis& audio) const {
        const auto found = rows.find(key(sound.relative));
        if (found == rows.end())
            return false;
        disk::Saved s;
        std::memcpy(&s, found->second, sizeof s);
        if (sound.clip.bytes != s.clip.bytes || sound.clip.modified != s.clip.modified)
            return false;
        sound.clip = s.clip;
        sound.point = s.point;
        sound.scores = s.scores;
        audio = s.audio;
        return true;
    }
    bool store(const Library& lib, const Cancel& cancel) {
        if (!file.getParentDirectory().createDirectory())
            return false;
        rows.clear();
        mapping.reset();
        juce::TemporaryFile temp(file);
        {
            juce::FileOutputStream stream(temp.getFile(), 65536);
            if (!stream.openedOk())
                return false;
            for (Index i = 0; i < lib.sounds.size(); ++i) {
                if ((i % 64) == 0 && cancel && cancel())
                    return false;
                const auto& s = lib.sounds[i];
                Record r{};
                r.saved = {key(s.relative), s.clip, s.point, s.scores, lib.audio[i]};
                r.sum = checksum(&r.saved, sizeof r.saved);
                if (!stream.write(&r, sizeof r))
                    return false;
            }
            stream.flush();
            if (stream.getStatus().failed())
                return false;
        }
        return temp.overwriteTargetFileWithTemporary();
    }
    Index count() const { return rows.size(); }

  private:
    File file;
    std::unique_ptr<juce::MemoryMappedFile> mapping;
    std::map<Digest, const unsigned char*> rows;
};

String aliases(Index role) {
    static constexpr std::array<const char*, 17> names{"kicks bd bass drum",
                                                       "snares sd",
                                                       "claps",
                                                       "hats hi-hat hihat closed chh",
                                                       "hats hi-hat hihat open ohh",
                                                       "toms",
                                                       "percussion other drums",
                                                       "bass synths",
                                                       "keys synths",
                                                       "pads synths",
                                                       "leads synths",
                                                       "pianos",
                                                       "harps",
                                                       "winds",
                                                       "guitars",
                                                       "bass electric",
                                                       "notes"};
    return String(names[role]) + (role < 7 ? " drums" : " pitched");
}

String displayName(const String& stem) {
    if (!stem.containsChar('_'))
        return stem;
    auto words = juce::StringArray::fromTokens(stem, "_ ", "");
    words.removeEmptyStrings();
    return words.isEmpty() ? stem : words.joinIntoString(" ");
}

// Keep file identity out of the model. After indexing, distinguish same-named
// sounds from different packs in the list as well as on the info page.
using Names = std::unordered_map<String, std::vector<Sound*>>;
void distinguish(const Names& names) {
    for (const auto& [name, group] : names) {
        if (group.size() == 1)
            continue;
        std::set<String> folders;
        for (auto* s : group)
            folders.insert(s->source.toLowerCase());
        for (auto* s : group) {
            if (folders.size() != group.size()) {
                const auto parent = s->relative.dropLastCharacters(s->path.getFileName().length() + 1);
                if (parent.isNotEmpty())
                    s->source = parent;
            }
            s->showSource = true;
        }
        std::set<String> captions;
        for (auto* s : group)
            captions.insert(s->caption().toLowerCase());
        if (captions.size() != group.size()) {
            for (auto* s : group) {
                s->title = s->path.getFileName();
                s->variation.clear();
            }
        }
    }
}

std::vector<Sound> collect(const File& root, const Cancel& cancel, const Progress& progress) {
    std::vector<Sound> sounds;
    auto add = [&](const File& path) {
        if (!hba::host::isAudioFile(path.getFileName().toStdString()))
            return;
        Sound s;
        s.path = path;
        s.relative = path.getRelativePathFrom(root.isDirectory() ? root : root.getParentDirectory());
        describe(s);
        s.clip.bytes = path.getSize();
        s.clip.modified = path.getLastModificationTime().toMilliseconds();
        const float unknown = std::numeric_limits<float>::quiet_NaN();
        s.point = {unknown, unknown};
        sounds.push_back(std::move(s));
        if (progress && sounds.size() % 128 == 0)
            progress(Stage::discover, sounds.size(), 0);
    };
    if (root.existsAsFile())
        add(root);
    else if (root.isDirectory()) {
        for (const auto& entry : juce::RangedDirectoryIterator(
                 root, true, "*", File::findFiles | File::ignoreHiddenFiles, File::FollowSymlinks::no)) {
            if (cancel && cancel())
                return {};
            if (!entry.getFile().isSymbolicLink())
                add(entry.getFile());
        }
    } else
        throw std::invalid_argument("Folder unavailable. Reconnect it or choose another folder.");
    std::sort(sounds.begin(), sounds.end(), [](const auto& a, const auto& b) { return a.relative < b.relative; });
    return sounds;
}

bool index(Library& lib, Cache& cache, const Cancel& cancel, const Progress& progress) {
    const Index count = lib.sounds.size();
    lib.audio.allocate(count);
    struct Outcome {
        String error;
        bool hit = false;
    };
    std::vector<Outcome> results(count);
    std::atomic<Index> next{}, done{};
    const auto& model = installedModel();
    std::mutex failureLock;
    std::exception_ptr failure;
    std::atomic<bool> failed{};
    auto work = [&] {
        Analyzer analyzer(model);
        while (!failed.load() && (!cancel || !cancel())) {
            const auto i = next.fetch_add(1);
            if (i >= count)
                return;
            auto& s = lib.sounds[i];
            auto& r = results[i];
            try {
                r.hit = cache.restore(s, lib.audio.construct(i));
                if (!r.hit)
                    measure(analyzer, s, lib.audio[i]);
            } catch (const std::invalid_argument& e) {
                r.error = String::fromUTF8(e.what());
            }
            const auto n = done.fetch_add(1) + 1;
            if (progress && (n % 32 == 0 || n == count))
                progress(Stage::analyze, n, count);
        }
    };
    auto measureNext = [&] {
        try {
            work();
        } catch (...) {
            std::lock_guard lock(failureLock);
            if (!failure)
                failure = std::current_exception();
            failed.store(true);
        }
    };
    {
        std::vector<std::jthread> pool;
        const auto workers = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u);
        for (Index i = 1; i < std::min<Index>(workers, count); ++i)
            pool.emplace_back(measureNext);
        measureNext();
    }
    if (failure)
        std::rethrow_exception(failure);
    if (done != count || (cancel && cancel()))
        return false;
    std::map<Digest, Index> seen;
    Index keep = 0;
    for (Index i = 0; i < count; ++i) {
        const auto& result = results[i];
        auto& s = lib.sounds[i];
        if (result.error.isNotEmpty()) {
            ++lib.failures;
            lib.issues.push_back(s.relative + String::fromUTF8("  —  ") + result.error);
            continue;
        }
        if (auto [where, unique] = seen.emplace(s.clip.digest, keep); !unique) {
            ++lib.duplicates;
            lib.issues.push_back(s.relative + String::fromUTF8("  —  duplicate of ") +
                                 lib.sounds[where->second].relative);
            continue;
        }
        if (result.hit)
            ++lib.hits;
        if (i != keep) {
            lib.sounds[keep] = std::move(s);
            lib.audio[keep] = lib.audio[i];
        }
        ++keep;
    }
    lib.sounds.resize(keep);
    lib.audio.truncate(keep);
    return true;
}
} // namespace

bool current(const Sound& sound) {
    return sound.path.existsAsFile() && sound.path.getSize() == sound.clip.bytes &&
           sound.path.getLastModificationTime().toMilliseconds() == sound.clip.modified;
}

std::shared_ptr<Library> scan(const File& root, const File& dir, const Cancel& cancel, const Progress& progress,
                              ScanMode mode) {
    // Only a previous local open can authorize silent recall. Check this before touching the session path.
    const auto name = juce::SHA256(root.getFullPathName().toUTF8()).toHexString();
    const auto file = dir.getChildFile("k23-01-" + name + ".index");
    Cache cache(file, mode, cancel);
    if (cancel && cancel())
        return {};
    auto lib = std::make_shared<Library>();
    lib->location = root;
    if (progress)
        progress(Stage::discover, 0, 0);
    lib->sounds = collect(root, cancel, progress);
    if (!lib->sounds.empty())
        lib->roots = {root == lib->sounds.front().path ? root.getParentDirectory() : root};
    if (cancel && cancel())
        return {};
    if (lib->sounds.empty())
        throw std::invalid_argument("No supported audio here. Choose a folder containing samples.");
    if (progress)
        progress(Stage::analyze, 0, lib->sounds.size());
    if (!index(*lib, cache, cancel, progress) || (cancel && cancel()))
        return {};
    const auto count = lib->sounds.size();
    if (!count)
        return lib;
    if (cache.count() != count || lib->hits != count) {
        if (progress)
            progress(Stage::arrange, 0, count);
        std::vector<Point> previous;
        if (lib->hits)
            for (const auto& s : lib->sounds)
                previous.push_back(s.point);
        if (!arrange(*lib, cancel, previous))
            return {};
        if (progress)
            progress(Stage::save, 0, count);
        if (!cache.store(*lib, cancel))
            lib->notice = "The index could not be saved. Check free space and folder permissions.";
    }
    if (cancel && cancel())
        return {};
    finishLibrary(*lib);
    return lib;
}
void describe(Sound& s) {
    const auto& path = s.path;
    s.source = path.getParentDirectory().getFileName();
    s.title = displayName(path.getFileNameWithoutExtension());
    const auto sep = String::charToString(0xb7);
    if (s.title.contains(sep) && !s.title.startsWith(sep) && !s.title.endsWith(sep)) {
        s.variation = s.title.fromLastOccurrenceOf(sep, false, false).trim();
        s.title = s.title.upToLastOccurrenceOf(sep, false, false).trim();
    }
}
bool arrange(Library& lib, const Cancel& cancel, std::span<const Point> previous) {
    const auto count = lib.sounds.size();
    const auto scores = classify(lib.audio, cancel);
    if (scores.empty())
        return false;
    const auto graph = neighbors(lib.audio, Metric::overall, cancel);
    if (graph.empty())
        return false;
    const auto points = layout(graph, cancel, previous);
    if (points.empty())
        return false;
    for (Index i = 0; i < count; ++i) {
        auto& s = lib.sounds[i];
        s.point = points[i];
        s.scores = scores[i];
    }
    return true;
}
void finishLibrary(Library& lib, const Cancel& cancel) {
    // Partition by a case-folded caption. Equal names always share a lane,
    // even across packs. Hash collisions still compare the full strings.
    const auto n = lib.sounds.size();
    const Index lanes = n < 4096 ? 1 : 6;
    using Bucket = std::vector<std::pair<String, Sound*>>;
    std::vector<std::array<Bucket, 6>> parts(lanes);
    parallel(lanes, 6, cancel, [&](Index lane) {
        for (Index i = n * lane / lanes; i < n * (lane + 1) / lanes; ++i) {
            auto& s = lib.sounds[i];
            s.search =
                (s.relative + " " + s.role() + " " + aliases(s.label()) + (s.confidence() < .6f ? " uncertain" : ""))
                    .toLowerCase();
            auto caption = s.caption().toLowerCase();
            const auto key = static_cast<Index>(caption.hashCode());
            parts[lane][key % lanes].emplace_back(std::move(caption), &s);
        }
    });
    parallel(lanes, 6, cancel, [&](Index lane) {
        Names names;
        names.reserve(n / lanes);
        for (auto& p : parts)
            for (auto& [key, sound] : p[lane])
                names[std::move(key)].push_back(sound);
        distinguish(names);
    });
}

Index Sound::label() const {
    return static_cast<Index>(std::max_element(scores.begin(), scores.end()) - scores.begin());
}
float Sound::confidence() const { return scores[label()]; }
String Sound::role() const { return String(kRoles[label()].data()); }
String Sound::caption() const {
    const auto sep = " " + String::charToString(0xb7) + " ";
    return (showSource ? source + sep : String()) + title + (variation.isEmpty() ? String() : sep + variation);
}
String Sound::details() const {
    return relative + "  |  " + role() + "  " + String(juce::roundToInt(confidence() * 100.f)) + "%  |  " +
           String(clip.rate / 1000.0, clip.rate % 1000 ? 1 : 0) + " kHz  |  " +
           String(static_cast<double>(clip.frames) / clip.rate, 2) + " s" +
           (clip.frames >= clip.rate * static_cast<int>(kPreviewSeconds) ? " preview" : "");
}

std::vector<std::uint8_t> matches(const Library& lib, const String& text) {
    const auto words = juce::StringArray::fromTokens(text.trim().toLowerCase(), " \t", "");
    if (words.isEmpty())
        return {};
    std::vector<std::uint8_t> filtered;
    filtered.reserve(lib.sounds.size());
    for (const auto& s : lib.sounds) {
        const bool ok = std::all_of(words.begin(), words.end(), [&](const auto& w) { return s.search.contains(w); });
        filtered.push_back(ok ? 1 : 0);
    }
    return filtered;
}
} // namespace kd
