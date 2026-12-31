// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Maps.h"
#include "Parallel.h"
#include <kd/kit_selector.h>
#include <hba/host/audio_files.h>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <map>
#include <mutex>
#include <thread>
#include <set>
#include <limits>
#include <type_traits>

namespace kd {
namespace {
using File = juce::File;
using Text = juce::String;
using Size = std::size_t;
namespace fs = std::filesystem;
constexpr auto batchSize = 256u;
constexpr int longestName = 72;
Text hex(const Digest& digest) { return Text::toHexString(digest.data(), static_cast<int>(digest.size()), 0); }
Text identity(const File& root) {
    auto path = root.getFullPathName();
    return hex(checksum(path.toRawUTF8(), path.getNumBytesAsUTF8()));
}
File records(const File& base, const File& root) { return base.getChildFile("sources").getChildFile(identity(root)); }
void check(bool ok) {
    if (!ok)
        throw DamagedIndex("Damaged local map data. Rebuild from the original folders.");
}
void save(const File& path, const void* data, Size size) {
    const std::runtime_error error("Cannot save the local index. Check free space and permissions.");
    if (!path.getParentDirectory().createDirectory())
        throw error;
    juce::TemporaryFile tmp(path, juce::TemporaryFile::useHiddenFile);
    {
        juce::FileOutputStream stream(tmp.getFile());
        if (!stream.openedOk() || !stream.write(data, size))
            throw error;
        stream.flush();
        if (stream.getStatus().failed())
            throw error;
    }
    {
        juce::MemoryMappedFile written(tmp.getFile(), juce::MemoryMappedFile::readOnly);
        if (written.getSize() != size || !written.getData() || std::memcmp(written.getData(), data, size) != 0)
            throw error;
    }
    if (!tmp.overwriteTargetFileWithTemporary())
        throw error;
}
// POSIX interprocess locks are process-scoped. Reject a concurrent writer
// from another instance in this host before opening its lock file.
class WriteLock {
    inline static std::mutex mutex;
    inline static std::set<Text> active;
    Text key;
    juce::InterProcessLock lock;

  public:
    explicit WriteLock(Text name) : key(std::move(name)), lock(key) {
        const std::lock_guard guard(mutex);
        if (active.contains(key) || !lock.enter(0))
            throw std::runtime_error("Another instance is updating this library. Please try again when it finishes.");
        active.insert(key);
    }
    ~WriteLock() {
        const std::lock_guard guard(mutex);
        lock.exit();
        active.erase(key);
    }
};
struct Writer : juce::MemoryOutputStream {
    template <typename T> void put(const T& x) {
        static_assert(std::is_trivially_copyable_v<T>);
        write(&x, sizeof x);
    }
    void commit(const File& f) {
        put(checksum(getData(), getDataSize()));
        save(f, getData(), getDataSize());
    }
};
struct Reader : juce::MemoryInputStream {
    explicit Reader(const juce::MemoryBlock& block) : Reader(block.getData(), block.getSize()) {}
    Reader(const void* bytes, Size n) : juce::MemoryInputStream(bytes, n, false) {
        check(n >= sizeof(Digest));
        setPosition(static_cast<juce::int64>(n - sizeof(Digest)));
        check(get<Digest>() == checksum(bytes, n - sizeof(Digest)));
        setPosition(0);
    }
    template <typename T> T get() {
        static_assert(std::is_trivially_copyable_v<T>);
        T x;
        check(read(&x, sizeof x) == static_cast<int>(sizeof x));
        if constexpr (std::is_same_v<T, Clip>) {
            static_assert(sizeof(Clip) == 264);
            x.reserved = 0;
        }
        return x;
    }
    // JUCE writes zero-terminated UTF-8. Bound each search by the verified
    // payload, skipping the stream's byte-at-a-time virtual read loop.
    std::string_view utf8() {
        const Size pos = static_cast<Size>(getPosition());
        const Size end = getDataSize() - sizeof(Digest);
        check(pos < end);
        const auto* begin = static_cast<const char*>(getData()) + pos;
        const auto* last = static_cast<const char*>(std::memchr(begin, 0, end - pos));
        check(last != nullptr);
        const auto length = static_cast<Size>(last - begin);
        check(length <= static_cast<Size>(std::numeric_limits<int>::max()));
        setPosition(static_cast<juce::int64>(pos + length + 1));
        return {begin, length};
    }
    Text text() {
        const auto s = utf8();
        return Text::fromUTF8(s.data(), static_cast<int>(s.size()));
    }
    void finish() { check(getNumBytesRemaining() == sizeof(Digest)); }
};
// The v16 feature bytes stay shared with Preview 06. Eligibility is independent
// and keyed by the full recording, even when two first-second embeddings coincide.
constexpr Size featureBytes = offsetof(Analysis, oneShot);
static_assert(featureBytes == 10100 && sizeof(Analysis) == featureBytes + sizeof(float));
struct Shot {
    Digest digest;
    float score;
};
using Shots = std::vector<Shot>;
File shotFile(const File& base, const Text& id) { return base.getChildFile("OneShots23").getChildFile(id + ".scores"); }
void saveShots(const File& file, const Shots& scores) {
    Writer w;
    for (const auto& s : scores)
        w.put(s);
    w.commit(file);
}
Shots loadShots(const File& file, Size limit) {
    juce::MemoryBlock block;
    if (!file.existsAsFile())
        return {};
    try {
        check(file.getSize() <= static_cast<juce::int64>(sizeof(Shot) * limit + sizeof(Digest)) &&
              file.loadFileAsData(block));
        Reader in(block);
        Shots scores;
        while (in.getNumBytesRemaining() > static_cast<juce::int64>(sizeof(Digest))) {
            auto s = in.get<Shot>();
            check(s.score >= 0.f && s.score <= 1.f);
            scores.push_back(s);
        }
        in.finish();
        return scores;
    } catch (const DamagedIndex&) {
        // A damaged optional score never takes the map or its manually assigned pads offline.
        return {};
    }
}
// A block hash covers only the v16 features. Two recordings with
// identical attacks can still have different tails. Keep both scores.
void saveBlockShots(const File& file, Shots scores) {
    const WriteLock guard("kindred-shot-" + identity(file));
    const auto existing = loadShots(file, 65536);
    if (!existing.empty()) {
        std::set<Digest> seen;
        for (const auto& row : scores)
            seen.insert(row.digest);
        for (const auto& row : existing)
            if (seen.insert(row.digest).second)
                scores.push_back(row);
    }
    saveShots(file, scores);
}

void store(const File& path, const File& root, const Source& s) {
    Writer w;
    w.writeString(root.getFullPathName());
    w.writeInt(static_cast<int>(s.files.size()));
    for (const auto& a : s.files) {
        w.writeString(a.relative);
        w.put(a.clip);
        w.put(a.block);
        w.writeInt(a.slot);
    }
    w.writeInt(static_cast<int>(s.issues.size()));
    for (const auto& i : s.issues)
        w.writeString(i);
    w.commit(path);
}
Source readSource(const File& f, const File& root) {
    juce::MemoryBlock b;
    check(f.loadFileAsData(b));
    Reader r(b);
    check(r.readString() == root.getFullPathName());
    Source s;
    const auto count = r.readInt();
    for (int i = 0; i < count; ++i) {
        auto& a = s.files.emplace_back();
        a.relative = r.readString();
        a.clip = r.get<Clip>();
        a.block = r.get<Digest>();
        a.slot = r.readInt();
        check(a.slot >= 0 && a.slot < static_cast<int>(batchSize) && a.relative.isNotEmpty() &&
              root.getChildFile("./" + a.relative).isAChildOf(root));
    }
    const int issues = r.readInt();
    for (int i = 0; i < issues; ++i) {
        check(r.getNumBytesRemaining() > static_cast<juce::int64>(sizeof(Digest)));
        s.issues.push_back(r.readString());
    }
    r.finish();
    return s;
}

// Each level is read in parallel. directory_iterator reports traversal errors;
// a lost share must never be interpreted as a successful, shorter inventory.
// A folder inside that the system refuses us is an issue of the map, as a file that can't be read is.
std::vector<Asset> inventory(const File& root, std::vector<Text>& issues, const Cancel& cancel,
                             const Progress& progress) {
    if (!root.isDirectory())
        throw std::runtime_error("Folder unavailable. Reconnect it, then choose Map again or Map a Folder in Maps.");
    std::vector<File> dirs{root};
    std::vector<Asset> files;
    std::mutex lock;
    const auto relative = [prefix = root.getFullPathName().length()](const File& path) {
        return path.getFullPathName().substring(prefix).trimCharactersAtStart(File::getSeparatorString());
    };
    if (progress)
        progress(Stage::discover, 0, 0);
    while (!dirs.empty()) {
        std::vector<File> next;
        parallel(dirs.size(), 6, cancel, [&](Size i) {
            const fs::path directory(reinterpret_cast<const char8_t*>(dirs[i].getFullPathName().toRawUTF8()));
            std::error_code failure;
            const fs::directory_iterator listing(directory, failure);
            // macOS refuses a folder its privacy settings guard as an operation not permitted.
            const bool refused =
                failure == std::errc::permission_denied || failure == std::errc::operation_not_permitted;
            if (refused && dirs[i] != root) {
                const std::lock_guard guard(lock);
                issues.push_back(relative(dirs[i]) + Text::fromUTF8("  —  This folder can't be read."));
                return;
            }
            if (failure)
                throw std::runtime_error(("Could not read " + dirs[i].getFullPathName() +
                                          ". Check the folder, then choose Map again or Map a Folder in Maps.")
                                             .toStdString());
            std::vector<Asset> items;
            std::vector<File> children;
            for (const auto& entry : listing) {
                if (cancel && cancel())
                    return;
                const auto name = entry.path().filename().u8string();
                if (name.empty() || name.front() == u8'.' || entry.is_symlink())
                    continue;
                const auto path =
                    dirs[i].getChildFile("./" + Text::fromUTF8(reinterpret_cast<const char*>(name.c_str())));
                if (entry.is_directory())
                    children.push_back(path);
                else if (entry.is_regular_file() && hba::host::isAudioFile(path.getFileName().toStdString())) {
                    Asset a;
                    a.relative = relative(path);
                    a.clip.bytes = path.getSize();
                    a.clip.modified = path.getLastModificationTime().toMilliseconds();
                    items.push_back(std::move(a));
                }
            }
            std::lock_guard guard(lock);
            next.insert(next.end(), children.begin(), children.end());
            files.insert(files.end(), items.begin(), items.end());
            if (progress && !items.empty())
                progress(Stage::discover, files.size(), 0);
        });
        if (cancel && cancel())
            return {};
        dirs = std::move(next);
    }
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.relative < b.relative; });
    return files;
}
} // namespace
File Maps::directory() {
    return File::getSpecialLocation(File::userApplicationDataDirectory)
#if JUCE_MAC
        .getChildFile("Application Support")
#endif
        .getChildFile("Human Being Audio")
        .getChildFile("Kindred")
        .getChildFile("Maps16-02");
}
Source Maps::source(const File& root) const { return readSource(records(base, root).getChildFile("current"), root); }
std::optional<Source> Maps::ingest(const File& root, const Cancel& cancel, const Progress& progress,
                                   Update mode) const {
    const auto dir = records(base, root);
    const WriteLock writer("kindred-source-" + identity(dir));
    const auto snapshot = dir.getChildFile("current");
    std::map<Text, Asset> previous;
    auto include = [&](Source s) {
        for (const auto& a : s.files)
            previous[a.relative] = a;
    };
    if (mode != Update::rebuild && snapshot.existsAsFile())
        include(source(root));
    const auto batches = dir.findChildFiles(File::findFiles, false, "*.batch");
    if (mode != Update::rebuild)
        for (const auto& f : batches)
            include(readSource(f, root));
    Source result;
    auto files = inventory(root, result.issues, cancel, progress);
    if (cancel && cancel())
        return {};
    if (files.empty())
        throw std::runtime_error(
            ("No supported audio in this folder." + (result.issues.empty() ? Text{} : " " + result.issues.front()))
                .toStdString());
    std::vector<Size> todo;
    for (Size i = 0; i < files.size(); ++i) {
        auto& a = files[i];
        const auto old = previous.find(a.relative);
        if (old != previous.end() && old->second.clip.bytes == a.clip.bytes &&
            old->second.clip.modified == a.clip.modified) {
            a = old->second;
            ++result.hits;
        } else
            todo.push_back(i);
    }
    auto done = result.hits;
    if (progress)
        progress(Stage::analyze, done, files.size());
    const auto& model = installedModel();
    std::mutex lock;
    std::vector<Analysis> analyses;
    std::vector<Size> pending;
    auto flush = [&] {
        if (pending.empty())
            return;
        juce::MemoryOutputStream features;
        Shots scores;
        for (Size n = 0; n < pending.size(); ++n) {
            features.write(&analyses[n], featureBytes);
            scores.push_back({files[pending[n]].clip.digest, analyses[n].oneShot});
        }
        const auto key = checksum(features.getData(), features.getDataSize());
        const auto block = base.getChildFile("blocks").getChildFile(hex(key));
        if (mode == Update::rebuild || !block.existsAsFile())
            save(block, features.getData(), features.getDataSize());
        saveBlockShots(shotFile(base, hex(key)), std::move(scores));
        Source journal;
        for (const auto index : pending) {
            auto& a = files[index];
            a.block = key;
            a.slot = static_cast<int>(journal.files.size());
            journal.files.push_back(a);
        }
        store(dir.getChildFile(juce::Uuid().toString() + ".batch"), root, journal);
        pending.clear();
        analyses.clear();
    };
    parallel(todo.size(), std::clamp(std::thread::hardware_concurrency(), 1u, 12u), cancel, [&](Size j) {
        thread_local Analyzer analyzer(model);
        auto& a = files[todo[j]];
        Sound sound;
        sound.path = root.getChildFile("./" + a.relative);
        sound.clip = a.clip;
        Analysis audio{};
        Text error;
        try {
            measure(analyzer, sound, audio);
        } catch (const std::invalid_argument& e) {
            if (!current(sound))
                throw std::runtime_error(
                    "A file changed or became unavailable. Choose Map again or Map a Folder in Maps to resume.");
            error = Text::fromUTF8(e.what());
        }
        std::lock_guard guard(lock);
        result.bytes += a.clip.bytes;
        if (error.isEmpty()) {
            a.clip = sound.clip;
            pending.push_back(todo[j]);
            analyses.push_back(audio);
            if (pending.size() == batchSize)
                flush();
        } else
            result.issues.push_back(a.relative + Text::fromUTF8("  —  ") + error);
        ++done;
        if (progress && (done % 32 == 0 || done == files.size()))
            progress(Stage::analyze, done, files.size());
    });
    flush();
    if (cancel && cancel())
        return {};
    std::erase_if(files, [](const auto& a) { return a.clip.frames == 0; });
    std::sort(result.issues.begin(), result.issues.end());
    result.files = std::move(files);
    if (result.files.empty() || !root.isDirectory())
        throw std::runtime_error("No readable samples. Check the folder.");
    store(snapshot, root, result);
    for (const auto& f : dir.findChildFiles(File::findFiles, false, "*.batch"))
        f.deleteFile();
    return result;
}

namespace {
bool identifier(const Text& id) { return id.length() == 32 && id.containsOnly("0123456789abcdef"); }
File catalog(const File& base) { return base.getChildFile("catalog"); }
File entry(const File& base, const Text& id) {
    if (!identifier(id))
        throw std::invalid_argument("Invalid map identifier.");
    return catalog(base).getChildFile(id + ".map");
}
File revision(const File& base, const MapInfo& info) {
    check(identifier(info.revision));
    return base.getChildFile("revisions").getChildFile(info.revision);
}
void writeInfo(const File& base, const MapInfo& info) {
    Writer w;
    w.writeString(info.id);
    w.writeString(info.name);
    w.writeString(info.revision);
    w.writeInt(static_cast<int>(info.count));
    w.writeInt(static_cast<int>(info.roots.size()));
    for (const auto& root : info.roots)
        w.writeString(root.getFullPathName());
    w.commit(entry(base, info.id));
}
void validate(const MapInfo& map, const std::vector<MapInfo>& all) {
    if (map.name.isEmpty() || map.name.length() > longestName || map.name.containsAnyOf("\r\n\t"))
        throw std::invalid_argument("Name the map using up to 72 characters.");
    if (map.roots.empty())
        throw std::invalid_argument("Choose at least one folder.");
    for (const auto& other : all)
        if (map.id != other.id && map.name.equalsIgnoreCase(other.name))
            throw std::invalid_argument("This map name is in use. Choose another name.");
    for (Size i = 0; i < map.roots.size(); ++i) {
        const auto& root = map.roots[i];
        for (Size j = 0; j < i; ++j) {
            const auto& other = map.roots[j];
            if (root == other || root.isAChildOf(other) || other.isAChildOf(root))
                throw std::invalid_argument("These folders overlap. Choose each source only once.");
        }
    }
}
struct Ref {
    Digest block;
    int slot;
    bool operator==(const Ref&) const = default;
};
using Refs = std::vector<Ref>;

// The same analysis blocks back any number of maps. Only the contextual
// scores, positions and small display records are specific to a revision.
bool hydrate(const File& base, Library& lib, const Refs& refs, const Cancel& cancel) {
    using Batch = std::pair<Digest, std::vector<Size>>;
    std::map<Digest, Size> seen;
    std::vector<Batch> batches;
    for (Size i = 0; i < refs.size(); ++i) {
        const auto& key = refs[i].block;
        auto [it, added] = seen.emplace(key, batches.size());
        if (added)
            batches.emplace_back(key, std::vector<Size>{});
        batches[it->second].second.push_back(i);
    }
    lib.audio.allocate(refs.size());
    std::atomic<Size> completed{};
    parallel(batches.size(), 8, cancel, [&](Size j) {
        const auto& [key, indices] = batches[j];
        const File f = base.getChildFile("blocks").getChildFile(hex(key));
        const juce::MemoryMappedFile data(f, juce::MemoryMappedFile::readOnly);
        const auto n = data.getSize();
        check(data.getData() && n > 0 && n <= batchSize * featureBytes && n % featureBytes == 0 &&
              checksum(data.getData(), n) == key);
        const auto scores = loadShots(shotFile(base, hex(key)), 65536);
        for (const auto i : indices) {
            const Size slot = static_cast<Size>(refs[i].slot);
            check(slot < n / featureBytes);
            std::memcpy(static_cast<void*>(&lib.audio.construct(i)),
                        static_cast<const char*>(data.getData()) + slot * featureBytes, featureBytes);
            const auto& digest = lib.sounds[i].clip.digest;
            if (slot < scores.size() && scores[slot].digest == digest)
                lib.audio[i].oneShot = scores[slot].score;
            else if (const auto row = std::ranges::find(scores, digest, &Shot::digest); row != scores.end())
                lib.audio[i].oneShot = row->score;
        }
        ++completed;
    });
    return completed == batches.size() && (!cancel || !cancel());
}
// For an older map, assume every untested sound would pass. Evaluate only
// candidates inside those optimistic shortlists, then refill until all six
// shortlists have no unknowns. A lower-ranked sound can no longer displace
// any of them. This is exactly the same selector as scoring the entire map.
void eligibility(const File& base, Library& lib, const Cancel& cancel, bool upgrade, const Text& reuse = {},
                 const Progress& progress = {}) {
    // Never touch the source for an ordinary open or a new view of cached folders.
    if (std::ranges::none_of(lib.audio, [](const auto& a) { return a.oneShot == kUncheckedShot; }))
        return;
    const File path = shotFile(base, lib.mapId);
    const auto prior = loadShots(reuse.isEmpty() ? path : shotFile(base, reuse), 1000000);
    std::map<Digest, float> scores;
    for (const auto& row : prior)
        scores[row.digest] = row.score;
    for (Size i = 0; i < lib.audio.size(); ++i) {
        const auto found = scores.find(lib.sounds[i].clip.digest);
        if (found != scores.end())
            lib.audio[i].oneShot = found->second;
    }
    const auto saveChecked = [&] {
        Shots checked;
        for (const auto& [digest, score] : scores)
            checked.push_back({digest, score});
        saveShots(path, checked);
    };
    KitSelector selector;
    const auto clip = [&](Size i) {
        const auto& a = lib.audio[i];
        return KitSelector::Clip{a.category, lib.sounds[i].scores, a.tone, lib.sounds[i].clip.kitScore(a.oneShot)};
    };
    if (!upgrade) {
        if (reuse.isNotEmpty() && !prior.empty())
            saveChecked();
        selector.build(lib.sounds.size(), [&](Size i) {
            auto c = clip(i);
            if (c.oneShot == kUncheckedShot)
                c.oneShot = 1.f;
            return c;
        });
        selector.forEachCandidate([&](Size i) {
            if (lib.audio[i].oneShot == kUncheckedShot)
                lib.notice = "Choose Map again in Maps so New kit can pick from this map.";
        });
        return;
    }
    std::atomic<Size> checked{};
    Size saved = 0;
    selector.qualify(lib.sounds.size(), clip, [&](const auto& todo) {
        if (cancel && cancel())
            return false;
        parallel(todo.size(), 6, cancel, [&](Size j) {
            const auto i = todo[j];
            const float score = checkOneShot(lib.sounds[i]);
            if (!(score >= 0.f && score <= 1.f))
                throw std::runtime_error(
                    "A kit sound changed or is offline. Reconnect it, then Map again or Map a Folder in Maps.");
            lib.audio[i].oneShot = score;
            const auto done = ++checked;
            if (progress)
                progress(Stage::qualify, done, 0);
        });
        for (auto i : todo)
            if (lib.audio[i].oneShot != kUncheckedShot)
                scores[lib.sounds[i].clip.digest] = lib.audio[i].oneShot;
        if (checked - saved >= std::max<Size>(256, saved)) {
            saveChecked();
            saved = checked.load();
        }
        return !cancel || !cancel();
    });
    if (checked != saved)
        saveChecked();
}
// An earlier index recorded rejected files in worker completion order. Preserve
// the existing view if only that order changed. A new path or reason still counts.
bool sameNotes(const std::vector<Text>& a, const std::vector<Text>& b) {
    if (a.size() != b.size())
        return false;
    if (a == b)
        return true;
    auto sorted = [](auto values) {
        std::sort(values.begin(), values.end());
        return values;
    };
    return sorted(a) == sorted(b);
}
void storeView(const File& file, const Library& lib, const Refs& refs) {
    Writer w;
    w.writeString(lib.mapId);
    w.writeInt(static_cast<int>(lib.sounds.size()));
    for (Size i = 0; i < refs.size(); ++i) {
        const auto& s = lib.sounds[i];
        w.writeString(s.path.getFullPathName());
        w.writeString(s.relative);
        w.put(s.clip);
        w.put(s.scores);
        w.put(s.point);
        w.put(refs[i].block);
        w.writeInt(refs[i].slot);
    }
    w.writeInt(static_cast<int>(lib.duplicates));
    w.writeInt(static_cast<int>(lib.failures));
    for (const auto& issue : lib.issues)
        w.writeString(issue);
    w.commit(file);
}
bool readView(const File& file, Library& lib, const MapInfo& map, Refs& refs, const Cancel& cancel,
              const File& loadFrom = {}) {
    if (cancel && cancel())
        return false;
    const juce::MemoryMappedFile b(file, juce::MemoryMappedFile::readOnly);
    check(b.getData() && b.getSize() <= std::numeric_limits<std::uint32_t>::max());
    struct Names {
        std::string_view path, relative;
    };
    std::vector<Names> names;
    const bool open = loadFrom != File{};
    Reader r(b.getData(), b.getSize());
    constexpr Size minimumRow = 2 + sizeof(Clip) + sizeof(Scores) + sizeof(Point) + sizeof(Digest) + 4;
    check(r.text() == map.id && static_cast<Size>(r.readInt()) == map.count && map.count > 0 &&
          map.count <= static_cast<Size>(r.getNumBytesRemaining()) / minimumRow);
    if (cancel && cancel())
        return false;
    names.reserve(map.count);
    lib.sounds.reserve(map.count);
    refs.reserve(map.count);
    for (Size i = 0; i < map.count; ++i) {
        if (i % 256 == 0 && cancel && cancel())
            return false;
        auto& s = lib.sounds.emplace_back();
        names.push_back({r.utf8(), r.utf8()});
        s.clip = r.get<Clip>();
        s.scores = r.get<Scores>();
        s.point = r.get<Point>();
        refs.push_back({r.get<Digest>(), r.readInt()});
    }
    lib.duplicates = static_cast<Size>(r.readInt());
    lib.failures = static_cast<Size>(r.readInt());
    check(lib.duplicates <= b.getSize() && lib.failures <= b.getSize());
    for (Size i = 0; i < lib.duplicates + lib.failures; ++i) {
        check(r.getNumBytesRemaining() > static_cast<juce::int64>(sizeof(Digest)));
        lib.issues.push_back(r.text());
    }
    r.finish();
    if (cancel && cancel())
        return false;
    // Only disjoint fields of each sound are written. No view or mapped
    // string escapes this worker, including on cancellation or an exception.
    bool loaded = !open;
    bool described = false;
    parallel(open ? 2 : 1, 2, cancel, [&](Size task) {
        if (task) {
            loaded = hydrate(loadFrom, lib, refs, cancel);
            if (loaded)
                eligibility(loadFrom, lib, cancel, false);
            return;
        }
        parallel((map.count + batchSize - 1) / batchSize, 6, cancel, [&](Size group) {
            const auto end = std::min(map.count, (group + 1) * batchSize);
            for (Size i = group * batchSize; i < end; ++i) {
                auto& s = lib.sounds[i];
                const auto& [path, relative] = names[i];
                const auto full = Text::fromUTF8(path.data(), static_cast<int>(path.size()));
                check(File::isAbsolutePath(full));
                s.path = File(full);
                const auto root =
                    std::ranges::find_if(map.roots, [&](const auto& folder) { return s.path.isAChildOf(folder); });
                check(root != map.roots.end());
                s.root = static_cast<Size>(root - map.roots.begin());
                s.relative = Text::fromUTF8(relative.data(), static_cast<int>(relative.size()));
                if (open)
                    describe(s);
            }
        });
        if (cancel && cancel())
            return;
        if (open)
            finishLibrary(lib, cancel);
        described = true;
    });
    return loaded && described && (!cancel || !cancel());
}
MapInfo readInfo(const juce::MemoryBlock& b, const Text& id) {
    Reader r(b);
    MapInfo result;
    result.id = r.readString();
    result.name = r.readString();
    result.revision = r.readString();
    result.count = static_cast<Size>(r.readInt());
    const auto n = r.readInt();
    check(result.id == id && identifier(result.revision) && result.name.isNotEmpty() && n > 0);
    for (int i = 0; i < n; ++i) {
        const Text root = r.readString();
        check(File::isAbsolutePath(root));
        result.roots.emplace_back(root);
    }
    r.finish();
    return result;
}
} // namespace

Text mapName(const File& folder, const std::vector<MapInfo>& all) {
    const auto clean = [](const Text& s) { return s.replaceCharacters("\r\n\t", "   ").trim(); };
    auto name = clean(folder.getFileName());
    if (name.isEmpty()) // a drive's root, "E:\"
        name = clean(folder.getFullPathName().trimCharactersAtEnd("/\\"));
    if (name.isEmpty() || name.containsAnyOf("/\\"))
        name = "Sounds";
    const auto parent = folder.isRoot() // whose parent is itself
                            ? Text{}
                            : clean(folder.getParentDirectory().getFileName()).substring(0, 32).trimEnd();
    const auto above = parent.isEmpty() ? Text{} : " (" + parent + ")";
    // The end is what tells it apart, so a long folder's name is cut before it.
    const auto ending = [&](const Text& end) { return name.substring(0, longestName - end.length()).trimEnd() + end; };
    const auto taken = [&](const Text& s) {
        return std::ranges::any_of(all, [&](const auto& map) { return s.equalsIgnoreCase(map.name); });
    };
    auto result = ending({});
    for (int n = 1; taken(result); ++n)
        result = ending(n == 1 ? above : above + " " + Text(n));
    return result;
}
MapInfo Maps::info(const Text& id) const {
    juce::MemoryBlock b;
    if (!entry(base, id).loadFileAsData(b))
        throw std::runtime_error("This map is unavailable. Open Maps to choose another.");
    try {
        return readInfo(b, id);
    } catch (const DamagedIndex&) {
        throw DamagedEntry("This map's record is damaged. Choose Map a Folder in Maps to map it again.");
    }
}
std::vector<MapInfo> Maps::list() const {
    std::vector<MapInfo> result;
    for (const auto& path : catalog(base).findChildFiles(File::findFiles | File::ignoreHiddenFiles, false, "*.map")) {
        const auto id = path.getFileNameWithoutExtension();
        if (!identifier(id))
            continue;
        try {
            result.push_back(info(id));
        } catch (const DamagedEntry&) {
            result.push_back({id, "Damaged map " + id.substring(0, 6), {}});
        } catch (const std::runtime_error&) {
            // It can't be read, or another instance forgot it since the folder was listed.
        }
    }
    std::sort(result.begin(), result.end(),
              [](const auto& a, const auto& b) { return a.name.compareNatural(b.name) < 0; });
    return result;
}
void Maps::rename(const Text& id, Text name) const {
    const WriteLock guard("kindred-catalog-" + identity(base));
    auto map = info(id);
    map.name = name.trim();
    validate(map, list());
    writeInfo(base, map);
}
void Maps::remove(const Text& id) const {
    const WriteLock guard("kindred-catalog-" + identity(base));
    if (!entry(base, id).deleteFile())
        throw std::runtime_error(
            ("Could not forget this map. Check the permissions of " + catalog(base).getFullPathName() + ".")
                .toStdString());
}

std::shared_ptr<Library> Maps::open(const Text& id, const Cancel& cancel) const {
    const auto map = info(id);
    auto lib = std::make_shared<Library>();
    lib->location = map.roots.front();
    lib->mapName = map.name;
    lib->mapId = id;
    lib->roots = map.roots;
    lib->mapRevision = map.revision;
    Refs refs;
    if (!readView(revision(base, map), *lib, map, refs, cancel, base))
        return {};
    if (cancel && cancel())
        return {};
    lib->hits = lib->sounds.size();
    return lib;
}

std::shared_ptr<Library> Maps::qualify(const Text& id, const Cancel& cancel, const Progress& progress) const {
    const WriteLock guard("kindred-map-" + identity(entry(base, id)));
    auto lib = open(id, cancel);
    if (!lib)
        return {};
    lib->notice.clear();
    eligibility(base, *lib, cancel, true, {}, progress);
    return cancel && cancel() ? nullptr : lib;
}
std::shared_ptr<Library> Maps::build(MapInfo map, const Cancel& cancel, const Progress& progress, Update mode) const {
    const bool create = map.id.isEmpty();
    if (create)
        map.id = juce::Uuid().toString();
    else
        map = info(map.id);
    const WriteLock writer("kindred-map-" + identity(entry(base, map.id)));
    map.name = map.name.trim();
    const bool unnamed = map.name.isEmpty() && !map.roots.empty();
    if (unnamed)
        map.name = mapName(map.roots.front(), list());
    validate(map, list());
    auto lib = std::make_shared<Library>();
    lib->location = map.roots.front();
    lib->mapName = map.name;
    lib->mapId = map.id;
    lib->roots = map.roots;
    std::map<Digest, Size> seen;
    Refs refs;
    for (Size index = 0; index < map.roots.size(); ++index) {
        const auto& root = map.roots[index];
        // A folder that is here may have changed since its list was saved.
        const bool cached =
            mode == Update::cached && !root.isDirectory() && records(base, root).getChildFile("current").existsAsFile();
        auto src = cached ? std::optional<Source>(source(root)) : ingest(root, cancel, progress, mode);
        if (!src || (cancel && cancel()))
            return {};
        const bool sameName = std::count_if(map.roots.begin(), map.roots.end(), [&](const auto& folder) {
                                  return folder.getFileName().equalsIgnoreCase(root.getFileName());
                              }) > 1;
        const auto prefix =
            map.roots.size() == 1 ? Text{} : (sameName ? root.getFullPathName() : root.getFileName()) + "/";
        lib->hits += cached ? src->files.size() : src->hits;
        lib->failures += src->issues.size();
        for (const auto& issue : src->issues)
            lib->issues.push_back(prefix + issue);
        for (const auto& a : src->files) {
            const auto [where, added] = seen.emplace(a.clip.digest, refs.size());
            if (!added) {
                ++lib->duplicates;
                lib->issues.push_back(prefix + a.relative + Text::fromUTF8("  —  duplicate of ") +
                                      lib->sounds[where->second].relative);
                continue;
            }
            auto& s = lib->sounds.emplace_back();
            s.root = index;
            s.path = root.getChildFile("./" + a.relative);
            s.relative = prefix + a.relative;
            s.clip = a.clip;
            describe(s);
            refs.push_back({a.block, a.slot});
        }
    }
    if (lib->sounds.empty())
        throw std::runtime_error("No readable samples in these folders.");
    if (progress)
        progress(Stage::arrange, 0, refs.size());
    if (!hydrate(base, *lib, refs, cancel))
        return {};
    std::vector<Point> previous;
    bool unchanged = false, reuseView = false;
    if (!create && mode != Update::rebuild) {
        Library prior;
        Refs old;
        if (!readView(revision(base, map), prior, map, old, cancel))
            return {};
        const auto nan = std::numeric_limits<float>::quiet_NaN();
        previous.assign(refs.size(), {nan, nan});
        unchanged = prior.sounds.size() == refs.size();
        for (const auto& s : prior.sounds) {
            const auto it = seen.find(s.clip.digest);
            if (it == seen.end()) {
                unchanged = false;
                continue;
            }
            previous[it->second] = s.point;
            lib->sounds[it->second].point = s.point;
            lib->sounds[it->second].scores = s.scores;
        }
        // Scores and positions above are inherited by digest. The saved order,
        // exact source paths, metadata and analysis references must still match.
        reuseView = unchanged && old == refs && prior.duplicates == lib->duplicates &&
                    prior.failures == lib->failures &&
                    std::ranges::equal(prior.sounds, lib->sounds,
                                       [](const Sound& a, const Sound& b) {
                                           return a.path.getFullPathName() == b.path.getFullPathName() &&
                                                  a.relative == b.relative && a.clip == b.clip;
                                       }) &&
                    sameNotes(prior.issues, lib->issues);
        if (reuseView)
            lib->issues = std::move(prior.issues);
    }
    if (!unchanged && !arrange(*lib, cancel, previous))
        return {};
    if (cancel && cancel())
        return {};
    Text reuse;
    if (create && mode == Update::cached) {
        for (const auto& other : list())
            if (other.roots == map.roots && shotFile(base, other.id).existsAsFile()) {
                reuse = other.id;
                break;
            }
    }
    eligibility(base, *lib, cancel, mode != Update::cached, reuse, progress);
    if (cancel && cancel())
        return {};
    finishLibrary(*lib);
    if (progress)
        progress(Stage::save, 0, refs.size());
    const auto prior = map.revision;
    map.count = refs.size();
    if (reuseView) {
        if (cancel && cancel())
            return {};
        const auto latest = info(map.id);
        if (latest.revision != prior)
            throw std::runtime_error("The map changed while refreshing.");
        lib->mapRevision = prior;
        lib->mapName = latest.name;
        return lib;
    }
    map.revision = lib->mapRevision = juce::Uuid().toString();
    storeView(revision(base, map), *lib, refs);
    const WriteLock guard("kindred-catalog-" + identity(base));
    if (cancel && cancel()) {
        revision(base, map).deleteFile();
        return {};
    }
    if (!create) {
        const auto current = info(map.id);
        if (current.revision != prior)
            throw std::runtime_error("This map has changed. Open the current revision.");
        map.name = lib->mapName = current.name;
    } else if (unnamed) // another instance may have taken the name meanwhile
        map.name = lib->mapName = mapName(map.roots.front(), list());
    validate(map, list());
    writeInfo(base, map);
    return lib;
}
} // namespace kd
