// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Browser.h"
#include <kd/kit_selector.h>
#include <hba/core/hash.h>
#include <hba/core/history.h>
#include "PreviewCache.h"
#include "Parallel.h"
#include "Favourites.h"
#include "Listing.h"
#include <new>
#include <numeric>
#include <hba/host/latest_render.h>
#include "KitFile.h"
#include <kd/patterns.h>
#include <hba/host/offline_export.h>
#include <hba/host/preset_bank.h>
#include <hba/host/preset_files.h>
#include <hba/host/system_trash.h>
#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <utility>
#include <list>
#include <map>

namespace kd {
namespace {
using Path = juce::File;
using Text = juce::String;
using Generation = std::uint64_t;
using MapData = std::shared_ptr<const Library>;

// Share a verified immutable revision between processors in the same host.
// The registry owns no snapshots. Only the active browser and its two most
// recently used neighbours can retain them, and the latter are RAM-bounded.
class MapPool {
    struct Entry {
        std::mutex mutex;
        std::weak_ptr<const Library> value;
    };
    using Handle = std::shared_ptr<Entry>;
    static Handle handle(const Text& key) {
        static std::mutex lock;
        static std::map<Text, std::weak_ptr<Entry>> registry;
        const std::lock_guard guard(lock);
        std::erase_if(registry, [](const auto& pair) { return pair.second.expired(); });
        auto& slot = registry[key];
        if (auto current = slot.lock())
            return current;
        auto fresh = std::make_shared<Entry>();
        slot = fresh;
        return fresh;
    }
    struct Revision {
        Handle handle;
        MapData data;
    };
    std::list<Revision> recent;

  public:
    MapData get(const Maps& maps, const Text& id, const Cancel& cancel, MapData built = {}) {
        const auto info = maps.info(id);
        auto shared = handle(maps.baseDirectory().getFullPathName() + "/" + id + "/" + info.revision);
        MapData lib;
        {
            const std::lock_guard guard(shared->mutex);
            if (cancel())
                return {};
            lib = shared->value.lock();
            if (!lib || lib->mapName != info.name || lib->notice.isNotEmpty()) {
                lib = built && built->mapRevision == info.revision && built->mapName == info.name
                          ? std::move(built)
                          : maps.open(id, cancel);
                if (!lib || lib->mapRevision != info.revision)
                    return lib;
                shared->value = lib;
            }
        }
        recent.remove_if([&](const auto& r) { return r.data->mapId == id; });
        recent.push_front({shared, lib});
        const auto mb = std::min(3072, juce::SystemStats::getMemorySizeInMegabytes() / 40);
        auto remaining = static_cast<Id>(std::max(0, mb)) * 1024 * 1024;
        auto it = recent.begin();
        for (unsigned i = 0; i < 3 && it != recent.end(); ++i) {
            const auto bytes = it->data->sounds.size() * (sizeof(Analysis) + sizeof(Sound) + 1024);
            if (bytes > remaining && i > 0)
                break;
            remaining -= std::min(remaining, bytes);
            ++it;
        }
        recent.erase(it, recent.end());
        return lib;
    }
};

struct Load {
    Generation ticket{};
    Path path;
    ScanMode mode{};
    MapInfo map;
};
using Pads = std::array<Id, kPads>;
static_assert(KitSelector::kPadCount == kPads && KitSelector::kDrumPads == kFlex);
KitSelector::Families familiesOf(const Labels& labels) {
    KitSelector::Families out{};
    for (Id i = 0; i < kPads; ++i)
        out[i] = labels[i];
    return out;
}
// The tempo the beat plays at: the host's while the kit follows one that reports it.
double beatTempo(const Params& p, const Sampler& sampler) {
    return p.on(ParamId::followHost) ? sampler.tempo() : static_cast<double>(p[ParamId::tempo]);
}
// A new sound on a pad plays from its whole file.
void resetRegion(Params& p, Id pad) {
    for (const auto f : {PadField::start, PadField::end, PadField::loop})
        p[padParam(static_cast<int>(pad), f)] = spec(padParam(static_cast<int>(pad), f)).def;
}
KitSelector::Locks onlyPad(Id pad) {
    KitSelector::Locks fixed;
    fixed.fill(true);
    fixed[pad] = false;
    return fixed;
}

Text digest(const Sound& s) {
    return Text::toHexString(s.clip.digest.data(), static_cast<int>(s.clip.digest.size()), 0);
}
} // namespace
// A pad must never retain a whole map. Keep just the source identity, display metadata and pad spectrum. Only a
// local, checksum-verified record may supply a path for a pad that is absent from the recalled map.
struct PadReference {
    Sound sound;
    Profile profile;
    juce::MemoryBlock record;
    Text key;

    static Text identity(const juce::MemoryBlock& bytes) {
        auto sum = checksum(bytes.getData(), bytes.getSize());
        return Text::toHexString(sum.data(), static_cast<int>(sum.size()), 0);
    }
    static auto from(const Library& lib, Id id) { return of(lib.sounds[id], lib.audio[id].profile); }
    static std::shared_ptr<PadReference> of(const Sound& s, const Profile& profile) {
        auto pad = std::make_shared<PadReference>();
        pad->sound = s;
        pad->profile = profile;
        {
            juce::MemoryOutputStream out(pad->record, false);
            out.writeString(s.path.getFullPathName());
            out.writeString(s.relative);
            out.writeString(s.title);
            out.writeString(s.source);
            out.writeString(s.variation);
            out.writeBool(s.showSource);
            out.write(&s.clip, sizeof s.clip);
            out.write(&pad->profile, sizeof pad->profile);
        }
        pad->key = identity(pad->record);
        return pad;
    }
    static std::shared_ptr<const PadReference> recall(const Path& dir, const Text& key, const Text& hash) {
        if (key.length() != 64 || !key.containsOnly("0123456789abcdef"))
            return {};
        auto pad = std::make_shared<PadReference>();
        const auto file = dir.getChildFile(key);
        if (file.getSize() > 131072 || !file.loadFileAsData(pad->record) || identity(pad->record) != key)
            return {};
        juce::MemoryInputStream in(pad->record, false);
        const auto path = in.readString();
        if (!Path::isAbsolutePath(path))
            return {};
        auto& s = pad->sound;
        s.path = Path(path);
        s.relative = in.readString();
        s.title = in.readString();
        s.source = in.readString();
        s.variation = in.readString();
        s.showSource = in.readBool();
        if (in.read(&s.clip, sizeof s.clip) != sizeof s.clip ||
            in.read(&pad->profile, sizeof pad->profile) != sizeof pad->profile || !in.isExhausted() ||
            digest(s) != hash)
            return {};
        pad->key = key;
        return pad;
    }
};
namespace {
using References = std::array<std::shared_ptr<const PadReference>, kPads>;
struct KitJob {
    Generation ticket{};
    References references;
    Labels labels{};
    bool prepare{};
};
struct Loaded {
    KitSelector selector;
    Generation ticket{};
    MapData library;
    Text error;
    bool rebuild{};
};
struct Find {
    Generation ticket{};
    MapData library;
    Id pin{};
    Match match{};
    Text query;
};
struct Result {
    Generation ticket{};
    std::vector<std::uint8_t> mask;
    Id count{};
    Group slots;
    Text error;
    std::array<float, kBankSize> distance{};
};

struct Job {
    Generation ticket{}, bank{}, solo{};
    MapData library;
    Group slots{};
    Id play = none;
};
// The Maps sheet can include a stalled share. Check the open map independently and publish each root as it answers.
class FolderWatch {
    enum class Status { pending, here, away };
    struct Batch {
        std::atomic<bool> cancelled{};
        std::map<Path, std::atomic<Status>> roots;
    };
    std::shared_ptr<Batch> pending;
    std::set<Path> away;
    double started{};
    hba::host::LatestRender<std::shared_ptr<Batch>, Batch> worker{[](const auto& batch) {
        std::vector<decltype(batch->roots.begin())> paths;
        for (auto it = batch->roots.begin(); it != batch->roots.end(); ++it)
            paths.push_back(it);
        parallel(
            paths.size(), 3, [&] { return batch->cancelled.load(); },
            [&](Id i) {
                const auto path = paths[i];
                path->second.store(path->first.isDirectory() ? Status::here : Status::away);
            });
        return batch;
    }};

  public:
    ~FolderWatch() { reset(); }
    void reset() {
        if (pending)
            pending->cancelled = true;
        pending.reset();
        started = 0;
    }
    bool due(double now) const { return !pending && (started == 0 || now - started >= 4000); }
    void check(double now, const std::set<Path>& roots) {
        started = now;
        std::erase_if(away, [&](const auto& root) { return !roots.contains(root); });
        if (roots.empty())
            return;
        pending = std::make_shared<Batch>();
        for (const auto& root : roots)
            pending->roots.try_emplace(root, Status::pending);
        worker.request(pending);
    }
    bool update() {
        if (!pending)
            return false;
        bool done = true, moved = false;
        for (const auto& [root, state] : pending->roots) {
            switch (state.load()) {
            case Status::away:
                moved |= away.insert(root).second;
                break;
            case Status::here:
                moved |= away.erase(root) != 0;
                break;
            case Status::pending:
                done = false;
                break;
            }
        }
        if (done || worker.failed())
            pending.reset();
        return moved;
    }
    bool offline(const Path& root) const { return away.contains(root); }
    bool slow(const Path& root) const {
        if (!pending || juce::Time::getMillisecondCounterHiRes() - started < 750)
            return false;
        const auto it = pending->roots.find(root);
        return it != pending->roots.end() && it->second.load() == Status::pending;
    }
};
struct Prepared {
    std::array<bool, kPads> failed{};
    bool changedFile{};
    KitAudio sounds{};
    Text notice;
    Generation ticket{};
    Text error;
};
using preview::Decoded;
using preview::Previews;

Path indexDirectory() {
    return Path::getSpecialLocation(Path::userApplicationDataDirectory)
#if JUCE_MAC
        .getChildFile("Caches")
#endif
        .getChildFile("Human Being Audio")
        .getChildFile("Kindred")
        .getChildFile("Index");
}
} // namespace

struct Browser::Work {
    Engine& engine;
    Sampler& sampler;
    KitSelector selector;
    Pads pads;
    References references{};
    // The labels the bank was last built with.
    Labels built = defaultLabels();
    std::shared_ptr<const PadReference> clipboard;
    // Undo restores the kit exactly, but a fresh roll should explore other choices before offering a rejected hit
    // again.
    KitSelector::Cycle cycle;
    std::uint64_t rng = static_cast<std::uint64_t>(juce::Random::getSystemRandom().nextInt64());
    std::atomic<Generation> kitId{};
    bool building{}, buildFailed{};
    bool kitCurrent() const { return !building && !buildFailed; }
    KitAudio rendered{};
    SoundKeys renderedKeys{};
    std::uint64_t renderedRevision{};
    // The kit worker owns at most one decode per pad, even through a long pitch drag.
    Previews previews;
    std::array<Decoded, kPads> decoded{};
    SoundKeys decodedKeys{};
    std::array<Text, kPads> recorded{};
    const Path cache;
    const Maps maps;
    MapPool pool;
    // Finder thread only. Keep the unfiltered neighbour IDs from the
    // last three searches without keeping a map or a search mask alive.
    struct Ranking {
        std::weak_ptr<const Library> library;
        Match mode{};
        Group slots{};
        std::array<float, kBankSize> distance{};
    };
    std::array<Ranking, 3> recentRanks{};
    Id writeRank{};
    Session pending;
    Path pendingRoot;
    MapInfo pendingMap;
    Text headline, sampleWarning, auditionError, unresolved;
    std::array<bool, kPads> failed{};
    bool changedFile{};
    FolderWatch active, other;
    std::mutex progressLock;
    ScanState status;
    Id play = none;
    Generation generation{};
    std::atomic<Generation> scanId{}, queryId{}, audioId{}, bankId{};
    bool scanning{}, ranking{}, preparing{}, banking{}, commit{}, rebuild{};
    // Each task has its own lifecycle. A long indexing job never blocks a new audition.
    hba::host::LatestRender<Load, Loaded> loader;
    hba::host::LatestRender<Find, Result> finder;
    hba::host::LatestRender<Job, Prepared> player, neighbours;

    hba::host::LatestRender<KitJob, Prepared> builder;
    struct Prediction {
        Generation ticket{};
        Sound sound;
    };
    Id hover = none;
    double due{};
    std::atomic<Generation> hoverId{};
    hba::host::LatestRender<Prediction, Prepared> predictor;
    struct Analysis {
        Generation ticket{};
        KitAudio sounds{};
        AnalysisAsks pads{};
    };
    struct Analysed {
        std::uint32_t pads{};
        double seconds{};
    };
    // The pads asked for since the kit was last built; a newer request replaces one not yet started, so each carries
    // them all, and a model already made costs nothing.
    AnalysisAsks asked{};
    hba::host::LatestRender<Analysis, Analysed> analyser;
    Work(Engine& e, Sampler& sm, Path p)
        : engine(e), sampler(sm), cache(p == Path() ? indexDirectory() : p),
          maps(p == Path() ? Maps::directory() : p.getChildFile("Maps16-02")),
          loader([this](const Load& job) { return load(job); }), finder([this](const Find& job) { return find(job); }),
          player([this](const Job& job) { return prepare(job); }),
          neighbours([this](const Job& job) { return prepare(job); }),
          builder([this](const KitJob& job) { return build(job); }),
          predictor([this](const Prediction& job) -> std::shared_ptr<Prepared> {
              previews.predict(job.sound, [&] { return job.ticket != hoverId.load(); });
              return {};
          }),
          analyser([this](const Analysis& job) { return analyse(job); }) {
        pads.fill(none);
    }
    ~Work() {
        ++hoverId;
        ++kitId;
        ++scanId;
        ++queryId;
        ++audioId;
        ++bankId;
    }

    auto analyse(const Analysis& job) -> std::shared_ptr<Analysed> {
        auto out = std::make_shared<Analysed>();
        const auto started = std::chrono::steady_clock::now();
        const auto stale = [&] { return job.ticket != kitId.load(); };
        for (Id i = 0; i < kPads && !stale(); ++i) {
            if ((job.pads.partials & (1u << i)) && kd::analysePartials(job.sounds[i], stale))
                out->pads |= 1u << i;
            if ((job.pads.spectra & (1u << i)) && kd::measureSpectrum(job.sounds[i], stale))
                out->pads |= 1u << i;
        }
        out->seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        return out;
    }
    auto load(const Load& job) -> std::shared_ptr<Loaded> {
        auto out = std::make_shared<Loaded>();
        out->ticket = job.ticket;
        try {
            const auto cancel = [&] { return job.ticket != scanId.load(); };
            const auto progress = [&](Stage stage, Id n, Id count) {
                const std::lock_guard lock(progressLock);
                if (!cancel() && (status.stage != stage || n >= status.done || n == 0))
                    status = {stage, n, count, job.map.name.isNotEmpty() ? job.map.name : job.path.getFileName(),
                              job.map.id};
            };
            if (job.map.id.isNotEmpty() && job.mode == ScanMode::recall)
                out->library = pool.get(maps, job.map.id, cancel);
            else if (!job.map.roots.empty() || job.map.id.isNotEmpty())
                out->library = maps.build(job.map, cancel, progress,
                                          job.mode == ScanMode::rebuild ? Update::rebuild
                                          : job.map.id.isNotEmpty()     ? Update::refresh
                                                                        : Update::cached);
            else
                out->library = scan(job.path, cache, cancel, progress, job.mode);
            if (out->library && out->library->mapId.isNotEmpty() && job.mode != ScanMode::recall) {
                const auto id = out->library->mapId;
                out->library = pool.get(maps, id, cancel, std::move(out->library));
            }
            if (out->library)
                out->selector.build(out->library->sounds.size(), [&](Id i) {
                    auto& a = out->library->audio[i];
                    const auto& sound = out->library->sounds[i];
                    return KitSelector::Clip{a.category, sound.scores, a.tone, sound.clip.kitScore(a.oneShot)};
                });
        } catch (const DamagedIndex& e) {
            out->error = Text::fromUTF8(e.what());
            out->rebuild = true;
        } catch (const std::exception& e) {
            out->error = Text::fromUTF8(e.what());
        }
        return out;
    }

    auto find(const Find& job) -> std::shared_ptr<Result> {
        auto out = std::make_shared<Result>();
        out->ticket = job.ticket;
        out->slots.fill(none);
        out->slots[0] = job.pin;
        try {
            out->mask = matches(*job.library, job.query);
            out->count = out->mask.empty() ? job.library->sounds.size()
                                           : static_cast<Id>(std::count(out->mask.begin(), out->mask.end(), 1));
            if (out->mask.empty())
                for (const auto& prior : recentRanks)
                    if (prior.slots[0] == job.pin && prior.mode == job.match && prior.library.lock() == job.library) {
                        out->slots = prior.slots;
                        out->distance = prior.distance;
                        return out;
                    }
            auto hits =
                job.library->nearby(job.pin, job.match, out->mask, [&] { return job.ticket != queryId.load(); });
            for (Id i = 0; i < hits.size(); ++i) {
                out->slots[i + 1] = hits[i].index;
                out->distance[i + 1] = hits[i].distance;
            }
            if (out->mask.empty() && job.ticket == queryId.load()) {
                recentRanks[writeRank] = {job.library, job.match, out->slots, out->distance};
                writeRank = (writeRank + 1) % recentRanks.size();
            }
        } catch (const std::exception& e) {
            out->error = Text::fromUTF8(e.what());
        }
        return out;
    }

    Path referenceDirectory() const { return maps.baseDirectory().getChildFile("pads"); }
    static auto resolve(const Library& lib, const Text& hash) -> std::shared_ptr<const PadReference> {
        juce::MemoryBlock bytes;
        bytes.loadFromHexString(hash);
        Digest key{};
        if (bytes.getSize() != key.size())
            return {};
        bytes.copyTo(key.data(), 0, key.size());
        const auto found =
            std::find_if(lib.sounds.begin(), lib.sounds.end(), [&](const auto& s) { return s.clip.digest == key; });
        if (found == lib.sounds.end())
            return {};
        return PadReference::from(lib, static_cast<Id>(found - lib.sounds.begin()));
    }
    // A foreign hit occupies its slot for the selector but has no index into
    // this map. Local matches still reserve their real slot across kit rolls.
    void project(const Library& lib) {
        pads.fill(none);
        for (Id i = 0; i < kPads; ++i) {
            if (!references[i])
                continue;
            const auto& key = references[i]->sound.clip.digest;
            const auto item =
                std::find_if(lib.sounds.begin(), lib.sounds.end(), [&](const auto& s) { return s.clip.digest == key; });
            pads[i] = item == lib.sounds.end() ? lib.sounds.size() + i : static_cast<Id>(item - lib.sounds.begin());
        }
    }

    auto build(const KitJob& job) -> std::shared_ptr<Prepared> {
        auto out = std::make_shared<Prepared>();
        out->ticket = job.ticket;
        try {
            // A slow remote decode must not delay saving the other pad references.
            for (Id i = 0; i < kPads; ++i) {
                const auto& ref = job.references[i];
                if (!ref)
                    continue;
                if (recorded[i] != ref->key) {
                    const auto dir = referenceDirectory();
                    if (!dir.createDirectory() ||
                        !dir.getChildFile(ref->key).replaceWithData(ref->record.getData(), ref->record.getSize()))
                        out->notice = "Could not save kit references. Check local storage before switching maps.";
                    else
                        recorded[i] = ref->key;
                }
            }
            std::array<Audition, kPads> bank{};
            SoundKeys keys{};
            Pads reads{};
            Id count = 0;
            for (Id i = 0; i < kPads; ++i) {
                if (!job.references[i]) {
                    decodedKeys[i] = {};
                    decoded[i] = {};
                } else if (job.prepare) {
                    keys[i] = job.references[i]->sound.clip.digest;
                    if (!decoded[i] || keys[i] != decodedKeys[i])
                        reads[count++] = i;
                }
            }
            std::array<bool, kPads> replaced{};
            const auto cancelled = [&] { return job.ticket != kitId.load(); };
            parallel(count, 3, cancelled, [&](Id index) {
                const auto i = reads[index];
                try {
                    decoded[i] = previews.get(job.references[i]->sound);
                    decodedKeys[i] = keys[i];
                } catch (const preview::Changed&) {
                    replaced[i] = out->failed[i] = true;
                } catch (const std::bad_alloc&) {
                    throw;
                } catch (const std::exception&) {
                    out->failed[i] = true;
                }
            });
            if (cancelled())
                return out;
            out->changedFile = std::ranges::any_of(replaced, [](bool c) { return c; });
            for (Id i = 0; i < kPads; ++i) {
                if (!job.prepare || !job.references[i] || out->failed[i])
                    continue;
                const auto& a = decoded[i];
                bank[i] = {a->channels[0], a->channels[1], a->sampleRate, job.references[i]->sound.clip.gain};
            }
            if (job.prepare && !sampler.publish(job.ticket, bank, job.labels, keys, &out->sounds) &&
                job.ticket == kitId.load())
                out->error = "Kit could not be prepared. Check the audio device, then choose Map again in Maps.";
        } catch (const std::bad_alloc&) {
            throw;
        } catch (const std::exception& e) {
            out->error = Text::fromUTF8(e.what());
        }
        return out;
    }
    auto prepare(const Job& job) -> std::shared_ptr<Prepared> {
        auto out = std::make_shared<Prepared>();
        out->ticket = job.ticket;
        try {
            if (job.play != none && job.solo != 0) {
                const auto& s = job.library->sounds[job.play];
                const auto a = previews.get(s);
                (void)engine.publish(job.solo, a->channels[0], a->channels[1], a->sampleRate, s.clip.gain);
            }
            if (job.bank && engine.bankGeneration() != job.bank) {
                std::array<Decoded, kBankSize> audio;
                std::array<Audition, kBankSize> bank;
                for (Id j = 0; j < job.slots.size(); ++j) {
                    if (job.ticket != bankId.load())
                        return out;
                    if (job.slots[j] == none)
                        continue;
                    const auto& s = job.library->sounds[job.slots[j]];
                    try {
                        auto& a = audio[j];
                        a = previews.get(s);
                        bank[j] = {a->channels[0], a->channels[1], a->sampleRate, s.clip.gain};
                    } catch (const std::exception&) {
                        // A background miss is silent. A press tries the file again and reports its own error.
                    }
                }
                if (std::ranges::any_of(audio, [](const auto& a) { return bool(a); }) &&
                    !engine.publishBank(job.bank, bank) && job.ticket == bankId.load())
                    out->error =
                        "Could not prepare these previews. Check the audio device, then choose Map again in Maps.";
            }
        } catch (const std::exception& e) {
            out->error = Text::fromUTF8(e.what());
        }
        return out;
    }
};

// Workers for what leaves the kit as files: drag-out, export and a dropped sample.
struct Browser::Files : juce::Timer {
    // What a pad's print reads: every value but the other pads' own, and the matrix and Motion.
    struct DragPad {
        const void* source{};
        std::vector<float> values;
        Text name;
        bool operator==(const DragPad&) const = default;
    };
    struct DragBeat {
        std::array<const void*, kPads> sources{};
        Params params{};
        Beat beat{};
        // The tempo it plays at, the host's while the kit follows it: no parameter changes when the host's does.
        double bpm{};
        Text name;
        bool operator==(const DragBeat&) const = default;
    };
    // A print for each pad, then the beat's (kBeatPrint).
    using Prints = std::array<bool, kPads + 1>;
    struct DragJob {
        Generation ticket{};
        KitAudio audio{};
        SoundKeys keys{};
        double bpm{};
        Params params{};
        Modulation mod;
        std::array<DragPad, kPads> pads{};
        DragBeat beat;
        // The prints asked for; one asked for earlier that is still current is kept, and no other is made.
        Prints wanted{};
    };
    struct Drags {
        Generation ticket{};
        // Holds every source alive, so a source's address names it while this result lasts.
        KitAudio audio{};
        std::array<DragPad, kPads> inputs{};
        Modulation mod;
        std::array<Path, kPads> pads{};
        DragBeat beatInput;
        Path beat;
        std::vector<BeatStep> steps; // where the beat's print played each of its steps
        Prints failed{};
    };
    struct ExportJob {
        Generation ticket{};
        Path parent;
        KitAudio audio{};
        SoundKeys keys{};
        // The kit as set, for its file, and as it plays: the wheel on Macro 1, the routes at the depths the host holds.
        Preset preset;
        Params params{};
        Modulation mod;
        std::array<Text, kPads> names;
        double bpm{};
    };
    struct Exported {
        Generation ticket{};
        Path folder;
        Text error;
    };
    struct FileJob {
        Generation ticket{};
        Id pad{};
        Path file;
    };
    struct Measured {
        Generation ticket{};
        Id pad{};
        std::shared_ptr<const PadReference> reference;
        Text error;
    };

    Browser& owner;
    // Every instance numbers its prints from one, so each writes in a folder of its own.
    const Text instance = juce::Uuid().toString();
    std::atomic<Generation> dragId{}, exportId{}, fileId{};
    Generation fileRevision{}, droppedKit{};
    Id droppedPad = none;
    std::atomic<std::size_t> exportDone{}, exportCount{};
    // A print stops part way only when the plug-in closes: an ask that replaces it makes its prints too, so stopping
    // would only start them again.
    std::atomic<bool> closed{};
    // Message thread only.
    DragJob asked;
    std::uint64_t askedAt{};
    Generation exportAsked{};
    // The job the prints would read now and whether each newest print was made from it, worked out again only when
    // the kit's print revision or the newest prints change: a still editor asks nothing of them.
    std::optional<DragJob> current;
    std::uint64_t currentAt{}, freshAt{};
    std::shared_ptr<const Drags> freshDone;
    Prints fresh{};
    // The pattern's MIDI file and what it was written from.
    Path midi;
    std::uint64_t midiKey{};
    hba::host::LatestRender<DragJob, Drags> drags;
    hba::host::LatestRender<ExportJob, Exported> exporter;
    hba::host::LatestRender<FileJob, Measured> reader;

    explicit Files(Browser& b)
        : owner(b), drags([this](const DragJob& job) { return drag(job); }, std::chrono::milliseconds{40}),
          exporter([this](const ExportJob& job) { return write(job); }),
          reader([this](const FileJob& job) { return read(job); }) {}
    ~Files() override {
        stopTimer();
        closed = true;
        ++dragId;
        ++exportId;
        ++fileId;
    }

    static DragJob ask(const Browser& b);
    const DragJob& job(const Browser& b, std::uint64_t revision) {
        if (!current || currentAt != revision) {
            current = ask(b);
            currentAt = revision;
        }
        return *current;
    }
    const Prints& freshFor(const Browser& b, std::uint64_t revision) {
        auto done = drags.latest();
        if (revision != freshAt || done != freshDone) {
            const auto& now = job(b, revision);
            fresh = {};
            if (done && done->mod == now.mod) {
                for (Id i = 0; i < kPads; ++i)
                    fresh[i] = done->inputs[i] == now.pads[i] && done->pads[i] != Path();
                fresh[kPads] = done->beatInput == now.beat && done->beat != Path();
            }
            freshAt = revision;
            freshDone = std::move(done);
        }
        return fresh;
    }
    static bool beats(const KitAudio& audio, const DragBeat& job) {
        const auto& beat = job.beat;
        for (std::size_t b = 0; b < chainBars(beat.chain); ++b)
            for (Id i = 0; i < kPads; ++i)
                if (audio[i].source && audible(job.params, i) &&
                    std::ranges::any_of(beat.patterns[variationAt(beat.chain, b)].steps[i],
                                        [](auto v) { return v > 0; }))
                    return true;
        return false;
    }
    // Whether the beat's MIDI is read from its print. A beat with nothing to print plays nothing, which takes no time.
    static bool reads(const DragJob& job) { return swingIsPlayed(job.mod) && beats(job.audio, job.beat); }
    static double rateOf(const KitAudio& audio) {
        for (const auto& a : audio)
            if (a.source)
                return a.rate;
        return 0;
    }

    std::shared_ptr<const Drags> drag(const DragJob& job) {
        auto out = std::make_shared<Drags>();
        out->ticket = job.ticket;
        const auto exports = hba::host::exportFolder("Kindred");
        if (exports == Path()) {
            out->failed = job.wanted;
            return out;
        }
        const auto instances = exports.getChildFile("Drag");
        const auto root = instances.getChildFile(instance);
        if (!root.createDirectory()) {
            out->failed = job.wanted;
            return out;
        }
        out->audio = job.audio;
        out->inputs = job.pads;
        out->mod = job.mod;
        out->beatInput = job.beat;
        const auto prior = drags.latest();
        const auto cancel = [&] { return job.ticket != dragId.load(); };
        const auto closing = [&] { return closed.load(); };
        const auto folder = [&](const Text& what) {
            auto dir = root.getChildFile(Text(static_cast<juce::int64>(job.ticket)) + "-" + what);
            return dir.createDirectory() ? dir : Path();
        };
        for (Id i = 0; i < kPads; ++i) {
            const auto& audio = job.audio[i];
            if (cancel())
                return {};
            if (!audio.source)
                continue;
            if (prior && prior->inputs[i] == job.pads[i] && prior->mod == job.mod && prior->pads[i].existsAsFile()) {
                out->pads[i] = prior->pads[i];
                continue;
            }
            if (!job.wanted[i])
                continue;
            const auto dir = folder(Text(static_cast<int>(i + 1)));
            const auto file = dir.getChildFile(job.pads[i].name + ".wav");
            const auto print = renderPad(audio, job.params, i, job.mod, closing);
            if (closing())
                return {};
            if (dir != Path() && kit::writeWav(file, print, audio.rate))
                out->pads[i] = file;
            else
                out->failed[i] = true;
        }
        if (beats(job.audio, job.beat)) {
            if (prior && prior->beatInput == job.beat && prior->mod == job.mod && prior->beat.existsAsFile()) {
                out->beat = prior->beat;
                out->steps = prior->steps;
            } else if (job.wanted[kBeatPrint]) {
                const auto rate = rateOf(job.audio);
                const auto dir = folder("beat");
                const auto file = dir.getChildFile(job.beat.name + ".wav");
                const auto print = renderBeat(job.audio, job.keys, job.beat.params, job.beat.beat, job.bpm, rate,
                                              job.mod, closing, &out->steps);
                if (closing())
                    return {};
                if (dir != Path() && kit::writeWav(file, print, rate))
                    out->beat = file;
                else
                    out->failed[kBeatPrint] = true;
            }
        }
        // A host may go on playing a dropped file from where it lies, so a print stays a day, as the studio's other
        // drag files do, and this instance's newest prints stay while it is open. Another instance's folder goes once
        // nothing has been added to it for a day: if that instance is still open, its next drag prints again.
        const auto stale = juce::Time::getCurrentTime() - juce::RelativeTime::days(1);
        for (const auto& dir : root.findChildFiles(Path::findDirectories, false)) {
            bool used = dir == out->beat.getParentDirectory();
            for (const auto& f : out->pads)
                used |= dir == f.getParentDirectory();
            if (!used && dir.getLastModificationTime() < stale)
                (void)dir.deleteRecursively();
        }
        for (const auto& other : instances.findChildFiles(Path::findDirectories, false))
            if (other != root && other.getLastModificationTime() < stale)
                (void)other.deleteRecursively();
        return cancel() ? nullptr : out;
    }

    std::shared_ptr<const Exported> write(const ExportJob& job) {
        auto out = std::make_shared<Exported>();
        out->ticket = job.ticket;
        const auto cancel = [&] { return job.ticket != exportId.load(); };
        const auto rate = rateOf(job.audio);
        const auto name = juce::File::createLegalFileName(
            job.preset.name.empty() ? Text("Kindred kit") : Text::fromUTF8(job.preset.name.c_str()));
        auto folder = job.parent.getChildFile(name);
        for (int n = 2; folder.exists(); ++n)
            folder = job.parent.getChildFile(name + " " + Text(n));
        if (!job.parent.createDirectory() || !folder.createDirectory()) {
            out->error = "Could not create a folder in " + job.parent.getFullPathName() + ".";
            return out;
        }
        out->folder = folder;
        std::size_t count = 2;
        for (const auto& a : job.audio)
            count += a.source ? 1 : 0;
        exportCount = count;
        exportDone = 0;
        for (Id i = 0; i < kPads && out->error.isEmpty(); ++i) {
            if (!job.audio[i].source && !cancel())
                continue;
            const auto print =
                cancel() ? std::vector<float>{} : renderPad(job.audio[i], job.params, i, job.mod, cancel);
            if (cancel())
                out->error = "Export cancelled.";
            else if (!kit::writeWav(
                         folder.getChildFile(kit::padFileName(i, job.preset.kit.labels, job.names[i]) + ".wav"), print,
                         rate))
                out->error = "Could not write " + kit::padFileName(i, job.preset.kit.labels, job.names[i]) + ".wav.";
            else
                ++exportDone;
        }
        if (out->error.isEmpty()) {
            const auto& beat = job.preset.kit.beat;
            const auto notes = kit::beatMidi(
                beat, job.params, beatSteps(job.audio, job.keys, job.params, beat, job.bpm, rate, job.mod), job.bpm);
            const auto text = serialisePreset(job.preset);
            if (!folder.getChildFile(name + ".mid").replaceWithData(notes.data(), notes.size()) ||
                !folder.getChildFile(name + ".json").replaceWithText(Text::fromUTF8(text.c_str())))
                out->error = "Could not write the kit's MIDI and kit file.";
            else
                exportDone += 2;
        }
        if (cancel()) {
            (void)folder.deleteRecursively();
            out->folder = Path();
            out->error = "Export cancelled.";
        }
        return out;
    }

    std::shared_ptr<const Measured> read(const FileJob& job) {
        auto out = std::make_shared<Measured>();
        out->ticket = job.ticket;
        out->pad = job.pad;
        try {
            Sound s;
            s.path = job.file;
            s.relative = job.file.getFileName();
            s.clip.bytes = job.file.getSize();
            s.clip.modified = job.file.getLastModificationTime().toMilliseconds();
            describe(s);
            auto analysis = std::make_unique<Analysis>();
            Analyzer analyzer(installedModel());
            preview::Audio audio;
            measure(analyzer, s, *analysis, &audio);
            if (job.ticket == fileId.load())
                owner.work->previews.remember(s, std::move(audio));
            s.scores = analysis->category;
            out->reference = PadReference::of(s, analysis->profile);
        } catch (const std::exception& e) {
            out->error = Text::fromUTF8(e.what());
        }
        return out;
    }

    void timerCallback() override {
        if (reader.failed()) {
            stopTimer();
            if (fileRevision == owner.host.kit.revision())
                owner.warn("Could not read this sound. Drop the file again.");
            return;
        }
        const auto done = reader.latest();
        if (!done || done->ticket != fileId.load() || owner.editing ||
            (owner.editingParameters && owner.editingParameters()))
            return;
        stopTimer();
        // An assignment, undo, lock or session recall made during analysis wins over the old request.
        if (fileRevision != owner.host.kit.revision())
            return;
        if (done->error.isNotEmpty())
            return owner.warn(done->reference ? done->error : "Could not use this file. " + done->error);
        const auto previous = owner.work->kitId.load();
        place(done->pad, done->reference);
        // A locked pad or a sound already reserved by another locked pad can refuse the assignment.
        if (const auto kit = owner.work->kitId.load(); kit != previous) {
            fileRevision = owner.host.kit.revision();
            droppedKit = kit;
            droppedPad = done->pad;
        }
    }
    // A file that is in the map plays as that map sound, so the selector reserves it.
    void place(Id pad, std::shared_ptr<const PadReference> ref) {
        auto& b = owner;
        if (pad >= kPads || b.locked(pad) || !ref)
            return;
        if (b.data)
            if (const auto local = Work::resolve(*b.data, digest(ref->sound)))
                for (Id id = 0; id < b.data->sounds.size(); ++id)
                    if (b.data->sounds[id].clip.digest == local->sound.clip.digest)
                        return b.assign(pad, id);
        b.put(pad, std::move(ref));
    }
};
// Stars, the family filter and the results orders. One worker sorts each map once; the list itself is a pass
// over the chosen order, so a filter or a star never waits for a sort.
struct Browser::Shelf final : private juce::Timer {
    struct SortJob {
        MapData library;
    };
    struct Sorted {
        MapData library;
        std::shared_ptr<const Orders> orders;
    };
    Browser& owner;
    std::shared_ptr<Favourites> favourites;
    std::vector<std::uint8_t> search;
    mutable std::vector<std::uint8_t> stars;
    mutable const Library* starsFor = nullptr;
    mutable std::uint64_t starsRevision = ~std::uint64_t{};
    Shown shown;
    std::array<float, kBankSize> distance{};
    std::atomic<const Library*> wanted{};
    hba::host::LatestRender<SortJob, Sorted> sorter;
    std::shared_ptr<const Orders> ready;
    const Library* readyFor = nullptr;
    mutable std::uint64_t version = 1;
    mutable std::uint64_t resultsAt = 0, starredAt = 0;
    mutable std::vector<Id> listedResults, listedStarred, identity;

    explicit Shelf(Browser& b)
        : owner(b), favourites(Favourites::at(b.work->maps.baseDirectory().getChildFile("Starred.json"))),
          sorter([this](const SortJob& job) {
              auto out = std::make_shared<Sorted>();
              out->library = job.library;
              out->orders = orders(*job.library, [&] { return wanted.load() != job.library.get(); });
              return out;
          }) {}
    ~Shelf() override {
        stopTimer();
        wanted = nullptr;
    }
    void loaded(const MapData& library) {
        stopTimer();
        search.clear();
        ready.reset();
        readyFor = nullptr;
        wanted = library.get();
        if (library)
            requestSort(library);
        ++version;
    }
    void requestSort(const MapData& library) {
        sorter.request({library});
        startTimerHz(30);
    }
    void timerCallback() override {
        if (sorter.failed()) {
            stopTimer();
            owner.warn("Could not sort these sounds. Choose the order again.");
            return;
        }
        const auto done = sorter.latest();
        if (!done || done->library.get() != wanted.load())
            return;
        stopTimer();
        if (readyFor == done->library.get() || !done->orders)
            return;
        ready = done->orders;
        readyFor = done->library.get();
        ++version;
        ++owner.changed;
    }
    void syncStars() const {
        const auto* lib = owner.data.get();
        if (lib == starsFor && favourites->revision() == starsRevision)
            return;
        starsFor = lib;
        starsRevision = favourites->revision();
        ++version;
        stars.assign(lib ? lib->sounds.size() : 0, 0);
        for (Id i = 0; i < stars.size(); ++i)
            stars[i] = favourites->has(lib->sounds[i].clip.digest) ? 1 : 0;
    }
    std::span<const Id> order() const {
        const auto* lib = owner.data.get();
        if (ready && readyFor == lib)
            return (*ready)[owner.state.sort];
        if (identity.size() != (lib ? lib->sounds.size() : 0)) {
            identity.resize(lib ? lib->sounds.size() : 0);
            std::iota(identity.begin(), identity.end(), Id{0});
        }
        return identity;
    }
};

Browser::Browser(Processor& p, Path cache)
    : host(p), work(std::make_unique<Work>(p.engine, p.sampler, std::move(cache))),
      files(std::make_unique<Files>(*this)) {
    slots.fill(none);
    shelf = std::make_unique<Shelf>(*this);
    host.kit.onChange = [this] { adopt(); };
}
Browser::~Browser() {
    host.kit.onChange = nullptr;
    stopTimer();
}

Path Browser::starter() {
    const auto bundle = Path::getSpecialLocation(Path::currentApplicationFile);
    return bundle.getChildFile("Contents/Resources/Kindred Studio");
}

void Browser::restore() {
    files->stopTimer();
    ++files->fileId;
    files->droppedPad = none;
    anticipate(none);
    cancel();
    data.reset();
    host.sampler.clear();
    work->rendered = {};
    ++work->renderedRevision;
    work->kitId = 0;
    work->building = work->buildFailed = false;
    work->pads.fill(none);
    work->references = {};
    work->selector = {};
    work->cycle = {};
    mask.clear();
    shelf->loaded({});
    trail.clear();
    found = 0;
    slots.fill(none);
    cursor = 0;
    host.engine.clear();
    ++work->audioId;
    ++work->queryId;
    work->ranking = work->preparing = false;
    work->headline.clear();
    work->unresolved.clear();
    work->sampleWarning.clear();
    work->auditionError.clear();
    work->failed = {};
    work->changedFile = false;
    work->active.reset();
    work->other.reset();
    work->commit = work->rebuild = false;
    work->generation = 0;
    ++work->bankId;
    work->banking = false;
    work->play = none;
    state = host.session();
    if (state.mapId.isNotEmpty())
        openMap(state.mapId);
    else if (state.location.isNotEmpty())
        start(Path(state.location), state, ScanMode::recall);
    else if (const auto kit = starter(); kit.isDirectory())
        start(kit, state);
    adopt();
    ++changed;
}
void Browser::prepare() {
    loadKit();
    if (sound(selected()) && !ranking())
        bank();
}

void Browser::open(const Path& root) {
    if (state.location.isNotEmpty() && root == Path(state.location))
        return start(root, state);
    auto target = state;
    target.location = (root == starter()) ? Text{} : root.getFullPathName();
    target.mapId.clear();
    target.query.clear();
    target.pin.clear();
    target.zoom = 1;
    target.x = target.y = 0;
    target.match = Match::overall;
    start(root, target);
}
Maps Browser::maps() const { return work->maps; }
void Browser::createMap(Text name, std::vector<Path> roots) {
    if (roots.empty())
        return warn("Choose a folder for this map.");
    Session target;
    start({}, target, ScanMode::open, {{}, std::move(name), std::move(roots)});
}
void Browser::openMap(const Text& id) {
    if (id.isEmpty())
        return warn("Choose a saved map.");
    Session target = state.mapId == id ? state : Session{};
    target.mapId = id;
    start({}, target, ScanMode::recall, {id, {}, {}});
}
void Browser::refreshMap(const Text& id) {
    if (id.isEmpty())
        return warn("Choose a saved map.");
    auto target = state.mapId == id ? state : Session{};
    target.mapId = id;
    start({}, target, ScanMode::open, {id, {}, {}});
}
void Browser::removeMap(const Text& id) {
    try {
        work->maps.remove(id);
    } catch (const std::exception& e) {
        warn(Text::fromUTF8(e.what()));
    }
}
void Browser::rescan() {
    if (data && state.mapId.isNotEmpty())
        start({}, state, ScanMode::open, {state.mapId, data->mapName, {}});
    else if (data)
        start(data->location, state);
    else
        restore();
}
void Browser::start(const Path& root, Session target, ScanMode mode, MapInfo map) {
    anticipate(none);
    const auto id = ++work->scanId;
    work->scanning = true;
    work->pending = std::move(target);
    work->pendingRoot = root;
    work->pendingMap = map;
    work->rebuild = false;
    host.clearError();
    work->headline.clear();
    {
        const std::lock_guard lock(work->progressLock);
        work->status = {map.id.isNotEmpty() && mode == ScanMode::recall ? Stage::opening : Stage::discover, 0, 0,
                        map.name.isNotEmpty() ? map.name : root.getFileName(), map.id};
    }
    work->loader.request({id, root, mode, std::move(map)});
    startTimerHz(mode == ScanMode::recall ? 200 : 60);
    ++changed;
}
void Browser::cancel() {
    ++work->scanId;
    work->scanning = false;
    ++changed;
}
bool Browser::scanning() const { return work->scanning; }
bool Browser::ranking() const { return work->ranking; }
std::optional<ScanState> Browser::progress() const {
    if (!scanning())
        return {};
    const std::lock_guard lock(work->progressLock);
    return work->status;
}

void Browser::timerCallback() {
    if (scanning()) {
        const auto done = work->loader.latest();
        if (work->loader.failed()) {
            work->scanning = false;
            warn("Could not finish opening this map. Open it again.");
        } else if (done && done->ticket == work->scanId.load()) {
            work->scanning = false;
            ++changed;
            if (!done->library || done->error.isNotEmpty()) {
                adopt();
                warn(done->error);
                work->rebuild = done->rebuild;
            } else if (done->library->sounds.empty()) {
                warn("No playable sounds. " + (done->library->issues.empty() ? Text{} : done->library->issues.front()));
            } else {
                const bool refreshing =
                    data && data->mapId == done->library->mapId && data->location == done->library->location;
                work->pending.mapId = done->library->mapId;
                ++work->audioId;
                work->preparing = false;
                work->generation = 0;
                ++work->bankId;
                work->banking = false;
                work->play = none;
                host.engine.clear();
                data = done->library;
                work->active.reset();
                work->other.reset();
                work->auditionError.clear();
                sampleNotice();
                shelf->loaded(data);
                mask.clear();
                found = data->sounds.size();
                trail.clear();
                cursor = 0;
                slots.fill(none);
                if (!refreshing)
                    state = work->pending;
                if (data->notice.isNotEmpty())
                    warn(data->notice);
                work->selector = done->selector;
                work->project(*data);
                adopt();
                const bool starterKit = data->location == starter() && data->mapId.isEmpty();
                // A new unstructured map can begin with a long loop. Prefer a
                // short, confidently labelled drum when no pin was requested.
                if (data->mapId.isNotEmpty() && state.pin.isEmpty()) {
                    const auto hit = std::find_if(data->sounds.begin(), data->sounds.end(), [](const Sound& sound) {
                        return sound.label() < 2 && sound.confidence() >= .8f && sound.clip.frames < sound.clip.rate;
                    });
                    if (hit != data->sounds.end()) {
                        state.pin = hit->relative;
                    }
                }
                const auto wanted = state.pin.isNotEmpty() ? state.pin
                                    : starterKit           ? Text::fromUTF8("Cutline/Snare 18 · Dry.wav")
                                                           : Text{};
                const auto where = std::find_if(data->sounds.begin(), data->sounds.end(), [&](const auto& s) {
                    return s.relative.replaceCharacter('\\', '/') == wanted.replaceCharacter('\\', '/');
                });
                if (where == data->sounds.end() && state.pin.isNotEmpty())
                    warn("The saved pin is missing. The first available sound is selected.");
                select(where == data->sounds.end() ? 0 : static_cast<Id>(where - data->sounds.begin()), false, true);
            }
        }
    }
    if (ranking()) {
        const auto result = work->finder.latest();
        if (work->finder.failed()) {
            work->ranking = work->commit = false;
            warn("Could not finish the search. Try the search again.");
        } else if (result && result->ticket == work->queryId.load()) {
            work->ranking = false;
            slots = result->slots;
            shelf->search = result->mask;
            shelf->distance = result->distance;
            refilter();
            if (result->error.isNotEmpty())
                warn(result->error);
            else {
                if (std::exchange(work->commit, false))
                    acceptSearch();
                if (!ranking() && host.prepared())
                    bank();
            }
            ++changed;
        }
    }
    if (work->preparing) {
        const auto prep = work->player.latest();
        if (work->player.failed()) {
            work->preparing = false;
            work->auditionError = "Could not play this sound. Try again.";
            ++changed;
        } else if (prep && prep->ticket == work->audioId.load()) {
            work->preparing = false;
            work->auditionError = prep->error;
            ++changed;
        }
    }
    if (work->banking) {
        const auto ready = work->neighbours.latest();
        if (work->neighbours.failed()) {
            work->banking = false;
            warn("Could not prepare nearby sounds. Select a sound to try again.");
        } else if (ready && ready->ticket == work->bankId.load()) {
            work->banking = false;
            if (ready->error.isNotEmpty())
                warn(ready->error);
        }
    }
    if (work->building) {
        const auto result = work->builder.latest();
        if (work->builder.failed()) {
            work->building = false;
            work->buildFailed = true;
            sampleNotice();
            ++changed;
        } else if (result && result->ticket == work->kitId.load()) {
            work->building = false;
            work->rendered = result->sounds;
            for (Id i = 0; i < kPads; ++i)
                work->renderedKeys[i] = padSource(i) ? padSource(i)->clip.digest : Digest{};
            work->failed = result->failed;
            work->changedFile = result->changedFile;
            sampleNotice();
            ++work->renderedRevision;
            analyse({});
            if (result->notice.isNotEmpty())
                warn(result->notice);
            if (result->error.isNotEmpty()) {
                host.sampler.clear();
                warn(result->error);
            }
            ++changed;
        }
    }
    if (work->hover != none && juce::Time::getMillisecondCounterHiRes() >= work->due) {
        const auto id = std::exchange(work->hover, none);
        if (const auto* s = sound(id); s && host.prepared() && !scanning() && visible(id))
            work->predictor.request({work->hoverId.load(), *s});
    }
    if (work->hover == none && !scanning() && !ranking() && !work->preparing && !work->banking && !work->building)
        stopTimer();
}

void Browser::update() {
    host.setSession(state);
    ++changed;
}
void Browser::rank() {
    anticipate(none);
    if (!sound(selected()))
        return;
    work->commit = false;
    ++work->bankId;
    work->banking = false;
    work->generation = host.engine.requestBank();
    work->ranking = true;
    std::fill(slots.begin() + 1, slots.end(), none);
    work->finder.request({++work->queryId, data, selected(), state.match, state.query});
    startTimerHz(200);
}
void Browser::bank() {
    if (!sound(selected()) || !host.prepared())
        return;
    work->generation = host.engine.requestBank();
    work->banking = true;
    auto warm = slots;
    for (auto& id : warm)
        if (const auto* s = sound(id); s && s->root < data->roots.size() && offline(data->roots[s->root]))
            id = none;
    work->neighbours.request({++work->bankId, work->generation, 0, data, warm, none});
    startTimerHz(60);
}

void Browser::select(Id id, bool play, bool remember) {
    const auto* item = sound(id);
    if (!item)
        return;
    if (id != selected()) {
        slots[0] = id;
        state.pin = item->relative;
        if (remember) {
            if (!trail.empty())
                trail.resize(cursor + 1);
            trail.push_back(id);
            if (trail.size() > 256)
                trail.erase(trail.begin());
            cursor = trail.size() - 1;
        }
        rank();
        update();
    }
    if (play)
        listen(id);
}
void Browser::pin(Id id, bool play) { select(id, play, true); }
bool Browser::canStep(int delta) const { return delta < 0 ? cursor > 0 : cursor + 1 < trail.size(); }
void Browser::history(int delta) {
    if (!canStep(delta))
        return;
    if (delta < 0)
        --cursor;
    else
        ++cursor;
    select(trail[cursor], true, false);
}
// The kit's document as the processor holds it now: each pad's sound kept, else found in the map, else recalled by
// its reference; a recipe's pads drawn from the map, the same draw for the same map and kit. A sound found nowhere
// leaves its pad silent until a map that holds it opens, and is named in a notice.
void Browser::adopt() {
    auto kit = host.kit.get();
    const auto before = work->references;
    References refs{};
    bool written = false;
    for (Id i = 0; i < kPads; ++i) {
        auto& pad = kit.pads[i];
        if (pad.sha256.empty())
            continue;
        const auto hash = Text::fromUTF8(pad.sha256.c_str());
        if (data)
            refs[i] = Work::resolve(*data, hash);
        for (const auto& ref : before)
            if (ref && digest(ref->sound) == hash && (!refs[i] || refs[i]->key == ref->key))
                refs[i] = ref;
        if (!refs[i])
            refs[i] = PadReference::recall(work->referenceDirectory(), Text::fromUTF8(pad.reference.c_str()), hash);
        if (!refs[i])
            continue;
        const auto key = refs[i]->key.toStdString();
        if (pad.reference != key) {
            pad.reference = key;
            written = true;
        }
    }
    work->references = refs;
    reproject();
    if (data) {
        KitSelector::Locks fixed{};
        for (Id i = 0; i < kPads; ++i)
            fixed[i] = !kit.pads[i].fill || !kit.pads[i].sha256.empty() || kit.pads[i].locked;
        if (!std::ranges::all_of(fixed, [](bool f) { return f; })) {
            const auto families = familiesOf(kit.labels);
            auto drawn = work->selector.first(work->pads, fixed, families);
            KitSelector::Locks again = fixed;
            for (Id i = 0; i < kPads; ++i)
                again[i] = fixed[i] || drawn[i] == none;
            auto rng = kit.seed;
            KitSelector::Cycle cycle;
            drawn = work->selector.reroll(drawn, again, cycle, rng, families);
            for (Id i = 0; i < kPads; ++i) {
                if (fixed[i] || !sound(drawn[i]))
                    continue;
                auto& pad = kit.pads[i];
                const auto& ref = work->references[i] = PadReference::from(*data, drawn[i]);
                pad.sha256 = digest(ref->sound).toStdString();
                pad.reference = ref->key.toStdString();
                pad.sound = soundName(ref->sound.caption().toStdString());
                pad.fill = false;
                written = true;
            }
            reproject();
        }
    }
    if (written)
        host.kit.keep(kit);
    const bool same = std::ranges::equal(
        before, work->references, [](const auto& a, const auto& b) { return a == b || (a && b && a->key == b->key); });
    applyKit();
    if (!same || work->built != kit.labels)
        loadKit();
    else if (!work->building && host.prepared() && std::ranges::any_of(std::views::iota(Id{0}, kPads), [&](Id i) {
                 return padSource(i) && !work->rendered[i].source;
             }))
        loadKit();
    missingNotice();
    update();
}
void Browser::missingNotice() {
    const auto& kit = host.kit.get();
    juce::StringArray missing;
    for (Id i = 0; i < kPads; ++i) {
        const auto& pad = kit.pads[i];
        if (!pad.sha256.empty() && !padSource(i))
            missing.add(pad.sound.empty() ? kit::padRole(i, kit.labels, true) : Text::fromUTF8(pad.sound.c_str()));
    }
    work->unresolved.clear();
    if (!missing.isEmpty() && !scanning())
        work->unresolved = "Open the map with these missing sounds. " + missing.joinIntoString(", ");
}
PadAudio Browser::renderedPad(Id index) const {
    if (index >= kPads)
        return {};
    if (!work->kitCurrent() && (!padSource(index) || padSource(index)->clip.digest != work->renderedKeys[index]))
        return {};
    return work->rendered[index];
}
int Browser::missing(const Kit& kit) const {
    if (digests_.first != data.get()) {
        digests_ = {data.get(), {}};
        if (data)
            for (const auto& sound : data->sounds)
                digests_.second.insert(sound.clip.digest);
    }
    const auto records = work->referenceDirectory();
    int out = 0;
    for (const auto& pad : kit.pads) {
        if (pad.sha256.empty())
            continue;
        juce::MemoryBlock bytes;
        bytes.loadFromHexString(Text::fromUTF8(pad.sha256.c_str()));
        Digest key{};
        if (bytes.getSize() == key.size())
            bytes.copyTo(key.data(), 0, key.size());
        const bool mapped = bytes.getSize() == key.size() && digests_.second.contains(key);
        const auto record = Text::fromUTF8(pad.reference.c_str());
        const bool recorded = record.length() == 64 && record.containsOnly("0123456789abcdef") &&
                              records.getChildFile(record).existsAsFile();
        out += mapped || recorded ? 0 : 1;
    }
    return out;
}
bool Browser::hasKit() const {
    return std::ranges::any_of(work->references, [](const auto& ref) { return bool(ref); });
}
bool Browser::kitBusy() const { return work->building; }
bool Browser::locked(Id pad) const { return pad < kPads && host.kit.get().pads[pad].locked; }
Id Browser::padSound(Id i) const { return i < kPads && sound(work->pads[i]) ? work->pads[i] : none; }
const Sound* Browser::padSource(Id i) const {
    return i < kPads && work->references[i] ? &work->references[i]->sound : nullptr;
}
void Browser::applyKit() {
    SoundKeys keys{};
    for (Id i = 0; i < kPads; ++i)
        if (const auto* s = padSource(i))
            keys[i] = s->clip.digest;
    host.sampler.controls(host.kit.get().beat, keys);
}
void Browser::analyse(AnalysisAsks asks) {
    work->asked |= asks;
    if (work->asked && work->kitCurrent() && work->kitId.load() != 0)
        work->analyser.request({work->kitId.load(), work->rendered, work->asked});
}
void Browser::loadKit() {
    work->buildFailed = false;
    work->failed = {};
    work->changedFile = false;
    missingNotice();
    sampleNotice();
    work->built = host.kit.get().labels;
    work->asked = {};
    if (!hasKit()) {
        host.sampler.clear();
        work->rendered = {};
        ++work->renderedRevision;
        work->kitId = 0;
        work->building = false;
        return;
    }
    work->kitId = host.sampler.request();
    work->building = true;
    work->builder.request({work->kitId.load(), work->references, work->built, host.prepared()});
    startTimerHz(60);
}
void Browser::change(const Kit& next, bool rebuild) {
    if (next == host.kit.get())
        return;
    if (!editing)
        host.rememberKit();
    host.kit.keep(next);
    applyKit();
    if (rebuild)
        loadKit();
    update();
}
void Browser::lockPad(Id i, bool on) {
    if (i >= kPads)
        return;
    auto kit = host.kit.get();
    kit.pads[i].locked = on;
    change(kit, false);
}
void Browser::setBeat(const Beat& beat) {
    if (!validBeat(beat))
        return;
    auto kit = host.kit.get();
    kit.beat = beat;
    change(kit, false);
}
namespace {
KitSelector::Locks locksOf(const Kit& kit) {
    KitSelector::Locks fixed{};
    for (Id i = 0; i < kPads; ++i)
        fixed[i] = kit.pads[i].locked;
    return fixed;
}
} // namespace
bool Browser::canRoll(Id pad) const {
    const auto& kit = host.kit.get();
    const auto families = familiesOf(kit.labels);
    const auto fixed = locksOf(kit);
    if (pad == none && work->selector.first(work->pads, fixed, families) != work->pads)
        return true;
    // An empty Flex pad can draw on its own, from its family.
    if (pad >= kFlex && pad < kPads && !fixed[pad] &&
        work->selector.first(work->pads, onlyPad(pad), families) != work->pads)
        return true;
    for (Id i = 0; i < kPads; ++i)
        if ((pad == none || pad == i) && !fixed[i] && work->selector.canChange(work->pads, i, families))
            return true;
    return false;
}
void Browser::roll(Id pad) {
    if (!canRoll(pad))
        return;
    const auto& kit = host.kit.get();
    auto fixed = locksOf(kit);
    if (pad != none)
        fixed = onlyPad(pad);
    const auto families = familiesOf(kit.labels);
    const auto next = work->selector.reroll(work->pads, fixed, work->cycle, work->rng, families);
    // Switching maps preserves even empty slots. Only an explicit whole-kit draw,
    // or a Flex pad's own, can populate them, from the new map's eligible sounds.
    replacePads(pad == none || pad >= kFlex ? work->selector.first(next, fixed, families) : next);
}
Id Browser::pinPad() const {
    if (!sound(selected()))
        return none;
    const auto it = std::find(work->pads.begin(), work->pads.end(), selected());
    return it == work->pads.end() ? none : static_cast<Id>(it - work->pads.begin());
}
bool Browser::canAssignPin(Id pad) const {
    if (pad >= kPads || !sound(selected()) || locked(pad) || work->pads[pad] == selected())
        return false;
    const auto other = pinPad();
    return other == none || !locked(other);
}
void Browser::assignPin(Id pad) {
    if (!canAssignPin(pad))
        return;
    auto next = work->pads;
    if (const auto other = pinPad(); other != none)
        std::swap(next[other], next[pad]);
    else
        next[pad] = selected();
    replacePads(next, true);
}
void Browser::replacePads(const Pads& next, bool hand) {
    if (next == work->pads)
        return;
    if (!editing)
        host.rememberKit();
    placePads(next, hand);
}
// A new sound on a pad plays from its whole file.
void Browser::placePads(const Pads& next, bool hand) {
    const auto before = work->references;
    auto kit = host.kit.get();
    auto params = host.currentParams();
    for (Id i = 0; i < kPads; ++i) {
        if (next[i] == work->pads[i])
            continue;
        auto& ref = work->references[i];
        if (next[i] == none)
            ref.reset();
        else if (sound(next[i]))
            ref = PadReference::from(*data, next[i]);
        else
            ref = before.at(next[i] - data->sounds.size());
        auto& pad = kit.pads[i];
        pad.sha256 = ref ? digest(ref->sound).toStdString() : std::string{};
        pad.reference = ref ? ref->key.toStdString() : std::string{};
        pad.sound = ref ? soundName(ref->sound.caption().toStdString()) : std::string{};
        pad.fill = false;
        resetRegion(params, i);
        // A map sound placed by hand names a Flex pad's label. A recalled one keeps the pad's.
        if (hand && i >= kFlex && sound(next[i]))
            kit.labels[i] = static_cast<std::uint8_t>(data->sounds[next[i]].label());
        work->pads[i] = ref && !sound(next[i]) ? data->sounds.size() + i : next[i];
    }
    host.setParams(params);
    host.kit.keep(kit);
    applyKit();
    loadKit();
    update();
}
void Browser::put(Id pad, std::shared_ptr<const PadReference> ref) {
    if (pad >= kPads || locked(pad) || !ref)
        return;
    if (!editing)
        host.rememberKit();
    auto kit = host.kit.get();
    work->references[pad] = std::move(ref);
    const auto& placed = *work->references[pad];
    auto& entry = kit.pads[pad];
    entry.sha256 = digest(placed.sound).toStdString();
    entry.reference = placed.key.toStdString();
    entry.sound = soundName(placed.sound.caption().toStdString());
    entry.fill = false;
    if (pad >= kFlex)
        kit.labels[pad] = static_cast<std::uint8_t>(placed.sound.label());
    auto params = host.currentParams();
    resetRegion(params, pad);
    host.setParams(params);
    host.kit.keep(kit);
    reproject();
    applyKit();
    loadKit();
    update();
}
void Browser::clearPad(Id pad) {
    if (pad >= kPads || locked(pad))
        return;
    if (!padSource(pad)) {
        auto kit = host.kit.get();
        if (!kit.pads[pad].sha256.empty()) {
            kit.pads[pad] = {};
            change(kit, false);
            adopt();
        }
        return;
    }
    auto next = work->pads;
    next[pad] = none;
    replacePads(next);
}
void Browser::swapPads(Id a, Id b) {
    if (a >= kPads || b >= kPads || a == b)
        return;
    auto kit = host.kit.get();
    std::swap(kit.pads[a], kit.pads[b]);
    if (a >= kFlex && b >= kFlex)
        std::swap(kit.labels[a], kit.labels[b]);
    else
        for (const auto [to, from] : {std::pair{a, b}, std::pair{b, a}})
            if (to >= kFlex && work->references[from])
                kit.labels[to] = static_cast<std::uint8_t>(work->references[from]->sound.label());
    for (auto& pattern : kit.beat.patterns)
        std::swap(pattern.steps[a], pattern.steps[b]);
    auto params = host.currentParams();
    for (int f = 0; f < kPadFieldCount; ++f)
        std::swap(params[padParam(static_cast<int>(a), static_cast<PadField>(f))],
                  params[padParam(static_cast<int>(b), static_cast<PadField>(f))]);
    if (!editing)
        host.rememberKit();
    std::swap(work->references[a], work->references[b]);
    host.setParams(params);
    host.kit.keep(kit);
    reproject();
    applyKit();
    loadKit();
    update();
}
void Browser::copyPad(Id pad) {
    if (pad < kPads && work->references[pad])
        work->clipboard = work->references[pad];
}
bool Browser::canPaste() const { return work->clipboard != nullptr; }
void Browser::pastePad(Id pad) {
    const auto& held = work->clipboard;
    if (pad < kPads && held && !(work->references[pad] && work->references[pad]->key == held->key))
        put(pad, held);
}
void Browser::focus(Match mode) {
    if (state.match == mode)
        return;
    state.match = mode;
    rank();
    update();
}
void Browser::filter(const Text& query) {
    if (state.query == query)
        return;
    state.query = query.substring(0, 256);
    rank();
    update();
}
void Browser::acceptSearch() {
    if (!data || state.query.trim().isEmpty())
        return;
    if (!ranking() && work->finder.failed())
        rank();
    if (ranking()) {
        work->commit = true;
        return;
    }
    if (!found)
        return;
    for (Id i = 0; i < data->sounds.size(); ++i)
        if (visible(i))
            return pin(i);
}
void Browser::position(float z, float x, float y) {
    anticipate(none);
    state.zoom = std::clamp(z, 1.f, 64.f);
    state.x = std::clamp(x, -1.f, 1.f);
    state.y = std::clamp(y, -1.f, 1.f);
    update();
}

void Browser::anticipate(Id id) {
    ++work->hoverId;
    work->hover = none;
    const auto* s = sound(id);
    if (!s || !host.prepared() || scanning() || !visible(id) ||
        (s->root < data->roots.size() && offline(data->roots[s->root])) ||
        std::find(slots.begin(), slots.end(), id) != slots.end())
        return;
    const auto& clip = s->clip;
    if (clip.bytes > 2 * 1024 * 1024 || clip.frames > 4LL * clip.rate || clip.frames > 262144)
        return;
    work->hover = id;
    work->due = juce::Time::getMillisecondCounterHiRes() + 45.;
    if (!isTimerRunning())
        startTimerHz(60);
}

void Browser::listen(Id id, bool independent) {
    anticipate(none);
    work->auditionError.clear();
    if (!sound(id))
        return;
    if (!host.prepared()) {
        warn("Start the audio device to audition sounds.");
        return;
    }
    const auto it = std::find(slots.begin(), slots.end(), id);
    if (!independent && it != slots.end() &&
        host.engine.triggerSlot(work->generation, static_cast<int>(it - slots.begin()))) {
        ++work->audioId;
        work->preparing = false;
        return;
    }
    work->play = id;
    const auto solo = host.engine.request();
    work->preparing = true;
    work->player.request({++work->audioId, 0, solo, data, {}, id});
    startTimerHz(60);
}
void Browser::stop() {
    anticipate(none);
    host.sampler.stop();
    host.engine.stop();
    ++work->audioId;
    work->preparing = false;
}
void Browser::stopListening() {
    anticipate(none);
    host.engine.stop();
    ++work->audioId;
    work->preparing = false;
}
Id Browser::playing() const {
    const auto playing = host.engine.playback();
    if (!playing.playing)
        return none;
    if (playing.slot < 0)
        return work->play;
    return playing.token == work->generation ? slots[static_cast<Id>(playing.slot)] : none;
}
void Browser::warn(Text warning) {
    work->headline = std::move(warning);
    work->rebuild = false;
    ++changed;
}
void Browser::clearNotice() {
    if (host.error().isNotEmpty()) {
        host.clearError();
        ++changed;
    } else if (work->headline.isNotEmpty())
        warn({});
    else {
        if (work->sampleWarning.isNotEmpty())
            work->sampleWarning.clear();
        else
            work->unresolved.clear();
        work->auditionError.clear();
        ++changed;
    }
}
bool Browser::canRebuild() const { return work->rebuild && host.error().isEmpty(); }
void Browser::rebuild() {
    if (canRebuild())
        start(work->pendingRoot, work->pending, ScanMode::rebuild, work->pendingMap);
}
void Browser::checkFolders(std::span<const MapInfo> catalog) {
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const bool all = !catalog.empty();
    auto& watch = all ? work->other : work->active;
    if (watch.update()) {
        if (!all)
            sampleNotice();
        ++changed;
    }
    if (!watch.due(now))
        return;
    std::set<Path> roots;
    if (all) {
        for (const auto& map : catalog)
            roots.insert(map.roots.begin(), map.roots.end());
        if (data)
            for (const auto& root : data->roots)
                roots.erase(root);
    } else if (data)
        roots.insert(data->roots.begin(), data->roots.end());
    watch.check(now, roots);
}
bool Browser::offline(const Path& root) const {
    const bool active = data && std::ranges::find(data->roots, root) != data->roots.end();
    return (active ? work->active : work->other).offline(root);
}
bool Browser::checking(const Path& root) const {
    const bool active = data && std::ranges::find(data->roots, root) != data->roots.end();
    return (active ? work->active : work->other).slow(root);
}
bool Browser::padUnavailable(Id pad) const { return pad < kPads && work->failed[pad]; }

void Browser::sampleNotice() {
    if (work->buildFailed) {
        work->sampleWarning = "Could not prepare this kit. Choose Retry to try again.";
        return;
    }
    juce::StringArray pads;
    for (Id i = 0; i < kPads; ++i)
        if (padUnavailable(i))
            pads.add(Text(static_cast<int>(i + 1)));
    Text message;
    if (data)
        for (const auto& root : data->roots) {
            if (!offline(root))
                continue;
            if (!pads.isEmpty() && !std::ranges::any_of(std::views::iota(Id{0}, kPads), [&](Id i) {
                    return padUnavailable(i) && padSource(i) && padSource(i)->path.isAChildOf(root);
                }))
                continue;
            message = "Folder offline. Reconnect " + root.getFullPathName() + ".";
            break;
        }
    if (!pads.isEmpty()) {
        const auto which = pads.size() == 1 ? "Pad " + pads[0] + " is silent. "
                                            : "Pads " + pads.joinIntoString(", ") + " are silent. ";
        if (work->changedFile)
            message = "Sample changed. Restore the original or replace it.";
        else if (message.isEmpty())
            message = "Reconnect the drive or restore the files.";
        message = which + message;
    }
    work->sampleWarning = message;
}
bool Browser::canRetry() const {
    return host.error().isEmpty() && work->headline.isEmpty() && work->sampleWarning.isNotEmpty() && !kitBusy();
}
void Browser::retrySamples() {
    work->active.reset();
    work->other.reset();
    work->auditionError.clear();
    checkFolders();
    if (!kitBusy() && (work->buildFailed || std::ranges::any_of(work->failed, [](bool f) { return f; })))
        loadKit();
    if (!ranking())
        bank();
    ++changed;
}
Text Browser::notice() const {
    if (host.error().isNotEmpty())
        return host.error();
    if (work->headline.isNotEmpty())
        return work->headline;
    if (work->sampleWarning.isNotEmpty())
        return work->sampleWarning;
    return work->unresolved.isNotEmpty() ? work->unresolved : work->auditionError;
}

void Browser::reproject() {
    if (data)
        return work->project(*data);
    for (Id i = 0; i < kPads; ++i)
        work->pads[i] = work->references[i] ? i : none;
}
void Browser::assign(Id pad, Id id) {
    if (pad >= kPads || !sound(id) || locked(pad) || work->pads[pad] == id)
        return;
    auto next = work->pads;
    if (const auto other = std::find(next.begin(), next.end(), id); other != next.end()) {
        if (locked(static_cast<Id>(other - next.begin())))
            return;
        std::swap(*other, next[pad]);
    } else
        next[pad] = id;
    replacePads(next, true);
}
std::uint64_t Browser::assignFile(Id pad, const Path& file) {
    if (pad >= kPads || locked(pad) || file == Path())
        return 0;
    files->droppedPad = none;
    files->fileRevision = host.kit.revision();
    const auto ticket = ++files->fileId;
    files->reader.request({ticket, pad, file});
    files->startTimerHz(30);
    return ticket;
}
std::optional<Id> Browser::readyDrop(std::uint64_t ticket) const {
    if (ticket != files->fileId.load() || files->fileRevision != host.kit.revision())
        return none;
    if (files->isTimerRunning() || work->building)
        return std::nullopt;
    const auto pad = files->droppedPad;
    return !work->buildFailed && pad < kPads && files->droppedKit == work->kitId.load() && work->rendered[pad].source
               ? pad
               : none;
}
void Browser::groove(std::size_t index) {
    if (index >= kGrooves.size())
        return;
    const auto& g = kGrooves[index];
    auto kit = host.kit.get();
    for (std::size_t v = 0; v < kit.beat.patterns.size(); ++v) {
        const auto steps = grooveSteps(v ? g.b : g.a);
        for (Id pad = 0; pad < kPads; ++pad)
            std::copy(steps[pad].begin(), steps[pad].end(), kit.beat.patterns[v].steps[pad].begin());
    }
    kit.beat.chain = static_cast<Chain>(g.chain);
    auto params = host.currentParams();
    params.set(ParamId::tempo, g.tempo);
    params.set(ParamId::swing, g.swing);
    const bool held = editing;
    if (!held)
        host.rememberKit();
    editing = true;
    host.setParams(params);
    change(kit, false);
    editing = held;
}

// What the drag files would be rendered from now.
Browser::Files::DragJob Browser::Files::ask(const Browser& b) {
    DragJob job;
    const auto& k = b.host.kit.get();
    auto p = b.host.currentParams();
    const float wheel = b.host.midiLearn().exportWheel(p[macroParam(0)]);
    const auto name = b.host.presets.currentName();
    job.audio = b.work->rendered;
    job.bpm = beatTempo(p, b.host.sampler);
    job.params = p;
    job.mod = {b.host.playedRoutes(), b.host.curves.all(), wheel};
    for (Id i = 0; i < kPads; ++i) {
        const auto* s = b.padSource(i);
        if (s)
            job.keys[i] = s->clip.digest;
        auto& pad = job.pads[i];
        pad.source = job.audio[i].source.get();
        pad.values.reserve(kParams.size());
        for (const auto& spec : kParams)
            if (const auto owner = padOf(spec.id); owner < 0 || owner == static_cast<int>(i))
                pad.values.push_back(p[spec.id]);
        pad.name = s ? kit::padFileName(i, k.labels, s->caption()) : Text();
        job.beat.sources[i] = job.audio[i].source.get();
    }
    job.beat.params = p;
    job.beat.beat = k.beat;
    job.beat.bpm = job.bpm;
    job.beat.name =
        juce::File::createLegalFileName((name.empty() ? Text("Kindred") : Text::fromUTF8(name.c_str())) + " beat");
    return job;
}
std::uint64_t Browser::printRevision() const {
    hba::core::Fnv1a key;
    auto params = host.currentParams();
    key(std::bit_cast<std::uint32_t>(host.midiLearn().exportWheel(params[macroParam(0)])));
    for (const float v : params.values)
        key(std::bit_cast<std::uint32_t>(v));
    key(std::bit_cast<std::uint64_t>(beatTempo(params, host.sampler)));
    key(host.modulation.revision())(host.curves.revision())(host.kit.revision())(work->renderedRevision);
    const auto depths = host.midiLearn().depths.held(); // the revision counts edits, not what the host moves
    for (std::size_t i = 0; i < depths.targets.size(); ++i)
        key(depths.targets[i])(depths.amounts[i]);
    return key(host.state.state.getProperty(PresetTraits::nameProperty).toString().hashCode64()).value();
}
Browser::Print Browser::print(Id what) const {
    if (!files || what > kPads || !work->kitCurrent())
        return Print::none;
    const auto revision = printRevision();
    const auto& now = files->job(*this, revision);
    if (what < kPads ? !now.audio[what].source : !Files::beats(now.audio, now.beat))
        return Print::none;
    // The system may have emptied its temporary folder since.
    if (files->freshFor(*this, revision)[what] &&
        (what < kPads ? files->freshDone->pads[what] : files->freshDone->beat).existsAsFile())
        return Print::ready;
    const auto done = files->drags.latest();
    const bool answered = done && done->ticket >= files->asked.ticket;
    if (files->asked.ticket && files->asked.wanted[what]) {
        if (files->drags.failed())
            return files->askedAt == revision ? Print::failed : Print::none;
        return !answered ? Print::working : done->failed[what] ? Print::failed : Print::none;
    }
    return Print::none;
}
void Browser::askPrint(Id what) {
    if (!files || what > kPads || !work->kitCurrent() || !host.prepared())
        return;
    const auto current = print(what);
    const auto revision = printRevision();
    if (current == Print::ready || (current == Print::working && files->askedAt == revision))
        return;
    const auto& now = files->job(*this, revision);
    if (what < kPads ? !now.audio[what].source : !Files::beats(now.audio, now.beat))
        return;
    auto job = now;
    const auto done = files->drags.latest();
    // A render still running for an earlier ask is replaced by this one, which makes its prints too.
    if (files->asked.ticket && !files->drags.failed() && !(done && done->ticket >= files->asked.ticket))
        job.wanted = files->asked.wanted;
    job.wanted[what] = true;
    job.ticket = ++files->dragId;
    files->asked = job;
    files->askedAt = revision;
    files->drags.request(std::move(job));
}
Path Browser::padFile(Id pad) const {
    return pad < kPads && print(pad) == Print::ready ? files->freshDone->pads[pad] : Path();
}
Path Browser::beatFile() const { return print(kBeatPrint) == Print::ready ? files->freshDone->beat : Path(); }
Browser::Print Browser::pattern() const {
    if (kit::beatNotes(host.kit.get().beat, host.currentParams()) == 0)
        return Print::none;
    if (!files)
        return Print::ready;
    const auto& now = files->job(*this, printRevision());
    return files->reads(now) ? print(kBeatPrint) : Print::ready;
}
void Browser::askPattern() {
    if (pattern() != Print::ready)
        askPrint(kBeatPrint);
}
Path Browser::patternFile() const {
    if (pattern() != Print::ready || !files)
        return {};
    const auto& now = files->job(*this, printRevision());
    const auto& beat = now.beat.beat;
    const auto rate = Files::rateOf(now.audio);
    const auto bytes = kit::beatMidi(beat, now.params,
                                     files->reads(now) ? files->freshDone->steps
                                                       : beatSteps(now.audio, now.keys, now.params, beat, now.bpm,
                                                                   rate > 0 ? rate : 48000., now.mod),
                                     now.bpm);
    const auto name = now.beat.name + ".mid";
    hba::core::Fnv1a key;
    key.bytes(bytes.data(), bytes.size());
    key(std::string_view(name.toRawUTF8()));
    if (files->midiKey != key.value() || !files->midi.existsAsFile()) {
        files->midi = hba::host::writeTempMidiFile("Kindred", name, bytes);
        files->midiKey = files->midi != Path() ? key.value() : 0;
    }
    return files->midi;
}

bool Browser::exportKit(const Path& parent) {
    if (!hasKit() || !work->kitCurrent() || !host.prepared()) {
        warn("Export the kit once its sounds are prepared and the audio device is running.");
        return false;
    }
    std::array<Text, kPads> names;
    SoundKeys keys{};
    for (Id i = 0; i < kPads; ++i)
        if (const auto* s = padSource(i)) {
            names[i] = s->caption();
            keys[i] = s->clip.digest;
        }
    auto preset = PresetTraits::capture(host.presets.stores());
    preset.name = host.presets.currentName();
    preset.category = "Kits";
    for (auto& pad : preset.kit.pads)
        pad.locked = false;
    auto params = preset.params;
    const float wheel = host.midiLearn().exportWheel(params[macroParam(0)]);
    files->exportAsked = ++files->exportId;
    files->exportDone = 0;
    files->exportCount = 0;
    files->exporter.request({files->exportAsked,
                             parent,
                             work->rendered,
                             keys,
                             preset,
                             params,
                             {host.playedRoutes(), preset.curves, wheel},
                             names,
                             beatTempo(params, host.sampler)});
    return true;
}
Browser::ExportState Browser::exportState() const {
    ExportState out;
    const auto done = files->exporter.latest();
    const bool finished = done && done->ticket == files->exportAsked;
    if (files->exportAsked && files->exporter.failed())
        out.error = "Could not finish the export. Check the destination and try again.";
    out.running = files->exportAsked && !finished && out.error.isEmpty();
    out.done = files->exportDone.load();
    out.count = files->exportCount.load();
    if (finished) {
        out.folder = done->folder;
        out.error = done->error;
    }
    return out;
}
void Browser::refilter() {
    shelf->syncStars();
    if (data) {
        shelf->shown = show(*data, shelf->search, state.families, state.starredOnly, shelf->stars);
        mask = std::move(shelf->shown.mask);
        shelf->shown.mask = {};
        found = shelf->shown.count;
    } else {
        shelf->shown = {};
        mask.clear();
        found = 0;
    }
    ++shelf->version;
    ++changed;
}
void Browser::star(Id id, bool on) {
    const auto* s = sound(id);
    if (!s || starred(id) == on)
        return;
    shelf->favourites->set(s->clip.digest, on);
    if (!shelf->favourites->readable())
        warn("Stars last until Kindred closes: " + shelf->favourites->file().getFullPathName() +
             " cannot be read. Move it away to keep new ones.");
    refilter();
}
bool Browser::starred(Id id) const {
    shelf->syncStars();
    return id < shelf->stars.size() && shelf->stars[id] != 0;
}
Id Browser::starredCount() const {
    shelf->syncStars();
    return static_cast<Id>(std::count(shelf->stars.begin(), shelf->stars.end(), 1));
}
void Browser::families(std::uint32_t next) {
    next &= kAllFamilies;
    if (next == 0)
        next = kAllFamilies;
    if (state.families == next)
        return;
    state.families = next;
    update();
    refilter();
}
void Browser::starredOnly(bool only) {
    if (state.starredOnly == only)
        return;
    state.starredOnly = only;
    update();
    refilter();
}
void Browser::sort(Sort order) {
    if (data && shelf->sorter.failed())
        shelf->requestSort(data);
    if (state.sort == order)
        return;
    state.sort = order;
    ++shelf->version;
    update();
}
const std::array<Id, kFamilies>& Browser::familyCounts() const { return shelf->shown.perFamily; }
const std::vector<Id>& Browser::results() const {
    if (shelf->resultsAt != shelf->version) {
        shelf->listedResults = listed(shelf->order(), mask);
        shelf->resultsAt = shelf->version;
    }
    return shelf->listedResults;
}
float Browser::distance(Id slot) const { return slot > 0 && slot < kBankSize ? shelf->distance[slot] : -1.f; }
} // namespace kd
