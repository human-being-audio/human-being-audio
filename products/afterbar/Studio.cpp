// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Studio.h"
#include <nlohmann/json.hpp>
#include <array>
#include <bit>
#include <numeric>
#include <utility>

namespace afterbar {
Clip arpeggiate(const Clip& source, Arp direction, int step) {
    if (source.notes.empty() || source.drums || step <= 0 || step > resolution)
        throw std::runtime_error("Select pitched MIDI on the arpeggio source first.");
    Clip out{source.grid, source.bars};
    std::vector<Note> held;
    size_t next = 0;
    int tick = source.notes.front().tick, phase = 0;
    while (tick < source.ticks()) {
        std::erase_if(held, [&](Note n) { return n.tick + n.length <= tick; });
        if (held.empty()) {
            if (next == source.notes.size())
                break;
            tick = std::max(tick, source.notes[next].tick);
            phase = 0;
        }
        while (next < source.notes.size() && source.notes[next].tick <= tick) {
            auto n = source.notes[next++];
            if (n.tick + n.length > tick)
                held.push_back(n);
        }
        if (held.empty())
            continue;
        std::sort(held.begin(), held.end(), [](Note a, Note b) { return a.pitch < b.pitch; });
        int count = int(held.size());
        int index = phase % count;
        if (direction == Arp::down)
            index = count - 1 - index;
        if (direction == Arp::bounce && count > 1)
            index = count - 1 - std::abs(count - 1 - phase % (2 * count - 2));
        auto note = held[index];
        if (out.notes.size() == maxNotes)
            throw std::runtime_error("Shorten the chords or choose a slower arp.");
        out.notes.push_back(
            {tick, note.pitch, std::min(std::max(1, 3 * step / 4), note.tick + note.length - tick), note.velocity});
        int release = 0;
        for (auto n : held)
            release = std::max(release, n.tick + n.length);
        tick = std::min(tick + step, release);
        ++phase;
    }
    return out;
}

bool samePerformance(const Clip& a, const Clip& b) {
    return !a.notes.empty() && a.grid == b.grid && a.bars == b.bars && a.drums == b.drums && a.bends == b.bends &&
           a.bendRange == b.bendRange &&
           std::equal(a.notes.begin(), a.notes.end(), b.notes.begin(), b.notes.end(), [](Note x, Note y) {
               return x.tick == y.tick && x.length == y.length && x.velocity == y.velocity;
           });
}

Clip pickBars(const Lane& lane, const std::vector<int>& slots) {
    auto original = lane.selected();
    if (!original || slots.size() != size_t(original->bars) || slots.empty())
        throw std::runtime_error("Choose one take per bar.");
    Clip result{original->grid, original->bars};
    result.drums = original->drums;
    result.bendRange = original->bendRange;
    result.bends = original->bends;
    for (int bar = 0; bar < original->bars; ++bar) {
        auto clip = lane.at(slots[bar]);
        if (!clip || !samePerformance(*original, *clip))
            throw std::runtime_error("Pick takes with the same timing, velocities and bends.");
        // A note belongs to the bar in which it starts, including its entire release.
        while (result.notes.size() < clip->notes.size()) {
            auto n = clip->notes[result.notes.size()];
            if (n.tick >= (bar + 1) * clip->grid.ticks())
                break;
            result.notes.push_back(n);
        }
    }
    std::array<int, 128> release{};
    for (auto n : result.notes) {
        if (release[n.pitch] > n.tick)
            throw std::runtime_error("A note rings into bar " + std::to_string(1 + n.tick / result.grid.ticks()) +
                                     ". Choose another take on either side.");
        release[n.pitch] = n.tick + n.length;
    }
    return result;
}

std::vector<int> inputNotes(Clip& clip, const drums::Map& map) {
    std::array<int, 128> read{};
    for (int key = 0; key < 128; ++key)
        read[size_t(key)] = map.input(key);
    std::array<bool, 128> kept{};
    for (auto& n : clip.notes) {
        if (const int gm = read.at(size_t(n.pitch)); gm >= 0)
            n.pitch = gm;
        else
            kept[size_t(n.pitch)] = true;
    }
    clip.notes = shareKeys(clip.notes);
    std::vector<int> result;
    for (int key = 0; key < 128; ++key)
        if (kept[size_t(key)])
            result.push_back(key);
    return result;
}

std::string borrowedKeys(const Clip& clip, const drums::Map& map) {
    const auto name = [](int pitch) {
        const auto hit = drums::gmName(pitch);
        return hit.empty() ? "Note " + std::to_string(pitch) : std::string(hit);
    };
    std::array<bool, 128> seen{};
    std::array<int, 128> end{}, source{};
    std::string said, met;
    int count = 0;
    for (auto n : clip.notes) {
        const int hit = playedAs(map, n.pitch), key = sentOn(map, n.pitch);
        if (hit != n.pitch && !std::exchange(seen.at(size_t(n.pitch)), true) && ++count <= 2)
            said += (count == 1 ? name(n.pitch) + " plays as " : ", " + name(n.pitch) + " as ") +
                    (hit < 0 ? "itself" : name(hit));
        if (met.empty() && end.at(size_t(key)) > n.tick && source[size_t(key)] != n.pitch)
            met = name(source[size_t(key)]) + " and " + name(n.pitch) + " meet on key " + std::to_string(key) +
                  ", where one plays at a time";
        source[size_t(key)] = n.pitch;
        end[size_t(key)] = n.tick + n.length;
    }
    if (count > 2)
        said += ", and " + std::to_string(count - 2) + (count == 3 ? " more hit takes" : " more hits take") +
                " the nearest piece";
    return said + (said.empty() || met.empty() ? "" : ". ") + met;
}

Timeline timeline(const Song& song, Listen listen) {
    Timeline path;
    auto put = [&](int i, int pick, int tick) {
        if (auto c = song.lanes[i].at(pick))
            path.push_back({c, tick, i, pick});
    };
    const auto& lane = song.lane();
    if (listen == Listen::song) {
        // Every selected take starts the last section together, each chain leading up to it from earlier sections,
        // as the takes were written. A part playing A or B plays in the first section.
        std::array<std::vector<int>, maxLanes> chains;
        size_t sections = 1;
        for (int i = 0; i < song.count(); ++i)
            if (song.audible(i)) {
                const auto& track = song.lanes[i];
                chains[i] = track.chain(track.pick);
                if (track.pick >= 2)
                    sections = std::max({sections, size_t(2), chains[i].size()});
            }
        auto section = [&](int i, size_t step) {
            return song.lanes[i].pick >= 2 ? sections - chains[i].size() + step : step;
        };
        std::vector<int> start(sections + 1);
        for (int i = 0; i < song.count(); ++i)
            for (size_t step = 0; step < chains[i].size(); ++step) {
                auto& end = start[section(i, step) + 1];
                end = std::max(end, song.lanes[i].at(chains[i][step])->ticks());
            }
        std::partial_sum(start.begin(), start.end(), start.begin());
        for (size_t k = 0; k < sections; ++k)
            for (int i = 0; i < song.count(); ++i)
                for (size_t step = 0; step < chains[i].size(); ++step)
                    if (section(i, step) == k)
                        put(i, chains[i][step], start[k]);
        for (int i = 0; i < song.count(); ++i)
            if (song.audible(i) && song.lanes[i].lands(song.lanes[i].pick))
                put(i, 1, start[sections]);
    } else if (listen == Listen::mix) {
        for (int i = 0; i < song.count(); ++i)
            if (song.audible(i))
                put(i, song.lanes[i].pick, 0);
    } else if (listen == Listen::context && lane.pick >= 2) {
        int tick = 0;
        for (int slot : lane.context(lane.pick)) {
            put(song.focus, slot, tick);
            tick += lane.at(slot)->ticks();
        }
    } else
        put(song.focus, lane.pick, 0);
    return path;
}

using Json = nlohmann::json;
using Error = std::runtime_error;
static_assert(std::endian::native == std::endian::little);

static void checkSound(const Clip& midi, const Clip& sound) {
    if (midi.notes.empty() || sound.audio.empty() || sound.sound || !sound.notes.empty() || !sound.bends.empty() ||
        !(sound.sampleRate >= 8000 && sound.sampleRate <= 192000) || sound.audio.size() > maxFrames ||
        sound.audio.size() > maxSeconds * sound.sampleRate ||
        (!sound.right.empty() && sound.right.size() != sound.audio.size()))
        throw Error("Use a mono or stereo recording of up to 150 seconds for a MIDI clip.");
    if (midi.grid != sound.grid || (midi.bars != sound.bars && sound.bars != 1) || !sound.fitsGrid())
        throw Error("Match the MIDI tempo and meter. Print one bar or the whole clip.");
    bool signal = false;
    for (auto* ch : {&sound.audio, &sound.right})
        for (float x : *ch) {
            if (!std::isfinite(x))
                throw Error("Sound contains invalid samples.");
            signal |= std::abs(x) > silenceThreshold;
        }
    if (!signal)
        throw Error("Silent print. Check the instrument output and input routing.");
}

static void checkExcerpt(const Clip& c) {
    if (c.use != SoundUse::last)
        return;
    if (c.sound->bars < 2)
        throw Error("A one-bar print already contains only one bar.");
    for (auto* ch : {&c.sound->audio, &c.sound->right})
        if (!ch->empty() && std::any_of(ch->begin() + c.soundStart(), ch->end(),
                                        [](float v) { return std::abs(v) > silenceThreshold; }))
            return;
    throw Error("The last bar is silent. Choose Full print or record another pass.");
}

void Lane::setSound(Source recording, SoundUse use) {
    auto current = selected();
    if (!current || current->notes.empty())
        throw Error("Select a MIDI clip before printing sound.");
    if (recording && current->sound != recording)
        checkSound(*current, *recording);
    if (use != SoundUse::local && !recording)
        throw Error("Print or drop audio before including sound.");
    if (current->sound == recording && current->use == use)
        return;
    auto next = std::make_shared<Clip>(*current);
    next->sound = std::move(recording);
    next->use = use;
    checkExcerpt(*next);
    (pick == 0 ? a : pick == 1 ? b : takes.at(pick - 2).clip) = std::move(next);
}

KitRead Lane::readThroughKit(int slot, bool named, bool generalMidi) {
    auto& clip = slot ? b : a;
    if (voice != Voice::drums || kit == drums::Map{} || !clip || clip->notes.empty())
        return {};
    auto read = std::make_shared<Clip>(*clip);
    const auto kept = inputNotes(*read, kit);
    const std::string kitName(drums::names.at(size_t(kit.kit)));
    auto list = [](const std::vector<int>& keys) {
        std::string text = keys.size() == 1 ? "key " : "keys ";
        for (size_t i = 0; i < keys.size(); ++i)
            text += (i == 0 ? "" : i + 1 == keys.size() ? " and " : ", ") + std::to_string(keys[i]);
        return text;
    };
    const auto lead = named ? name + " read" : std::string("Read");
    auto kitSaid = lead + " as " + kitName + (kit == drums::Map{kit.kit} ? " keys." : " keys with your assignments.");
    if (!kept.empty()) {
        auto keys = list(kept);
        keys[0] = 'K';
        kitSaid += kept.size() == 1 ? " " + keys + " is not in this kit's map and reads as GM."
                                    : " " + keys + " are not in this kit's map and read as GM.";
    }
    const bool gmDrums = std::ranges::all_of(clip->notes, [](Note n) { return !drums::gmName(n.pitch).empty(); });
    if (generalMidi || (gmDrums && !kept.empty()))
        return {lead + " as GM" +
                    (generalMidi ? ": the file says General MIDI."
                                 : ": " + kitName + " plays nothing on " + list(kept) + "."),
                kitSaid, kitName, std::move(read), true};
    auto arrived = std::exchange(clip, std::move(read));
    return {kitSaid, lead + " as GM.", kitName, std::move(arrived), false};
}

static Json encode(const Grid& g) { return Json::array({g.bpm, g.numerator, g.denominator}); }
static Grid readGrid(const Json& j) {
    Grid g{j.at(0), j.at(1), j.at(2)};
    if (!g.valid())
        throw Error("Invalid project clock.");
    return g;
}
static Json encode(const Source& c) {
    if (!c)
        return nullptr;
    Json data{{"clock", encode(c->grid)}, {"bars", c->bars}, {"drums", c->drums}};
    if (c->audio.empty()) {
        if (c->sound) {
            data["sound"] = encode(c->sound);
            data["soundUse"] = int(c->use);
        }
        if (c->bendRange != 2)
            data["bendRange"] = c->bendRange;
        for (auto b : c->bends)
            data["bends"].push_back({b.tick, b.value});
        auto& notes = data["notes"];
        for (auto n : c->notes)
            notes.push_back({n.tick, n.pitch, n.length, n.velocity});
    } else {
        data["rate"] = c->sampleRate;
        auto* first = reinterpret_cast<const std::uint8_t*>(c->audio.data());
        data["pcm"] = Json::binary(Bytes(first, first + c->audio.size() * sizeof(float)));
        if (!c->right.empty()) {
            first = reinterpret_cast<const std::uint8_t*>(c->right.data());
            data["right"] = Json::binary(Bytes(first, first + c->right.size() * sizeof(float)));
        }
    }
    return data;
}
// A saved recording this far off its tempo still opens, at its bars' length: a host may show one decimal.
constexpr double tempoRounding = .05;
static Source readSource(const Json& j, bool take = false, bool print = false) {
    if (!take && j.is_null())
        return {};
    if ((print && !j.contains("pcm")) || (j.contains("sound") && (print || j.contains("pcm"))) ||
        (j.contains("sound") != j.contains("soundUse")))
        throw Error("Invalid sound attachment.");
    Clip c{readGrid(j.at("clock")), j.at("bars")};
    if (c.bars < 1 || c.bars > 128)
        throw Error("Invalid clip length.");
    c.drums = j.at("drums");
    if (!take && j.contains("pcm")) {
        c.sampleRate = j.at("rate");
        const auto& bytes = j.at("pcm").get_binary();
        if (!(c.sampleRate >= 8000 && c.sampleRate <= 192000) || bytes.empty() ||
            bytes.size() > maxFrames * sizeof(float) || bytes.size() % sizeof(float) ||
            bytes.size() / sizeof(float) > maxSeconds * c.sampleRate ||
            std::abs(c.gridFrames() - double(bytes.size() / sizeof(float))) >
                gridSlack + c.gridFrames() * tempoRounding / c.grid.bpm)
            throw Error("Invalid project recording.");
        c.audio.resize(bytes.size() / sizeof(float));
        std::memcpy(c.audio.data(), bytes.data(), bytes.size());
        if (j.contains("right")) {
            const auto& right = j.at("right").get_binary();
            if (right.size() != bytes.size())
                throw Error("Invalid stereo recording.");
            c.right.resize(c.audio.size());
            std::memcpy(c.right.data(), right.data(), right.size());
        }
        // Afterbar 0.15.1 and earlier recorded what the host sent, samples that are not numbers included.
        for (auto* ch : {&c.audio, &c.right})
            std::ranges::replace_if(*ch, [](float sample) { return !std::isfinite(sample); }, 0.f);
        c.fitGrid();
    } else {
        c.bendRange = j.value("bendRange", 2);
        if (!validBendRange(c.bendRange))
            throw Error("Invalid source bend range.");
        if (j.contains("bends")) {
            for (auto& event : j.at("bends")) {
                Bend b{event.at(0), event.at(1)};
                if (b.tick < 0 || b.tick > c.ticks() || b.value < 0 || b.value > 16383 || c.bends.size() >= maxNotes ||
                    (!c.bends.empty() && b.tick < c.bends.back().tick))
                    throw Error("Invalid pitch wheel data.");
                c.bends.push_back(b);
            }
        }
        const auto& notes = j.at("notes");
        if (!notes.is_array() || notes.empty() || notes.size() > maxNotes)
            throw Error("Invalid project note count.");
        std::array<int, 128> release{};
        for (const auto& row : notes) {
            Note n{row.at(0), row.at(1), row.at(2), row.at(3)};
            if (n.pitch < 0 || n.pitch > 127 || n.velocity < 1 || n.velocity > 127 || n.tick < 0 ||
                n.tick >= c.ticks() || n.length < 1 || n.length > c.ticks() - n.tick || release[n.pitch] > n.tick ||
                (!c.notes.empty() && n.tick < c.notes.back().tick))
                throw Error("Invalid project note.");
            release[n.pitch] = n.tick + n.length;
            c.notes.push_back(n);
        }
    }
    if (j.contains("sound")) {
        const auto& use = j.at("soundUse");
        if (!use.is_number_integer() || use < 0 || use > int(SoundUse::full) || j.at("sound").is_null())
            throw Error("Invalid sound choice.");
        c.sound = readSource(j.at("sound"), false, true);
        checkSound(c, *c.sound);
        c.use = SoundUse(use.get<int>());
        checkExcerpt(c);
    }
    return std::make_shared<Clip>(std::move(c));
}

// CBOR writes every clip occurrence, even when A and a take share their backing store.
// Bound container headers and scalar fields here so a large session never has to be encoded to check it.
size_t Song::encodedBound() const {
    size_t size = 1024 + brief.size();
    auto countClip = [&](const Source& c) {
        if (!c)
            return;
        auto& audio = c->sound ? *c->sound : *c;
        size += 1024 + 22 * c->notes.size() + 12 * c->bends.size() +
                sizeof(float) * (audio.audio.size() + audio.right.size());
    };
    for (auto& l : lanes) {
        size += 4096 + l.name.size() + l.character.size();
        countClip(l.a);
        countClip(l.b);
        for (auto& t : l.takes) {
            size += 256 + t.name.size() + t.idea.size() + t.key.size();
            countClip(t.clip);
        }
    }
    return size;
}
void Song::checkSize() const {
    if (encodedBound() > size_t(projectMiB) * 1024 * 1024)
        throw Error("This exceeds the project size limit. Shorten a recording or remove an unused print.");
}
Bytes saveSong(const Song& s, const ClickSettings* app, float audition) {
    Json j{{"afterbar", 2},       {"focus", s.focus}, {"clock", encode(s.grid)},
           {"mode", int(s.mode)}, {"bars", s.bars},   {"brief", s.brief}};
    if (audition != 1.f)
        j["audition"] = audition;
    if (app)
        j["metronome"] = {{"mode", int(app->mode)}, {"bars", app->bars}};
    if (!s.receipt.empty())
        j["receipt"] = s.receipt;
    if (s.send != Send::off)
        j["send"] = int(s.send);
    for (auto& l : s.lanes) {
        Json track{{"name", l.name}, {"voice", int(l.voice)}, {"channel", l.channel},  {"pick", l.pick},
                   {"mute", l.mute}, {"solo", l.solo},        {"takes", Json::array()}};
        if (l.kit != drums::Map{}) {
            track["kit"] = int(l.kit.kit);
            for (int i = 0; i < 128; ++i)
                if (l.kit.custom[i] >= 0)
                    track["assign"].push_back({i, l.kit.custom[i]});
        }
        if (l.bendRange != 2)
            track["bendRange"] = l.bendRange;
        if (l.mixReference)
            track["mixReference"] = true;
        if (l.included != s.audible(int(&l - s.lanes.data())))
            track["included"] = l.included;
        if (l.arpSource >= 0)
            track["arp"] = l.arpSource;
        if (!l.character.empty())
            track["character"] = l.character;
        track["a"] = encode(l.a);
        track["b"] = encode(l.b);
        for (auto& t : l.takes) {
            Json item{{"name", t.name}, {"idea", t.idea}, {"cost", t.dollars}, {"clip", encode(t.clip)}};
            if (!t.key.empty())
                item["key"] = t.key;
            if (t.from != legacy) {
                item["from"] = t.from;
                item["landing"] = t.landing;
            }
            track["takes"].push_back(std::move(item));
        }
        j["tracks"].push_back(std::move(track));
    }
    // A buffer that grows as it fills holds the recordings again at every doubling.
    Bytes out;
    out.reserve(s.encodedBound());
    Json::to_cbor(j, out);
    return out;
}

// The JSON library's reader calls itself for each array or map inside another, so a file of nothing but opening arrays
// would run the host out of stack. saveSong nests eight deep and writes every length; this reads only those lengths.
static void checkNesting(std::span<const std::uint8_t> bytes) {
    const auto refuse = [] { throw Error("Unsupported Afterbar session."); };
    std::array<std::uint64_t, 16> left{1};
    size_t depth = 1, at = 0;
    while (depth > 0) {
        if (left[depth - 1] == 0) {
            --depth;
            continue;
        }
        --left[depth - 1];
        if (at == bytes.size())
            refuse();
        const int kind = bytes[at] >> 5, info = bytes[at] & 31;
        ++at;
        const size_t extra = info < 24 ? 0 : size_t{1} << (info - 24);
        if (info > 27 || kind == 6 || extra > bytes.size() - at)
            refuse();
        std::uint64_t value = extra ? 0 : std::uint64_t(info);
        for (size_t i = 0; i < extra; ++i)
            value = value << 8 | bytes[at++];
        if (kind < 2 || kind == 7)
            continue;
        if (value > bytes.size() - at)
            refuse();
        if (kind < 4) {
            at += size_t(value);
            continue;
        }
        if (depth == left.size())
            refuse();
        left[depth++] = kind == 5 ? 2 * value : value;
    }
}

Song readSong(std::span<const std::uint8_t> bytes, ClickSettings* app, float* audition) {
    Song s;
    if (bytes.empty())
        return s;
    checkNesting(bytes);
    auto j = Json::from_cbor(bytes.begin(), bytes.end());
    if (audition) {
        const float value = j.value("audition", 1.f);
        if (!(value >= 0.f && value <= 1.f))
            throw std::runtime_error("Invalid audition level.");
        *audition = value;
    }
    if (app && j.contains("metronome")) {
        const auto& click = j.at("metronome");
        auto mode = click.at("mode").get<int>();
        if (mode < 0 || mode > ClickSettings::on)
            throw Error("Invalid click mode.");
        *app = {ClickSettings::Mode(mode), click.at("bars").get<int>()};
        if (!app->valid())
            throw Error("Invalid count-in.");
    }
    if (j.at("afterbar") != 2 || !j.at("tracks").is_array() || j.at("tracks").empty() ||
        j.at("tracks").size() > maxLanes)
        throw Error("Unsupported Afterbar session.");
    s.lanes.resize(j.at("tracks").size());
    auto send = j.value("send", 0);
    if (send < 0 || send > 2)
        throw Error("Invalid MIDI output.");
    s.send = Send(send);
    s.grid = readGrid(j.at("clock"));
    s.bars = j.at("bars");
    s.brief = j.at("brief");
    s.receipt = j.value("receipt", "");
    s.focus = j.at("focus");
    int mode = j.at("mode");
    if (mode < 0 || mode > int(Mode::vary) || s.focus < 0 || s.focus >= s.count() || s.bars < 1 || s.bars > 64 ||
        s.brief.size() > 4096 || s.receipt.size() > 256)
        throw Error("Invalid session options.");
    s.mode = static_cast<Mode>(mode);
    for (int i = 0; i < s.count(); ++i) {
        auto& l = s.lanes[i];
        const auto& t = j.at("tracks")[i];
        auto number = [](const Json& value, int limit) {
            if (!value.is_number_integer() || value < 0 || value >= limit)
                throw Error("Invalid drum map number.");
            return value.get<int>();
        };
        if (t.contains("kit"))
            l.kit = drums::Map{drums::Kit(number(t.at("kit"), drums::count))};
        if (t.contains("assign")) {
            const auto& assignments = t.at("assign");
            if (!t.contains("kit") || !assignments.is_array() || assignments.size() > 128)
                throw Error("Invalid drum assignments.");
            for (const auto& entry : assignments) {
                if (!entry.is_array() || entry.size() != 2)
                    throw Error("Invalid drum assignment.");
                auto& key = l.kit.custom[number(entry[0], 128)];
                if (key >= 0)
                    throw Error("Duplicate drum assignment.");
                key = static_cast<std::int8_t>(number(entry[1], 128));
            }
        }
        l.bendRange = t.value("bendRange", 2);
        if (!validBendRange(l.bendRange))
            throw Error("Invalid instrument bend range.");
        l.mixReference = t.value("mixReference", false);
        l.arpSource = t.value("arp", -1);
        l.character = t.value("character", std::string{});
        if (l.arpSource < -1 || l.arpSource >= s.count() || l.arpSource == i || l.character.size() > 1024)
            throw Error("Invalid part settings.");
        l.name = t.at("name");
        l.channel = t.at("channel");
        l.pick = t.at("pick");
        l.mute = t.at("mute");
        l.solo = t.at("solo");
        int voice = t.at("voice");
        const auto& takes = t.at("takes");
        if (l.name.size() > 100 || l.channel < 1 || l.channel > 16 || voice < 0 || voice > 2 || !takes.is_array() ||
            takes.size() > takeLimit || l.pick < 0 || l.pick >= int(takes.size()) + 2)
            throw Error("Invalid track properties.");
        l.voice = static_cast<Voice>(voice);
        l.a = readSource(t.at("a"));
        l.b = readSource(t.at("b"));
        for (auto& item : takes) {
            const int from = item.value("from", legacy);
            const bool landing = item.value("landing", false);
            if (from < standalone || from >= int(l.takes.size()) + 2 || (landing && (from < 0 || from == 1)))
                throw Error("Invalid take reference.");
            Take take{
                readSource(item.at("clip"), true), item.at("name"), item.at("idea"), item.at("cost"), from, landing};
            take.key = item.value("key", "");
            if (take.name.size() > takeNameBytes || take.idea.size() > takeIdeaBytes ||
                take.key.size() > takeKeyBytes || !std::isfinite(take.dollars) || take.dollars < 0)
                throw Error("Invalid take details.");
            l.takes.push_back(std::move(take));
        }
    }
    // A project saved before a part's place in the request was its own sent the parts it played, and still does.
    for (int i = 0; i < s.count(); ++i)
        s.lanes[i].included = j.at("tracks")[i].value("included", s.audible(i));
    s.checkSize();
    return s;
}

Song exampleSong() {
    Song s;
    s.grid = {174, 4, 4};
    s.mode = Mode::bridge;
    s.brief = "Develop the syncopation in C minor. Leave room for the snare and approach F from below.";
    const char* titles[4][4] = {{"Split break", "Half step", "Shuffle", "Turnaround"},
                                {"Undertow", "Counterpulse", "Glide", "Afterglow"},
                                {"Open fifths", "Suspension", "Glass keys", "Wide voicing"},
                                {"Call back", "High line", "Echo", "Downpour"}};
    const char* ideas[] = {"Thin the hats in bar two and answer the kick with two ghost snares.",
                           "Try a high octave pickup, then leave the first downbeat empty.",
                           "Hold the top note through the change to F minor.",
                           "Answer the first phrase a fifth higher with longer rests."};
    for (int lane = 0; lane < 4; ++lane) {
        auto& l = s.lanes[lane];
        for (int v = -2; v < 4; ++v) {
            Clip clip{s.grid, v == -2 ? 2 : v == -1 ? 1 : 4};
            clip.drums = lane == 0;
            for (int bar = 0; bar < clip.bars; ++bar) {
                int root = v == -1 ? 41 : v == -2 ? 36 : std::array{36, 32, 39, 34}[bar];
                auto hit = [&](int step, int pitch, int len, int vel) {
                    clip.notes.push_back({bar * 3840 + step * 240 + (step % 2 ? 17 : 0), pitch, len, vel});
                };
                int k = (v + bar + 4) % 4;
                if (lane == 0) {
                    for (int j = 0; j < 16; ++j) {
                        if (j == 0 || j == 10 || (k == 1 && j == 7) || (k == 3 && j == 13))
                            hit(j, 36, 180, 115);
                        if (j == 4 || (j == 12 && v != 1))
                            hit(j, 38, 210, 120);
                        if (j == 3 + k * 2)
                            hit(j, 38, 88, 48);
                        if (j % 2 == 0 || (j + k) % 5 == 0)
                            hit(j, j == 14 ? 46 : 42, 115, j % 4 == 0 ? 89 : 58);
                    }
                } else if (lane == 1) {
                    hit(0, root, k == 0 ? 610 : 434, 119);
                    hit(3, root + 7, 180, 78);
                    hit(5 + k % 2, root + 12, 362, 99);
                    if (k != 2)
                        hit(8, root + 3, 211, 84);
                    hit(10, root, 486, 108);
                    hit(13 + k % 2, root + (k == 1 ? 10 : 7), 266, 91);
                } else if (lane == 2) {
                    for (int step : {0, 9 + k % 2})
                        for (int gap : {0, root == 36 || root == 41 ? 3 : 4, 7, 14})
                            hit(step, root + 24 + gap + (gap == 0 && k == 2 ? 12 : 0), step ? 1160 : 1560, 76 + gap);
                } else {
                    for (int j = 0; j < 6; ++j) {
                        int gap = std::array{12, 10, 7, 3, 7, 14, 10, 7, 3}[(j + k) % 9];
                        if (gap == 3 && root != 36 && root != 41)
                            gap = 4;
                        hit(j * 2 + (k % 2 ? 2 : 1), root + 24 + gap, j == 5 ? 760 : 306, 105 - j * 7);
                    }
                }
            }
            if (v < 0)
                (v == -2 ? l.a : l.b) = std::make_shared<Clip>(std::move(clip));
            else
                l.add(std::move(clip), titles[lane][v], ideas[lane], 0, 0, true);
        }
        l.pick = 2 + std::array{0, 1, 2, 0}[lane];
    }
    return s;
}
} // namespace afterbar
