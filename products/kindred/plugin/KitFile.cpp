// SPDX-License-Identifier: AGPL-3.0-or-later
#include "KitFile.h"
#include <hba/core/preset_codec.h>
#include <hba/core/smf.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>
#include <utility>

namespace kd::kit {
namespace {
using hba::core::Json;
constexpr std::string_view kFormat = "kindred.kit";
constexpr int kVersion = 1;
constexpr std::array<std::string_view, 3> modes{"shot", "gate", "loop"};
constexpr std::array<std::string_view, 4> chains{"A", "B", "AB", "AAAB"};
constexpr std::array<std::string_view, 2> variations{"A", "B"};
constexpr std::array<std::pair<const char*, float Pad::*>, 8> fields{{{"level", &Pad::level},
                                                                      {"pan", &Pad::pan},
                                                                      {"tune", &Pad::tune},
                                                                      {"attack", &Pad::attack},
                                                                      {"hold", &Pad::hold},
                                                                      {"decay", &Pad::decay},
                                                                      {"sustain", &Pad::sustain},
                                                                      {"release", &Pad::release}}};

double clean(float v) { return hba::core::cleanFloat(v); }
bool hex(const juce::String& text) { return text.length() == 64 && text.containsOnly("0123456789abcdef"); }
const Json* find(const Json& o, const char* key) {
    const auto it = o.find(key);
    return it == o.end() ? nullptr : &*it;
}
bool real(const Json& o, const char* key, double& out) {
    const auto* v = find(o, key);
    if (!v || !v->is_number())
        return false;
    out = v->get<double>();
    return std::isfinite(out);
}
bool real(const Json& o, const char* key, float& out) {
    double v{};
    if (!real(o, key, v) || std::abs(v) > 1.e6)
        return false;
    out = static_cast<float>(v);
    return true;
}
bool flag(const Json& o, const char* key, bool& out) {
    const auto* v = find(o, key);
    if (!v || !v->is_boolean())
        return false;
    out = v->get<bool>();
    return true;
}
template <typename T> bool whole(const Json& v, T& out, long long limit) {
    if (!v.is_number_integer())
        return false;
    const auto n = v.get<long long>();
    if (n < 0 || n > limit)
        return false;
    out = static_cast<T>(n);
    return true;
}
template <typename T> bool whole(const Json& o, const char* key, T& out, long long limit) {
    const auto* v = find(o, key);
    return v && whole(*v, out, limit);
}
template <std::size_t N> bool choice(const Json& o, const char* key, const std::array<std::string_view, N>& names,
                                     std::size_t& out) {
    const auto* v = find(o, key);
    if (!v || !v->is_string())
        return false;
    const auto text = v->get<std::string>();
    const auto it = std::find(names.begin(), names.end(), text);
    out = static_cast<std::size_t>(it - names.begin());
    return it != names.end();
}
juce::String text(const Json& o, const char* key) {
    const auto* v = find(o, key);
    return v && v->is_string() ? juce::String::fromUTF8(v->get<std::string>().c_str()) : juce::String();
}

Json writePad(const KitState& k, std::size_t i, const juce::String& name) {
    const auto& p = k.mix.pads[i];
    Json pad = Json::object();
    pad["sha256"] = k.hashes[i].toStdString();
    if (k.references[i].isNotEmpty())
        pad["reference"] = k.references[i].toStdString();
    if (name.isNotEmpty())
        pad["sound"] = name.toStdString();
    pad["locked"] = k.locked[i];
    pad["family"] = p.family;
    pad["choke"] = p.choke;
    pad["mute"] = p.mute;
    pad["solo"] = p.solo;
    pad["reverse"] = p.reverse;
    pad["mode"] = modes[static_cast<std::size_t>(p.mode)];
    pad["group"] = p.bus;
    pad["independent"] = p.independent;
    pad["duration"] = clean(p.duration);
    pad["region"] = {{"start", p.region.start},
                     {"end", p.region.end},
                     {"loopIn", p.region.loopIn},
                     {"loopOut", p.region.loopOut},
                     {"smooth", clean(p.region.smoothMs)}};
    pad["custom"] = p.custom;
    pad["sustainPoint"] = p.shape.sustain;
    Json segments = Json::array();
    for (std::size_t j = 0; j < p.shape.count; ++j) {
        const auto& s = p.shape.points[j];
        segments.push_back({clean(s.ms), clean(s.level), clean(s.bend)});
    }
    pad["segments"] = std::move(segments);
    for (const auto& [key, member] : fields)
        pad[key] = clean(p.*member);
    return pad;
}
bool readPad(const Json& pad, KitState& k, std::size_t i, juce::String& name) {
    if (!pad.is_object())
        return false;
    auto& hash = k.hashes[i];
    auto& ref = k.references[i];
    hash = text(pad, "sha256");
    ref = text(pad, "reference");
    name = text(pad, "sound");
    if ((hash.isNotEmpty() && !hex(hash)) || (ref.isNotEmpty() && (hash.isEmpty() || !hex(ref))))
        return false;
    auto& p = k.mix.pads[i];
    std::size_t mode{};
    const auto* region = find(pad, "region");
    const auto* segments = find(pad, "segments");
    if (!flag(pad, "locked", k.locked[i]) || !whole(pad, "family", p.family, static_cast<long long>(kFamilies - 1)) ||
        !whole(pad, "choke", p.choke, static_cast<long long>(kChokeGroups)) || !flag(pad, "mute", p.mute) || !flag(pad, "solo", p.solo) ||
        !flag(pad, "reverse", p.reverse) || !choice(pad, "mode", modes, mode) || !whole(pad, "group", p.bus, 1) ||
        !flag(pad, "independent", p.independent) || !real(pad, "duration", p.duration) || !region ||
        !region->is_object() || !real(*region, "start", p.region.start) || !real(*region, "end", p.region.end) ||
        !real(*region, "loopIn", p.region.loopIn) || !real(*region, "loopOut", p.region.loopOut) ||
        !real(*region, "smooth", p.region.smoothMs) || !flag(pad, "custom", p.custom) ||
        !whole(pad, "sustainPoint", p.shape.sustain, static_cast<long long>(AmpShape::capacity)) || !segments || !segments->is_array() ||
        segments->size() > AmpShape::capacity)
        return false;
    p.mode = static_cast<Mode>(mode);
    auto& shape = p.shape;
    shape.count = segments->size();
    for (std::size_t j = 0; j < shape.count; ++j) {
        const auto& s = (*segments)[j];
        if (!s.is_array() || s.size() != 3 || !s[0].is_number() || !s[1].is_number() || !s[2].is_number())
            return false;
        shape.points[j] = {s[0].get<float>(), s[1].get<float>(), s[2].get<float>()};
    }
    if ((shape.count || shape.sustain || p.custom) && !shape.valid())
        return false;
    for (const auto& [key, member] : fields)
        if (!real(pad, key, p.*member))
            return false;
    return true;
}
} // namespace

std::string write(const KitState& k, bool session, const Names& names) {
    const auto& m = k.mix;
    Json root = Json::object();
    root["format"] = kFormat;
    root["version"] = kVersion;
    root["name"] = k.name.toStdString();
    if (session)
        root["open"] = k.open;
    root["matchHits"] = m.matchHits;
    root["groups"] = {clean(m.bus[0]), clean(m.bus[1])};
    root["tempo"] = clean(m.tempo);
    root["swing"] = clean(m.swing);
    root["followHost"] = m.followHost;
    root["chain"] = chains[static_cast<std::size_t>(m.chain)];
    Json patterns = Json::object();
    for (std::size_t v = 0; v < m.patterns.size(); ++v) {
        Json rows = Json::array();
        for (const auto& row : m.patterns[v].steps)
            rows.push_back(row);
        patterns[std::string(variations[v])] = std::move(rows);
    }
    root["patterns"] = std::move(patterns);
    Json pads = Json::array();
    for (std::size_t i = 0; i < kPads; ++i)
        pads.push_back(writePad(k, i, names[i]));
    root["pads"] = std::move(pads);
    return session ? root.dump() : root.dump(2);
}

bool read(std::string_view source, KitState& kit, Names* names) {
    const auto root = Json::parse(source, nullptr, false);
    if (!root.is_object() || text(root, "format") != juce::String(kFormat.data()))
        return false;
    int version{};
    if (!whole(root, "version", version, 1000) || version != kVersion)
        return false;
    KitState k;
    k.open = kit.open;
    if (find(root, "open") && !flag(root, "open", k.open))
        return false;
    k.name = text(root, "name");
    auto& m = k.mix;
    std::size_t chain{};
    const auto* groups = find(root, "groups");
    const auto* patterns = find(root, "patterns");
    const auto* pads = find(root, "pads");
    if (k.name.length() > 256 || !flag(root, "matchHits", m.matchHits) || !groups || !groups->is_array() ||
        groups->size() != 2 || !(*groups)[0].is_number() || !(*groups)[1].is_number() ||
        !real(root, "tempo", m.tempo) || !real(root, "swing", m.swing) || !flag(root, "followHost", m.followHost) ||
        !choice(root, "chain", chains, chain) || !patterns || !patterns->is_object() || !pads || !pads->is_array() ||
        pads->size() != kPads)
        return false;
    m.bus = {(*groups)[0].get<float>(), (*groups)[1].get<float>()};
    m.chain = static_cast<Chain>(chain);
    for (std::size_t v = 0; v < m.patterns.size(); ++v) {
        const auto* rows = find(*patterns, variations[v].data());
        if (!rows || !rows->is_array() || rows->size() != kPads)
            return false;
        for (std::size_t pad = 0; pad < kPads; ++pad) {
            const auto& row = (*rows)[pad];
            if (!row.is_array() || row.size() != kSteps)
                return false;
            for (std::size_t t = 0; t < kSteps; ++t)
                if (!whole(row[t], m.patterns[v].steps[pad][t], 127))
                    return false;
        }
    }
    Names found;
    for (std::size_t i = 0; i < kPads; ++i)
        if (!readPad((*pads)[i], k, i, found[i]))
            return false;
    if (!validMix(m))
        return false;
    kit = std::move(k);
    if (names)
        *names = std::move(found);
    return true;
}

juce::String padRole(std::size_t pad, const Mix& mix, bool filled) {
    if (pad < kFlex || (pad < kPads && filled))
        return kRoles[pad < kFlex ? pad : mix.pads[pad].family].data();
    return "Flex " + juce::String(static_cast<int>(pad - kFlex + 1));
}
juce::String padFileName(std::size_t pad, const Mix& mix, const juce::String& sound) {
    const auto number = juce::String(static_cast<int>(pad + 1)).paddedLeft('0', 2);
    return juce::File::createLegalFileName(number + " " + padRole(pad, mix, true) + " - " + sound);
}

std::vector<std::uint8_t> beatMidi(const Mix& mix, double bpm) {
    constexpr std::uint32_t ppq = 960, bar = 4 * ppq;
    std::array<std::uint32_t, kSteps + 1> at{};
    double beats = 0;
    for (std::size_t t = 0; t < kSteps; ++t) {
        at[t] = static_cast<std::uint32_t>(std::lround(beats * ppq));
        beats += stepBeats(t, mix.swing);
    }
    at[kSteps] = bar;
    const auto bars = chainBars(mix.chain);
    std::vector<hba::core::SmfEvent> events;
    for (std::size_t b = 0; b < bars; ++b) {
        const auto& steps = mix.patterns[variationAt(mix.chain, b)].steps;
        const auto base = static_cast<std::uint32_t>(b) * bar;
        for (std::size_t t = 0; t < kSteps; ++t)
            for (std::size_t pad = 0; pad < kPads; ++pad)
                if (const auto velocity = steps[pad][t]) {
                    const auto note = static_cast<std::uint8_t>(notes[pad]);
                    // An off sorts before an on at the same tick, so a repeated note sounds again.
                    events.push_back(hba::core::SmfEvent::msg(base + at[t], 1, 0x99, note, velocity));
                    events.push_back(hba::core::SmfEvent::msg(base + at[t + 1], 0, 0x89, note, 0));
                }
    }
    return hba::core::encodeSmfType0(std::move(events), ppq, bpm, static_cast<std::uint32_t>(bars) * bar);
}
std::size_t beatNotes(const Mix& mix) {
    std::size_t count = 0;
    for (std::size_t b = 0; b < chainBars(mix.chain); ++b)
        for (const auto& row : mix.patterns[variationAt(mix.chain, b)].steps)
            count += static_cast<std::size_t>(std::ranges::count_if(row, [](auto v) { return v > 0; }));
    return count;
}

std::vector<float> renderBeat(const KitAudio& audio, const SoundKeys& keys, const Mix& mix, double bpm,
                              double rate) {
    std::vector<float> out;
    const auto pass = chainFrames(mix.chain, bpm, rate);
    if (!pass)
        return out;
    Sampler sampler;
    sampler.prepare(rate);
    if (!sampler.adopt(audio, keys))
        return out;
    auto played = mix;
    played.followHost = true;
    sampler.controls(played, keys);
    sampler.beat(true);
    std::vector<float> l(2 * pass), r(2 * pass);
    for (std::size_t at = 0; at < l.size();) {
        const auto n = std::min<std::size_t>(512, l.size() - at);
        sampler.begin(EditPlayback::standalone, bpm);
        sampler.addTo(l.data() + at, r.data() + at, static_cast<int>(n), 1);
        at += n;
    }
    out.resize(2 * pass);
    for (std::size_t n = 0; n < pass; ++n) {
        out[2 * n] = l[pass + n];
        out[2 * n + 1] = r[pass + n];
    }
    return out;
}

bool writeWav24(const juce::File& file, std::span<const float> interleaved, double rate) {
    const auto frames = interleaved.size() / 2;
    if (!frames || frames > static_cast<std::size_t>(std::numeric_limits<int>::max()) || !(rate > 0))
        return false;
    const auto part = file.getSiblingFile("." + file.getFileName() + ".part");
    {
        (void)part.deleteFile();
        auto file_ = std::make_unique<juce::FileOutputStream>(part);
        if (!file_->openedOk())
            return false;
        std::unique_ptr<juce::OutputStream> stream = std::move(file_);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor(
            stream, juce::AudioFormatWriterOptions{}.withSampleRate(rate).withNumChannels(2).withBitsPerSample(24));
        if (!writer)
            return false;
        juce::AudioBuffer<float> buffer(2, static_cast<int>(frames));
        for (std::size_t n = 0; n < frames; ++n) {
            buffer.setSample(0, static_cast<int>(n), interleaved[2 * n]);
            buffer.setSample(1, static_cast<int>(n), interleaved[2 * n + 1]);
        }
        if (!writer->writeFromAudioSampleBuffer(buffer, 0, static_cast<int>(frames)) || !writer->flush()) {
            writer.reset();
            (void)part.deleteFile();
            return false;
        }
    }
    if (part.moveFileTo(file))
        return true;
    (void)part.deleteFile();
    return false;
}
} // namespace kd::kit
