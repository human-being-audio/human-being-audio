// SPDX-License-Identifier: AGPL-3.0-or-later
#include "fake_model.h"

#include "lg/compiled.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace lg::ui {

namespace {
constexpr double kRate = 48000.0;
constexpr int kBlock = 256;
} // namespace

struct FakeModel::Impl {
    Engine engine;
    std::deque<Command> commands;
    std::vector<float> left = std::vector<float>(kBlock), right = std::vector<float>(kBlock);
    MidiOutBuffer out;
    std::uint64_t playRevision = 0;
};

FakeModel::FakeModel() : impl_(std::make_unique<Impl>()), doc_(defaultSong()) {
    for (int i = 0; i < kParamCount; ++i)
        host_[static_cast<std::size_t>(i)] = spec(static_cast<ParamId>(i)).def;
    impl_->engine.prepare(kRate, kBlock);
    publish();
    runEngine(kBlock);
}

FakeModel::~FakeModel() = default;

void FakeModel::publish() {
    compileSong(doc_, impl_->engine.songBuffer().write());
    impl_->engine.songBuffer().publish();
    auto& state = impl_->engine.playBuffer().write();
    state.play = doc_.song().play;
    state.revision = ++impl_->playRevision;
    impl_->engine.playBuffer().publish();
    pending_ = false;
}

void FakeModel::edit(const std::function<void(Document&)>& change) {
    change(doc_);
    publish();
}

void FakeModel::editLive(const std::function<void(Document&)>& change) {
    change(doc_);
    pending_ = true; // published at the next frame, as the plugin does
}

void FakeModel::runEngine(int samples) {
    auto& im = *impl_;
    EngineParams params;
    params.landBars = landBars(static_cast<int>(std::lround(host_[static_cast<std::size_t>(ParamId::land)])));
    params.audition = host_[static_cast<std::size_t>(ParamId::audition)] >= 0.5f;
    params.beat = host_[static_cast<std::size_t>(ParamId::beat)] >= 0.5f;
    for (int k = 0; k < kMacroCount; ++k)
        params.macros[static_cast<std::size_t>(k)] = host_[static_cast<std::size_t>(macroParam(k))];
    Transport host;
    host.bpm = doc_.song().bpm;
    host.playing = false; // the preview clock plays
    while (samples > 0) {
        const int n = std::min(samples, kBlock);
        while (!im.commands.empty()) {
            im.engine.command(im.commands.front());
            im.commands.pop_front();
        }
        const auto before = im.engine.telemetry();
        im.engine.process(params, host, im.out, im.left.data(), im.right.data(), n);
        // Where each note-on fell: the block's clock plus its sample offset.
        const auto after = im.engine.telemetry();
        const double beatsPerSample = after.bpm / 60.0 / kRate;
        for (int e = 0; e < im.out.count; ++e) {
            const auto& ev = im.out.events[static_cast<std::size_t>(e)];
            if ((ev.data[0] & 0xf0u) == 0x90u && ev.data[2] > 0)
                sent_.push_back({after.beat + static_cast<double>(ev.sampleOffset) * beatsPerSample, ev.data[1],
                                 ev.data[2], ev.data[0] & 0x0f});
        }
        (void)before;
        samples -= n;
    }
    telemetry_ = im.engine.telemetry();
}

void FakeModel::refreshVisuals() {
    if (pending_)
        publish();
    runEngine(static_cast<int>(kRate / 60.0)); // a frame of audio
}

void FakeModel::launch(int section, bool direct) {
    impl_->commands.push_back(
        {direct ? CommandKind::launchDirect : CommandKind::launch, static_cast<std::int16_t>(section)});
}

void FakeModel::fire(int bridge) { impl_->commands.push_back({CommandKind::fire, static_cast<std::int16_t>(bridge)}); }

void FakeModel::hold(int bridge, bool down) {
    impl_->commands.push_back(down ? Command{CommandKind::hold, static_cast<std::int16_t>(bridge)}
                                   : Command{CommandKind::release, 0});
}

void FakeModel::togglePreview(ItemRef from) {
    if (telemetry_.previewPlaying) {
        impl_->commands.push_back({CommandKind::previewStop, 0});
        return;
    }
    const auto code = static_cast<std::int16_t>(from.isBridge() ? kPreviewBridgeBase + from.index : from.index);
    impl_->commands.push_back({CommandKind::previewPlay, code});
}

void FakeModel::play(bool on) {
    if (on != telemetry_.previewPlaying)
        togglePreview(ItemRef::section(0));
}

void FakeModel::auditionChord(ItemRef item, int span) {
    if (telemetry_.playing)
        return;
    const auto code = static_cast<std::int16_t>(item.isBridge() ? kPreviewBridgeBase + item.index : item.index);
    impl_->commands.push_back({CommandKind::audition, code, static_cast<std::int16_t>(span)});
}

std::vector<hba::kit::PresetInfo> FakeModel::presets() const {
    std::vector<hba::kit::PresetInfo> out;
    for (const auto& [name, json] : bank_) {
        const auto song = parseSong(json);
        out.push_back({song ? song->name : name, song ? song->category : std::string("User")});
    }
    return out;
}

bool FakeModel::presetJson(int index, std::string& json) const {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return false;
    json = bank_[static_cast<std::size_t>(index)].second;
    return true;
}

void FakeModel::loadPreset(int index) {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return;
    const auto song = parseSong(bank_[static_cast<std::size_t>(index)].second);
    if (!song)
        return;
    preset_ = index;
    doc_.load(*song);
    for (int k = 0; k < kMacroCount; ++k)
        host_[static_cast<std::size_t>(macroParam(k))] = song->macros[static_cast<std::size_t>(k)];
    publish();
}

void FakeModel::stepPreset(int delta) {
    const int n = static_cast<int>(bank_.size());
    if (n > 0)
        loadPreset(((preset_ + delta) % n + n) % n);
}

void FakeModel::undo() {
    doc_.undo();
    publish();
}

void FakeModel::redo() {
    doc_.redo();
    publish();
}

void FakeModel::toggleAB() {
    doc_.toggleAB();
    publish();
}

bool FakeModel::loadFile(const std::string& path) {
    std::ifstream in(path);
    if (!in)
        return false;
    std::stringstream ss;
    ss << in.rdbuf();
    const auto song = parseSong(ss.str());
    if (!song)
        return false;
    doc_.load(*song, false);
    for (int k = 0; k < kMacroCount; ++k)
        host_[static_cast<std::size_t>(macroParam(k))] = song->macros[static_cast<std::size_t>(k)];
    publish();
    return true;
}

void FakeModel::loadBank(const std::string& presetPath) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(presetPath).parent_path();
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(dir))
        if (e.path().extension() == ".json")
            files.push_back(e.path());
    std::sort(files.begin(), files.end());
    bank_.clear();
    for (const auto& f : files) {
        std::ifstream in(f);
        std::stringstream ss;
        ss << in.rdbuf();
        if (f == fs::path(presetPath))
            preset_ = static_cast<int>(bank_.size());
        bank_.push_back({f.stem().string(), ss.str()});
    }
}

void FakeModel::setParamLive(ParamId id, float real) {
    if (isHostParam(id)) {
        host_[static_cast<std::size_t>(id)] = real;
        return;
    }
    edit([id, real](Document& d) { d.setParam(id, real, true); });
}

int FakeModel::openGestures() const {
    int n = faults_ + (matrixEditOpen() ? 1 : 0);
    for (int o : open_)
        n += o;
    return n;
}

std::optional<float> FakeModel::scriptValue(const std::string& key) const {
    std::vector<std::string> f;
    for (std::size_t at = 0; at <= key.size();) {
        const auto dot = std::min(key.find('.', at), key.size());
        f.push_back(key.substr(at, dot - at));
        at = dot + 1;
    }
    const auto num = [&f](std::size_t i) -> int {
        if (i >= f.size() || f[i].empty() || f[i].find_first_not_of("0123456789") != std::string::npos)
            return -1;
        return std::atoi(f[i].c_str());
    };
    const Song& s = doc_.song();
    if (key == "sections")
        return static_cast<float>(s.sections.size());
    if (key == "undo")
        return doc_.canUndo() ? 1.0f : 0.0f;
    if (key == "steps") // undo steps recorded: one user action, one step
        return static_cast<float>(doc_.stepsTaken());
    if (key == "playing")
        return telemetry_.playing ? 1.0f : 0.0f;
    if (key == "hold") // a bridge held: its first bar loops, building
        return telemetry_.performance.hold ? 1.0f : 0.0f;
    if (key == "bridgePlaying")
        return telemetry_.playing && telemetry_.performance.item.isBridge() ? 1.0f : 0.0f;
    if (key == "pins")
        return static_cast<float>(s.pins.size());
    if (key == "grooveMask")
        return static_cast<float>(s.grooveMask);
    if (key == "kickMode")
        return static_cast<float>(s.kickMode);
    if (f.size() >= 3 && f[0] == "section") {
        const int i = num(1) - 1;
        if (i < 0 || i >= static_cast<int>(s.sections.size()))
            return std::nullopt;
        const auto& sec = s.sections[static_cast<std::size_t>(i)];
        if (f[2] == "tonic")
            return static_cast<float>(sec.key.tonic);
        if (f[2] == "mode")
            return sec.key.mode == Mode::major ? 0.0f : 1.0f;
        if (f[2] == "bars")
            return static_cast<float>(sec.bars);
        if (f[2] == "chords")
            return static_cast<float>(sec.chords.size());
        if (f[2] == "dna")
            return sec.deriveFromA ? 1.0f : 0.0f;
    }
    if (f.size() >= 4 && f[0] == "chord") {
        const int i = num(1) - 1, c = num(2) - 1;
        if (i < 0 || i >= static_cast<int>(s.sections.size()))
            return std::nullopt;
        const auto& chords = s.sections[static_cast<std::size_t>(i)].chords;
        if (c < 0 || c >= static_cast<int>(chords.size()))
            return std::nullopt;
        const auto& ch = chords[static_cast<std::size_t>(c)];
        if (f[3] == "root")
            return static_cast<float>(ch.root);
        if (f[3] == "quality")
            return static_cast<float>(ch.quality);
        if (f[3] == "style")
            return static_cast<float>(ch.style);
        if (f[3] == "inversion")
            return static_cast<float>(ch.inversion);
        if (f[3] == "beats")
            return ch.beats;
        if (f[3] == "locked")
            return ch.locked ? 1.0f : 0.0f;
        if (f[3] == "level")
            return static_cast<float>(levelOf(ch));
    }
    if (f.size() >= 3 && f[0] == "bridge") {
        const int b = num(1) - 1;
        if (b < 0 || b >= static_cast<int>(s.bridges.size()))
            return std::nullopt;
        const auto& br = s.bridges[static_cast<std::size_t>(b)];
        if (f[2] == "bars")
            return static_cast<float>(br.bars);
        if (f[2] == "route")
            return static_cast<float>(br.route);
        if (f[2] == "breath")
            return effectiveDropBreath(s, b) ? 1.0f : 0.0f;
        if (f[2] == "choreo" && f.size() >= 5) {
            const int r = num(3) - 1, q = num(4) - 1;
            if (r < 0 || r >= kRoleCount || q < 0 || q >= 4)
                return std::nullopt;
            return static_cast<float>(
                effectiveBridgeChoreo(s, b)[static_cast<std::size_t>(r)][static_cast<std::size_t>(q)]);
        }
    }
    if (f.size() >= 3 && f[0] == "groove") {
        const int i = num(1) - 1, step = num(2);
        if (i < 0 || i >= static_cast<int>(s.sections.size()) || step < 0)
            return std::nullopt;
        const auto& cells = s.sections[static_cast<std::size_t>(i)].stutter;
        const auto it = cells.find(step);
        return static_cast<float>(it == cells.end() ? Stutter::none : it->second);
    }
    if (f.size() >= 3 && f[0] == "part") {
        const int r = num(1) - 1;
        if (r < 0 || r >= kRoleCount)
            return std::nullopt;
        const auto& part = s.parts[static_cast<std::size_t>(r)];
        if (f[2] == "mute")
            return part.mute ? 1.0f : 0.0f;
        if (f[2] == "solo")
            return part.solo ? 1.0f : 0.0f;
        if (f[2] == "locked")
            return part.locked ? 1.0f : 0.0f;
        if (f[2] == "seed")
            return static_cast<float>(part.seedR % 100000u);
    }
    return std::nullopt;
}

} // namespace lg::ui
