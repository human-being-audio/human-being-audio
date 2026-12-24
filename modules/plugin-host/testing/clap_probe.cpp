// SPDX-License-Identifier: GPL-3.0-or-later
// A CLAP host as small as a test needs: it loads one plug-in, plays it on an audio thread of its own and checks what
// the host reads back. clap-juce-extensions wraps every studio plug-in, so what it gets wrong every CLAP gets wrong;
// the studio's patches to it (cmake/patches/juce) are held to account here.
//
//   hba_clap_probe <binary> <plug-in path> [--quality name] [--tail-state file] [--finite A=value] [--infinite
//   A=value,B=value]...
//
// Each --infinite changes one or more parameters from a known finite state, then returns to it. The finite state
// is the parameter defaults unless --finite changes them (a phrase generator can start in Auto Bar). A plug-in
// with a Quality saves the session at its lowest and highest, then loads the two in turn while the audio thread
// plays: a product that rebuilds its engine for a new Quality does so on the loading thread, which must wait for the
// block, as JUCE's callback lock makes it wait under VST3 and AU.

#include "plugin_library.h"

#include <clap/clap.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

constexpr double kRate = 48000.0;
constexpr std::uint32_t kBlock = 64;

std::atomic<std::thread::id> mainThread;
std::atomic<std::thread::id> audioThread;

const clap_host_thread_check threadCheck{
    [](const clap_host_t*) { return std::this_thread::get_id() == mainThread.load(); },
    [](const clap_host_t*) { return std::this_thread::get_id() == audioThread.load(); }};
const clap_host_latency latencyHost{[](const clap_host_t*) {}};
const clap_host_tail tailHost{[](const clap_host_t*) {}};
const clap_host_state stateHost{[](const clap_host_t*) {}};
std::atomic<unsigned> valueRescans{0};
const clap_host_params paramsHost{[](const clap_host_t*, clap_param_rescan_flags flags) {
                                      if (flags & CLAP_PARAM_RESCAN_VALUES)
                                          ++valueRescans;
                                  },
                                  [](const clap_host_t*, clap_id, clap_param_clear_flags) {},
                                  [](const clap_host_t*) {}};

const void* hostExtension(const clap_host_t*, const char* id) {
    if (std::strcmp(id, CLAP_EXT_THREAD_CHECK) == 0)
        return &threadCheck;
    if (std::strcmp(id, CLAP_EXT_LATENCY) == 0)
        return &latencyHost;
    if (std::strcmp(id, CLAP_EXT_TAIL) == 0)
        return &tailHost;
    if (std::strcmp(id, CLAP_EXT_STATE) == 0)
        return &stateHost;
    if (std::strcmp(id, CLAP_EXT_PARAMS) == 0)
        return &paramsHost;
    return nullptr;
}

const clap_host_t host{CLAP_VERSION,
                       nullptr,
                       "Human Being Audio CLAP probe",
                       "Human Being Audio",
                       "https://humanbeingaudio.com",
                       "1",
                       hostExtension,
                       [](const clap_host_t*) {},
                       [](const clap_host_t*) {},
                       [](const clap_host_t*) {}};

int failures = 0;

void fail(const std::string& what) {
    std::fprintf(stderr, "FAILED: %s\n", what.c_str());
    ++failures;
}

struct ParamEvents {
    std::vector<clap_event_param_value> values;
    clap_input_events list{this,
                           [](const clap_input_events* l) {
                               return static_cast<std::uint32_t>(
                                   static_cast<const ParamEvents*>(l->ctx)->values.size());
                           },
                           [](const clap_input_events* l, std::uint32_t i) {
                               return &static_cast<const ParamEvents*>(l->ctx)->values[i].header;
                           }};
};

const clap_output_events noOutput{nullptr, [](const clap_output_events*, const clap_event_header_t*) { return true; }};

struct Saved {
    std::vector<std::uint8_t> bytes;
    clap_ostream stream{this, [](const clap_ostream* s, const void* data, std::uint64_t size) -> std::int64_t {
                            auto& bytes = static_cast<Saved*>(s->ctx)->bytes;
                            size = std::min<std::uint64_t>(size, 509);
                            const auto* at = static_cast<const std::uint8_t*>(data);
                            bytes.insert(bytes.end(), at, at + size);
                            return static_cast<std::int64_t>(size);
                        }};
};

struct Reading {
    const std::vector<std::uint8_t>& bytes;
    std::size_t at = 0;
    clap_istream stream{this, [](const clap_istream* s, void* data, std::uint64_t size) -> std::int64_t {
                            auto& r = *static_cast<Reading*>(s->ctx);
                            if (r.at == r.bytes.size())
                                return 0;
                            const auto n =
                                static_cast<std::size_t>(std::min<std::uint64_t>({size, 251, r.bytes.size() - r.at}));
                            std::memcpy(data, r.bytes.data() + r.at, n);
                            r.at += n;
                            return static_cast<std::int64_t>(n);
                        }};
};

struct Port {
    std::vector<std::vector<float>> channels;
    std::vector<float*> pointers;
    clap_audio_buffer buffer{};
    explicit Port(std::uint32_t count) : channels(count, std::vector<float>(kBlock)) {
        for (auto& channel : channels)
            pointers.push_back(channel.data());
        buffer.data32 = pointers.data();
        buffer.channel_count = count;
    }
};

class Player {
  public:
    explicit Player(const clap_plugin* plugin) : plugin_(plugin) {
        const auto ext = [&](const char* id) { return plugin->get_extension(plugin, id); };
        params = static_cast<const clap_plugin_params*>(ext(CLAP_EXT_PARAMS));
        state = static_cast<const clap_plugin_state*>(ext(CLAP_EXT_STATE));
        tail = static_cast<const clap_plugin_tail*>(ext(CLAP_EXT_TAIL));
        latency = static_cast<const clap_plugin_latency*>(ext(CLAP_EXT_LATENCY));
        if (const auto* ports = static_cast<const clap_plugin_audio_ports*>(ext(CLAP_EXT_AUDIO_PORTS))) {
            for (const bool input : {true, false}) {
                for (std::uint32_t i = 0; i < ports->count(plugin, input); ++i) {
                    clap_audio_port_info info{};
                    if (ports->get(plugin, i, input, &info))
                        (input ? inputs_ : outputs_).emplace_back(info.channel_count);
                }
            }
        }
        for (auto& port : inputs_)
            inBuffers_.push_back(port.buffer);
        for (auto& port : outputs_)
            outBuffers_.push_back(port.buffer);
    }

    // The parameter named `name`, or nothing.
    std::optional<clap_param_info> find(std::string_view name) const {
        if (params == nullptr)
            return std::nullopt;
        for (std::uint32_t i = 0; i < params->count(plugin_); ++i) {
            clap_param_info info{};
            if (params->get_info(plugin_, i, &info) && name == info.name)
                return info;
        }
        return std::nullopt;
    }

    // One block on the calling thread, which becomes the audio thread; `values` are played at its start, with the
    // host's transport at 120 BPM, playing or stopped.
    bool block(const std::vector<clap_event_param_value>& values = {}, bool playing = true) {
        audioThread = std::this_thread::get_id();
        if (!processing_) {
            processing_ = plugin_->start_processing(plugin_);
            if (!processing_)
                return false;
        }
        for (std::size_t p = 0; p < inputs_.size(); ++p)
            for (auto& channel : inputs_[p].channels)
                for (auto& x : channel)
                    x = p == 0 ? noise_(random_) : 0.0f;
        events_.values = values;
        clap_event_transport transport{};
        transport.header = {sizeof(transport), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0};
        transport.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE |
                          CLAP_TRANSPORT_HAS_SECONDS_TIMELINE | CLAP_TRANSPORT_HAS_TIME_SIGNATURE |
                          (playing ? CLAP_TRANSPORT_IS_PLAYING : 0u);
        const double seconds = static_cast<double>(steady_) / kRate;
        const double beats = seconds * 2.0; // 120 BPM
        transport.song_pos_beats = static_cast<clap_beattime>(std::llround(beats * CLAP_BEATTIME_FACTOR));
        transport.song_pos_seconds = static_cast<clap_sectime>(std::llround(seconds * CLAP_SECTIME_FACTOR));
        transport.tempo = 120.0;
        transport.bar_number = static_cast<std::int32_t>(beats / 4.0);
        transport.bar_start = static_cast<clap_beattime>(transport.bar_number) * 4 * CLAP_BEATTIME_FACTOR;
        transport.tsig_num = 4;
        transport.tsig_denom = 4;
        const clap_process process{static_cast<std::int64_t>(steady_),
                                   kBlock,
                                   &transport,
                                   inBuffers_.data(),
                                   outBuffers_.data(),
                                   static_cast<std::uint32_t>(inBuffers_.size()),
                                   static_cast<std::uint32_t>(outBuffers_.size()),
                                   &events_.list,
                                   &noOutput};
        steady_ += kBlock;
        if (plugin_->process(plugin_, &process) == CLAP_PROCESS_ERROR)
            return false;
        for (const auto& port : outputs_)
            for (const auto& channel : port.channels)
                for (const float x : channel)
                    if (!std::isfinite(x))
                        return false;
        return true;
    }

    void stop() {
        if (processing_) {
            audioThread = std::this_thread::get_id();
            plugin_->stop_processing(plugin_);
            processing_ = false;
        }
    }

    std::optional<std::vector<std::uint8_t>> save() const {
        Saved saved;
        if (state == nullptr || !state->save(plugin_, &saved.stream))
            return std::nullopt;
        return saved.bytes;
    }

    bool load(const std::vector<std::uint8_t>& bytes) const {
        Reading reading{bytes};
        return state != nullptr && state->load(plugin_, &reading.stream);
    }

    bool fromLabel(clap_id id, const std::string& label, double& number) const {
        char back[CLAP_NAME_SIZE]{};
        return params->text_to_value(plugin_, id, label.c_str(), &number) &&
               params->value_to_text(plugin_, id, number, back, sizeof(back)) && back == label;
    }

    bool matches(clap_id id, double expected) const {
        double value = 0;
        return params->get_value(plugin_, id, &value) && std::abs(value - expected) < 1.0e-5;
    }

    std::uint32_t tailSamples() const { return tail != nullptr ? tail->get(plugin_) : 0; }
    std::uint32_t latencySamples() const { return latency != nullptr ? latency->get(plugin_) : 0; }

    const clap_plugin_params* params = nullptr;
    const clap_plugin_state* state = nullptr;
    const clap_plugin_tail* tail = nullptr;
    const clap_plugin_latency* latency = nullptr;

  private:
    const clap_plugin* plugin_;
    std::vector<Port> inputs_, outputs_;
    std::vector<clap_audio_buffer> inBuffers_, outBuffers_;
    ParamEvents events_;
    std::uint64_t steady_ = 0;
    bool processing_ = false;
    std::minstd_rand random_{1};
    std::uniform_real_distribution<float> noise_{-0.5f, 0.5f};
};

clap_event_param_value valueEvent(const clap_param_info& info, double value) {
    clap_event_param_value e{};
    e.header = {sizeof(e), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0};
    e.param_id = info.id;
    e.cookie = info.cookie;
    e.note_id = -1;
    e.port_index = -1;
    e.channel = -1;
    e.key = -1;
    e.value = value;
    return e;
}

// Runs `work` on a thread of its own, the audio thread while it runs, and waits for it.
template <typename Work> bool onAudioThread(Work&& work) {
    bool ok = false;
    std::thread thread([&] { ok = work(); });
    thread.join();
    return ok;
}

// Values are CLAP numbers or choice labels. Check the label coming back, since JUCE can silently
// substitute a default for a misspelled choice.
using Settings = std::map<clap_id, clap_event_param_value>;

bool applySettings(const Player& player, std::string_view text, Settings& values, Settings& defaults) {
    while (!text.empty()) {
        const auto comma = text.find(',');
        const auto pair = text.substr(0, comma);
        const auto eq = pair.find('=');
        if (eq == std::string_view::npos || eq == 0 || eq + 1 == pair.size())
            return false;
        const auto info = player.find(pair.substr(0, eq));
        if (!info)
            return false;
        const std::string value(pair.substr(eq + 1));
        char* end = nullptr;
        double number = std::strtod(value.c_str(), &end);
        if (*end && !player.fromLabel(info->id, value, number))
            return false;
        if (!std::isfinite(number) || number < info->min_value || number > info->max_value)
            return false;
        defaults.emplace(info->id, valueEvent(*info, info->default_value));
        values[info->id] = valueEvent(*info, number);
        if (comma == std::string_view::npos)
            return true;
        text.remove_prefix(comma + 1);
    }
    return false;
}

void checkTail(Player& player, const Settings& settings, const std::string& name, bool infinite) {
    std::vector<clap_event_param_value> events;
    for (const auto& [id, event] : settings)
        events.push_back(event);
    if (!onAudioThread([&] { return player.block(events); })) {
        fail("the block that set " + name + " did not play");
        return;
    }
    for (const auto& event : events)
        if (!player.matches(event.param_id, event.value))
            fail("parameters did not read back after setting " + name);
    const auto samples = player.tailSamples();
    std::printf("%s: tail %u samples\n", name.c_str(), samples);
    constexpr auto endless = static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max());
    if (!player.tail || (infinite ? samples != endless : samples >= endless))
        fail(name + (infinite ? " must report an infinite CLAP tail (INT32_MAX)" : " must report a finite CLAP tail"));
}

void checkTails(Player& player, const std::string& finite, const std::vector<std::string>& infinite) {
    Settings base, defaults;
    if (!finite.empty() && !applySettings(player, finite, base, defaults)) {
        fail("invalid finite settings: " + finite);
        return;
    }
    for (const auto& setting : infinite) {
        auto held = base;
        if (!applySettings(player, setting, held, defaults)) {
            fail("invalid infinite settings: " + setting);
            continue;
        }
        base.insert(defaults.begin(), defaults.end());
        const auto label = finite.empty() ? "defaults" : finite;
        checkTail(player, base, label, false);
        checkTail(player, held, setting, true);
        std::printf("[hba-probe] clapInfinite %s\n", setting.c_str());
        checkTail(player, base, label, false);
    }
    if (!finite.empty())
        checkTail(player, defaults, "defaults", true);
}

void checkQuality(Player& player, const std::string& name) {
    const auto info = player.find(name);
    if (!info || !(info->min_value < info->max_value)) {
        fail("expected a variable CLAP parameter named " + name);
        return;
    }
    // With the host stopped, as a plug-in may wait for that to replace what it plays.
    std::vector<std::vector<std::uint8_t>> states;
    std::vector<std::uint32_t> latencies;
    for (const double value : {info->min_value, info->max_value}) {
        if (!onAudioThread([&] { return player.block({valueEvent(*info, value)}, false); }))
            fail("the block that set " + name + " did not play");
        if (!player.matches(info->id, value)) {
            fail(name + " did not reach its endpoint");
            return;
        }
        auto saved = player.save();
        if (!saved) {
            fail("the plug-in did not save its state");
            return;
        }
        states.push_back(std::move(*saved));
    }
    // A change on the audio thread can defer the latency update. Load the opposite endpoint on
    // the main thread to establish each reference latency before testing concurrent recall.
    for (const double value : {info->min_value, info->max_value}) {
        if (!player.load(states[latencies.size()]) || !player.matches(info->id, value)) {
            fail("the plug-in did not load the state it saved");
            return;
        }
        latencies.push_back(player.latencySamples());
    }

    std::atomic<bool> playing{true};
    std::atomic<bool> played{true};
    std::atomic<std::uint64_t> blocks{0};
    std::thread audio([&] {
        while (playing.load()) {
            if (!player.block({}, false)) {
                played = false;
                return;
            }
            ++blocks;
            // Back to back, so a load nearly always finds a block playing.
            std::this_thread::yield();
        }
    });
    constexpr int kLoads = 200;
    // Make progress in the player a precondition for the first load and between successive loads.
    // A fast (or no-op) loader finishing all its calls before the player starts is not a stress test.
    const auto awaitBlock = [&] {
        const auto before = blocks.load();
        while (played.load() && blocks.load() == before)
            std::this_thread::yield();
    };
    int restored = 0;
    awaitBlock();
    for (int i = 0; i < kLoads && played.load(); ++i) {
        const auto which = static_cast<std::size_t>(i % 2);
        const double expected = which == 0 ? info->min_value : info->max_value;
        if (!player.load(states[which]) || !player.matches(info->id, expected)) {
            fail(name + " did not restore " + std::to_string(expected) + " on load " + std::to_string(i + 1));
            break;
        }
        if (player.latencySamples() != latencies[which]) {
            fail(name + " did not restore the reported latency on load " + std::to_string(i + 1));
            break;
        }
        ++restored;
        awaitBlock();
    }
    playing = false;
    audio.join();
    std::printf("%s: latency %u and %u samples; %d state loads while %llu blocks played\n", name.c_str(), latencies[0],
                latencies[1], restored, static_cast<unsigned long long>(blocks.load()));
    if (!played.load())
        fail("a block played while states were loading failed or played a value that is not a number");
    if (restored == kLoads)
        std::puts("[hba-probe] clapQuality");
}

void checkSessions(const clap_plugin* plugin) {
    Player player(plugin);
    const auto saved = player.save();
    if (!saved || saved->empty()) {
        fail("cannot save a session in short writes");
        return;
    }

    valueRescans = 0;
    const auto reject = [&](const std::vector<std::uint8_t>& bytes) {
        if (player.load(bytes) || valueRescans != 0 || player.save() != saved)
            fail("invalid session accepted, rescanned or changed state");
    };
    reject({});
    reject({0xff, 0x01, 0x02, 0x03, 0x04});
    reject(std::vector<std::uint8_t>(saved->begin(), saved->begin() + static_cast<std::ptrdiff_t>(saved->size() / 2)));
    for (std::int64_t result : {-1, 0, 1}) {
        struct Response {
            std::int64_t result;
            int calls = 0;
        } response{result};
        const clap_ostream out{&response,
                               [](const clap_ostream* stream, const void*, std::uint64_t size) -> std::int64_t {
                                   auto& r = *static_cast<Response*>(stream->ctx);
                                   if (++r.calls > 1)
                                       return -1;
                                   return r.result > 0 ? static_cast<std::int64_t>(size) + 1 : r.result;
                               }};
        if (player.state->save(plugin, &out) || response.calls != 1)
            fail("invalid write count did not stop the save immediately");
        const clap_istream in{&response, [](const clap_istream* stream, void*, std::uint64_t size) -> std::int64_t {
                                  const auto r = static_cast<Response*>(stream->ctx)->result;
                                  return r > 0 ? static_cast<std::int64_t>(size) + 1 : r;
                              }};
        if (player.state->load(plugin, &in) || valueRescans != 0)
            fail("invalid read count accepted or rescanned");
    }
    if (!player.load(*saved) || valueRescans == 0)
        fail("valid session read in short blocks did not restore and rescan");
}

} // namespace

int main(int argc, char** argv) {
    mainThread = std::this_thread::get_id();
    if (argc < 3 || (argc - 3) % 2 != 0) {
        std::fprintf(stderr,
                     "usage: %s <binary> <plug-in path> [--quality name] [--tail-state file] [--finite A=value] "
                     "[--infinite A=value,B=value]...\n",
                     argv[0]);
        return 2;
    }
    std::string quality, finite, tailState;
    std::vector<std::string> infinite;
    for (int i = 3; i < argc; i += 2) {
        const std::string_view flag = argv[i];
        if (flag == "--quality")
            quality = argv[i + 1];
        else if (flag == "--tail-state")
            tailState = argv[i + 1];
        else if (flag == "--finite")
            finite = argv[i + 1];
        else if (flag == "--infinite")
            infinite.emplace_back(argv[i + 1]);
        else
            return 2;
    }

    hba::test::Library library(argv[1]);
    const auto* entry = static_cast<const clap_plugin_entry*>(library.symbol("clap_entry"));
    if (entry == nullptr || !entry->init(argv[2])) {
        std::fprintf(stderr, "FAILED: %s has no clap_entry that initialises\n", argv[1]);
        return 1;
    }
    const auto* factory = static_cast<const clap_plugin_factory*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    const auto* desc = factory != nullptr && factory->get_plugin_count(factory) > 0
                           ? factory->get_plugin_descriptor(factory, 0)
                           : nullptr;
    const auto* plugin = desc != nullptr ? factory->create_plugin(factory, &host, desc->id) : nullptr;
    if (plugin == nullptr || !plugin->init(plugin)) {
        std::fprintf(stderr, "FAILED: %s makes no plug-in\n", argv[1]);
        entry->deinit();
        return 1;
    }
    std::printf("%s %s\n", desc->name, desc->version);
    checkSessions(plugin);
    if (!plugin->activate(plugin, kRate, 1, kBlock)) {
        fail("the plug-in did not activate at 48 kHz");
    } else {
        Player player(plugin);
        if (!onAudioThread([&] {
                for (int b = 0; b < static_cast<int>(2.0 * kRate) / static_cast<int>(kBlock); ++b)
                    if (!player.block())
                        return false;
                return true;
            }))
            fail("two seconds of noise did not play, or played a value that is not a number");
        const auto tail = player.tailSamples();
        std::printf("tail %u samples, latency %u samples\n", tail, player.latencySamples());
        constexpr auto endless = static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max());
        if (tail > endless)
            fail("the tail is " + std::to_string(tail) + " samples, past CLAP's INT32_MAX");
        if ((!finite.empty() || !tailState.empty()) && tail != endless)
            fail("expected an infinite tail before loading the finite settings");
        // A macro route may hold the tail open even at zero. Only a saved session can remove that route.
        if (!tailState.empty()) {
            std::ifstream input(tailState, std::ios::binary);
            const std::vector<std::uint8_t> bytes(std::istreambuf_iterator<char>(input), {});
            if (bytes.empty() || !player.load(bytes))
                fail("cannot load finite CLAP session " + tailState);
        }
        checkTails(player, finite, infinite);
        // With no parameter reference (a manual probe), also exercise both existing labels.
        if (quality.empty()) {
            if (player.find("Quality"))
                quality = "Quality";
            else if (player.find("Oversample"))
                quality = "Oversample";
        }
        if (!quality.empty())
            checkQuality(player, quality);
        onAudioThread([&] {
            player.stop();
            return true;
        });
        plugin->deactivate(plugin);
    }
    plugin->destroy(plugin);
    entry->deinit();
    if (failures == 0)
        std::printf("passed\n");
    return failures == 0 ? 0 : 1;
}
