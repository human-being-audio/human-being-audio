// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Browser.h"
#include <kd/kit_selector.h>
#include <hba/core/history.h>
#include "PreviewCache.h"
#include "Favourites.h"
#include "Listing.h"
#include <numeric>
#include <hba/host/latest_render.h>
#include <algorithm>
#include <atomic>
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
    KitState kit;
    bool restoreKit{};
};
using Pads = std::array<Id, kPads>;

Text digest(const Sound& s) {
    return Text::toHexString(s.clip.digest.data(), static_cast<int>(s.clip.digest.size()), 0);
}
// A history entry must never retain a whole map. Keep just the source identity,
// display metadata and pad spectrum. Only a local, checksum-verified record
// may supply a path for a pad that is absent from the recalled map.
struct PadReference {
    Sound sound;
    Profile profile;
    juce::MemoryBlock record;
    Text key;

    static Text identity(const juce::MemoryBlock& bytes) {
        auto sum = checksum(bytes.getData(), bytes.getSize());
        return Text::toHexString(sum.data(), static_cast<int>(sum.size()), 0);
    }
    static auto from(const Library& lib, Id id) {
        auto pad = std::make_shared<PadReference>();
        const auto& s = lib.sounds[id];
        pad->sound = s;
        pad->profile = lib.audio[id].profile;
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
using References = std::array<std::shared_ptr<const PadReference>, kPads>;
struct KitJob {
    Generation ticket{};
    References references;
    Mix mix;
    bool prepare{};
};
struct Loaded {
    KitSelector selector;
    References references{};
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
struct Prepared {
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
    struct Edit {
        References references;
        KitState kit;
        bool operator==(const Edit&) const = default;
    };
    hba::core::History<Edit, 128> history;
    // Keep listening history separate. Undo restores the kit exactly, but a fresh
    // roll should explore other choices before offering a rejected hit again.
    KitSelector::Cycle cycle;
    std::uint64_t rng = static_cast<std::uint64_t>(juce::Random::getSystemRandom().nextInt64());
    std::atomic<Generation> kitId{};
    bool building{};
    KitAudio rendered{};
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
    Text headline;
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
          }) {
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

    auto load(const Load& job) -> std::shared_ptr<Loaded> {
        auto out = std::make_shared<Loaded>();
        out->ticket = job.ticket;
        try {
            const auto cancel = [&] { return job.ticket != scanId.load(); };
            const auto progress = [&](Stage stage, Id n, Id count) {
                const std::lock_guard lock(progressLock);
                if (!cancel() && (status.stage != stage || n >= status.done || n == 0))
                    status = {stage, n, count, job.map.name.isNotEmpty() ? job.map.name : job.path.getFileName()};
            };
            if (job.map.id.isNotEmpty() && job.mode == ScanMode::recall)
                out->library = pool.get(maps, job.map.id, cancel);
            else if (job.mode == ScanMode::qualify)
                out->library = maps.qualify(job.map.id, cancel, progress);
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
        if (job.restoreKit) {
            try {
                loadKitRefs(*out, job.kit);
            } catch (const std::exception& e) {
                out->error = Text::fromUTF8(e.what());
            }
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
    void loadKitRefs(Loaded& out, const KitState& kit) const {
        for (Id i = 0; i < kPads; ++i) {
            const auto& hash = kit.hashes[i];
            if (hash.isEmpty())
                continue;
            if (out.library)
                out.references[i] = resolve(*out.library, hash);
            if (!out.references[i])
                out.references[i] = PadReference::recall(referenceDirectory(), kit.references[i], hash);
        }
    }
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
            // A slow remote decode must not delay saving the other five pad references.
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
            for (Id i = 0; i < kPads; ++i) {
                if (job.ticket != kitId.load())
                    return out;
                auto& a = decoded[i];
                const auto& ref = job.references[i];
                if (!ref) {
                    decodedKeys[i] = {};
                    a = {};
                    continue;
                }
                if (!job.prepare)
                    continue;
                const auto& sound = ref->sound;
                keys[i] = sound.clip.digest;
                if (keys[i] != decodedKeys[i]) {
                    try {
                        a = previews.get(sound);
                        decodedKeys[i] = keys[i];
                    } catch (const std::exception& e) {
                        out->notice = Text::fromUTF8(e.what());
                        continue;
                    }
                }
                bank[i] = {a->channels[0], a->channels[1], a->sampleRate, sound.clip.gain};
            }
            if (job.prepare && !sampler.publish(job.ticket, bank, job.mix, keys, &out->sounds) &&
                job.ticket == kitId.load())
                out->error = "Kit could not be prepared. Check the audio device and rescan.";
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
                    } catch (const std::exception& e) {
                        out->error = Text::fromUTF8(e.what());
                    }
                }
                if (!engine.publishBank(job.bank, bank) && job.ticket == bankId.load() && out->error.isEmpty())
                    out->error = "Could not prepare these previews. Check the audio device and rescan.";
            }
        } catch (const std::exception& e) {
            out->error = Text::fromUTF8(e.what());
        }
        return out;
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
        search.clear();
        ready.reset();
        readyFor = nullptr;
        wanted = library.get();
        if (library) {
            sorter.request({library});
            startTimerHz(30);
        }
        ++version;
    }
    void timerCallback() override {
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
    : host(p), work(std::make_unique<Work>(p.engine, p.sampler, std::move(cache))) {
    slots.fill(none);
    shelf = std::make_unique<Shelf>(*this);
}
Browser::~Browser() { stopTimer(); }

Path Browser::starter() {
    const auto bundle = Path::getSpecialLocation(Path::currentApplicationFile);
    return bundle.getChildFile("Contents/Resources/Kindred Studio");
}

void Browser::restore() {
    anticipate(none);
    cancel();
    data.reset();
    host.sampler.clear();
    work->rendered = {};
    work->kitId = 0;
    work->building = false;
    work->pads.fill(none);
    work->references = {};
    work->selector = {};
    work->history.clearHistory();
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
    target.kit = {};
    target.kitMidi = false;
    target.query.clear();
    target.pin.clear();
    target.zoom = 1;
    target.x = target.y = 0;
    target.nearby = false;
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
        work->status = {mode == ScanMode::qualify                         ? Stage::qualify
                        : map.id.isNotEmpty() && mode == ScanMode::recall ? Stage::opening
                                                                          : Stage::discover,
                        0, 0, map.name.isNotEmpty() ? map.name : root.getFileName()};
    }
    const bool keepKit = data ? (data->mapId.isNotEmpty() || map.id.isNotEmpty() || !map.roots.empty()) : hasKit();
    work->loader.request({id, root, mode, std::move(map), work->pending.kit, !keepKit});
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
        if (done && done->ticket == work->scanId.load()) {
            work->scanning = false;
            ++changed;
            if (!done->library) {
                if (!data && !hasKit() && state.mapId.isNotEmpty() && state.mapId == work->pending.mapId)
                    indexKit();
                warn(done->error);
                work->rebuild = done->rebuild;
            } else if (done->library->sounds.empty()) {
                warn("No playable sounds. " + (done->library->issues.empty() ? Text{} : done->library->issues.front()));
            } else {
                const bool keepKit = data ? (data->mapId.isNotEmpty() || done->library->mapId.isNotEmpty()) : hasKit();
                const bool refreshing =
                    data && data->mapId == done->library->mapId && data->location == done->library->location;
                if (keepKit) {
                    work->pending.kit = state.kit;
                    work->pending.kitMidi = state.kitMidi;
                }
                work->pending.mapId = done->library->mapId;
                ++work->audioId;
                work->preparing = false;
                work->generation = 0;
                ++work->bankId;
                work->banking = false;
                work->play = none;
                host.engine.clear();
                data = done->library;
                shelf->loaded(data);
                mask.clear();
                found = data->sounds.size();
                trail.clear();
                cursor = 0;
                slots.fill(none);
                if (!refreshing) {
                    // Display preferences belong to the editor, even across a folder change.
                    work->pending.width = state.width;
                    work->pending.height = state.height;
                    work->pending.reduceMotion = state.reduceMotion;
                    work->pending.highContrast = state.highContrast;
                    state = work->pending;
                }
                if (data->notice.isNotEmpty())
                    warn(data->notice);
                work->selector = done->selector;
                if (keepKit)
                    switchKit();
                else
                    indexKit();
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
        if (result && result->ticket == work->queryId.load()) {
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
        if (prep && prep->ticket == work->audioId.load()) {
            work->preparing = false;
            if (prep->error.isNotEmpty())
                warn(prep->error);
        }
    }
    if (work->banking) {
        const auto ready = work->neighbours.latest();
        if (ready && ready->ticket == work->bankId.load()) {
            work->banking = false;
            if (ready->error.isNotEmpty())
                warn(ready->error);
        }
    }
    if (work->building) {
        const auto result = work->builder.latest();
        if (result && result->ticket == work->kitId.load()) {
            work->building = false;
            work->rendered = result->sounds;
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
    work->neighbours.request({++work->bankId, work->generation, 0, data, slots, none});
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
void Browser::indexKit() {
    host.sampler.clear();
    work->rendered = {};
    work->kitId = 0;
    work->building = false;
    work->history.clearHistory();
    work->cycle = {};
    work->references = work->loader.latest()->references;
    if (data)
        work->project(*data);
    for (Id i = 0; i < kPads; ++i) {
        if (work->references[i])
            state.kit.references[i] = work->references[i]->key;
        else if (state.kit.hashes[i].isNotEmpty())
            warn("A saved kit sound is unavailable. Its pad is silent.");
    }
    applyMix();
    loadKit();
}
void Browser::switchKit() {
    work->cycle = {};
    bool recovered = false;
    for (Id i = 0; i < kPads; ++i) {
        if (state.kit.hashes[i].isEmpty())
            continue;
        if (auto ref = Work::resolve(*data, state.kit.hashes[i])) {
            if (padSource(i) && ref->key == state.kit.references[i])
                continue;
            work->references[i] = ref;
            state.kit.references[i] = ref->key;
            recovered = true;
        }
    }
    work->project(*data);
    if (recovered) {
        applyMix();
        return loadKit();
    }
    // A refresh after reconnecting can restore a missing source. Keep a complete
    // bank and its running beat untouched while changing the browsing context.
    if (!work->building && host.prepared())
        for (Id i = 0; i < kPads; ++i)
            if (padSource(i) && !work->rendered[i].source)
                return loadKit();
}
PadAudio Browser::renderedPad(Id index) const {
    if (index >= kPads || work->building)
        return {};
    return work->rendered[index];
}
bool Browser::hasKit() const {
    return std::ranges::any_of(work->references, [](const auto& ref) { return bool(ref); });
}
bool Browser::kitBusy() const { return work->building; }
Id Browser::padSound(Id i) const { return i < kPads && sound(work->pads[i]) ? work->pads[i] : none; }
const Sound* Browser::padSource(Id i) const {
    return i < kPads && work->references[i] ? &work->references[i]->sound : nullptr;
}
const Profile* Browser::padProfile(Id i) const {
    return i < kPads && work->references[i] ? &work->references[i]->profile : nullptr;
}
void Browser::applyMix() {
    SoundKeys keys{};
    for (Id i = 0; i < kPads; ++i)
        if (const auto* s = padSource(i))
            keys[i] = s->clip.digest;
    host.sampler.controls(state.kit.mix, keys);
}
void Browser::loadKit() {
    if (!hasKit()) {
        host.sampler.clear();
        work->rendered = {};
        work->kitId = 0;
        work->building = false;
        return;
    }
    work->kitId = host.sampler.request();
    work->building = true;
    work->builder.request({work->kitId.load(), work->references, state.kit.mix, host.prepared()});
    startTimerHz(60);
}
void Browser::showKit() {
    anticipate(none);
    if ((!data && !hasKit()) || state.kit.open)
        return;
    host.engine.stop();
    state.kit.open = true;
    if (std::all_of(state.kit.hashes.begin(), state.kit.hashes.end(),
                    [](const Text& hash) { return hash.isEmpty(); })) {
        state.kitMidi = true;
        const auto first = work->selector.first(work->pads, state.kit.locked);
        if (first != work->pads) {
            replacePads(first);
            work->history.clearHistory();
            return;
        }
    }
    update();
}
void Browser::lockPad(Id i) {
    if (i >= kPads)
        return;
    rememberKit();
    state.kit.locked[i] = !state.kit.locked[i];
    update();
}
void Browser::mix(const Mix& m, bool continuedDrag) {
    if (!validMix(m) || m == state.kit.mix)
        return;
    if (!continuedDrag)
        rememberKit();
    bool pitch = false;
    for (Id i = 0; i < kPads; ++i)
        pitch |= state.kit.mix.pads[i].renderChanged(m.pads[i]);
    state.kit.mix = m;
    applyMix();
    if (pitch)
        loadKit();
    update();
}
bool Browser::canRoll(Id pad) const {
    if (pad == none && work->selector.first(work->pads, state.kit.locked) != work->pads)
        return true;
    for (Id i = 0; i < kPads; ++i)
        if ((pad == none || pad == i) && !state.kit.locked[i] && work->selector.canChange(work->pads, i))
            return true;
    return false;
}
void Browser::roll(Id pad) {
    if (!canRoll(pad))
        return;
    auto fixed = state.kit.locked;
    if (pad != none) {
        fixed.fill(true);
        fixed[pad] = false;
    }
    const auto next = work->selector.reroll(work->pads, fixed, work->cycle, work->rng);
    // Switching maps preserves even empty slots. Only an explicit whole-kit
    // draw can populate them, and only from the new map's eligible sounds.
    replacePads(pad == none ? work->selector.first(next, fixed) : next);
}
Id Browser::pinPad() const {
    if (!sound(selected()))
        return none;
    const auto it = std::find(work->pads.begin(), work->pads.end(), selected());
    return it == work->pads.end() ? none : static_cast<Id>(it - work->pads.begin());
}
bool Browser::canAssignPin(Id pad) const {
    if (pad >= kPads || !sound(selected()) || state.kit.locked[pad] || work->pads[pad] == selected())
        return false;
    const auto other = pinPad();
    return other == none || !state.kit.locked[other];
}
void Browser::assignPin(Id pad) {
    if (!canAssignPin(pad))
        return;
    auto next = work->pads;
    if (const auto other = pinPad(); other != none)
        std::swap(next[other], next[pad]);
    else
        next[pad] = selected();
    replacePads(next);
}
bool Browser::canUndoKit() const { return work->history.canUndo(); }
bool Browser::canRedoKit() const { return work->history.canRedo(); }
void Browser::undoKit() { stepKit(false); }
void Browser::redoKit() { stepKit(true); }
void Browser::stepKit(bool redo) {
    const Work::Edit current{work->references, state.kit};
    const auto prior = redo ? work->history.redo(current) : work->history.undo(current);
    if (!prior)
        return;
    const bool changedPads = prior->references != work->references;
    bool rebuild = changedPads;
    for (Id i = 0; i < kPads; ++i)
        rebuild |= prior->kit.mix.pads[i].renderChanged(state.kit.mix.pads[i]);
    const bool open = state.kit.open;
    state.kit = prior->kit;
    state.kit.open = open;
    work->references = prior->references;
    if (changedPads && data)
        work->project(*data);
    applyMix();
    if (rebuild)
        loadKit();
    update();
}
void Browser::rememberKit() { work->history.push({work->references, state.kit}); }
void Browser::finishMixGesture() {
    if (work->history.dropIfUnchanged({work->references, state.kit}))
        ++changed;
}
void Browser::replacePads(const Pads& next) {
    rememberKit();
    const auto before = work->references;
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
        state.kit.hashes[i] = ref ? digest(ref->sound) : Text{};
        state.kit.references[i] = ref ? ref->key : Text{};
        state.kit.mix.pads[i].region = {};
        work->pads[i] = ref && !sound(next[i]) ? data->sounds.size() + i : next[i];
    }
    applyMix();
    loadKit();
    update();
}
void Browser::routeMidi(bool kit) {
    if (state.kitMidi == kit)
        return;
    if (kit)
        host.engine.stop();
    else
        host.sampler.stop();
    state.kitMidi = kit;
    update();
}
void Browser::view(bool nearby) {
    anticipate(none);
    if (nearby != state.nearby || state.kit.open) {
        if (state.kit.open)
            host.sampler.beat(false);
        state.kit.open = false;
        state.nearby = nearby;
        update();
    }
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
void Browser::options(bool reduced, bool contrast) {
    state.reduceMotion = reduced;
    state.highContrast = contrast;
    update();
}
void Browser::resize(int width, int height) {
    state.width = width;
    state.height = height;
    host.setSession(state);
}

PreviewStats Browser::cacheStats() const { return work->previews.stats(); }
void Browser::anticipate(Id id) {
    ++work->hoverId;
    work->hover = none;
    const auto* s = sound(id);
    if (!s || !host.prepared() || scanning() || state.kit.open || !visible(id) ||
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
void Browser::playSlot(int index) {
    if (index >= 0 && index < kBankSize)
        listen(slots[static_cast<Id>(index)]);
}
void Browser::stop() {
    anticipate(none);
    host.sampler.stop();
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
    } else
        warn({});
}
bool Browser::canCheckShots() const {
    return data && !scanning() && data->mapId.isNotEmpty() && data->notice.isNotEmpty() && notice() == data->notice;
}
void Browser::checkShots() {
    if (canCheckShots())
        start({}, state, ScanMode::qualify, {data->mapId, data->mapName, {}});
}
bool Browser::canRebuild() const { return work->rebuild && host.error().isEmpty(); }
void Browser::rebuild() {
    if (canRebuild())
        start(work->pendingRoot, work->pending, ScanMode::rebuild, work->pendingMap);
}
Text Browser::notice() const { return host.error().isNotEmpty() ? host.error() : work->headline; }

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
    if (state.sort == order)
        return;
    state.sort = order;
    ++shelf->version;
    update();
}
const std::array<Id, kFamilies>& Browser::familyCounts() const { return shelf->shown.perFamily; }
Id Browser::starredShown() const { return shelf->shown.starred; }
const std::vector<Id>& Browser::results() const {
    if (shelf->resultsAt != shelf->version) {
        shelf->listedResults = listed(shelf->order(), mask);
        shelf->resultsAt = shelf->version;
    }
    return shelf->listedResults;
}
const std::vector<Id>& Browser::starredResults() const {
    shelf->syncStars();
    if (shelf->starredAt != shelf->version) {
        shelf->listedStarred = shelf->stars.empty() ? std::vector<Id>{} : listed(shelf->order(), mask, shelf->stars);
        shelf->starredAt = shelf->version;
    }
    return shelf->listedStarred;
}
bool Browser::sorting() const { return data && shelf->readyFor != data.get(); }
float Browser::distance(Id slot) const { return slot > 0 && slot < kBankSize ? shelf->distance[slot] : -1.f; }
} // namespace kd
