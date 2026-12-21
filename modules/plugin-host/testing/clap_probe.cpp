// SPDX-License-Identifier: GPL-3.0-or-later
// A CLAP host as small as a test needs: it loads one plug-in, plays it on an audio thread of its own and checks what
// the host reads back. clap-juce-extensions wraps every studio plug-in, so what it gets wrong every CLAP gets wrong;
// the studio's patches to it (cmake/patches/juce) are held to account here.
//
//   hba_clap_probe <binary> <plug-in path> [--infinite <Parameter>=<value>]...
//
// Every plug-in plays two seconds of noise with finite output and reports a tail in range. --infinite sets a parameter
// that makes the tail infinite, which a host must read as INT32_MAX, and its default back, which must not. A plug-in
// with a Quality saves the session at its lowest and highest, then loads the two in turn while the audio thread
// plays: a product that rebuilds its engine for a new Quality does so on the loading thread, which must wait for the
// block, as JUCE's callback lock makes it wait under VST3 and AU.

#include <clap/clap.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#if defined(_WIN32)
#define NOMINMAX // std::numeric_limits<T>::max() below
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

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
const clap_host_params paramsHost{[](const clap_host_t*, clap_param_rescan_flags) {},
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

struct Library {
#if defined(_WIN32)
    HMODULE handle = nullptr;
    explicit Library(const char* path) : handle(LoadLibraryA(path)) {}
    ~Library() {
        if (handle != nullptr)
            FreeLibrary(handle);
    }
    void* symbol(const char* name) const { return reinterpret_cast<void*>(GetProcAddress(handle, name)); }
#else
    void* handle = nullptr;
    explicit Library(const char* path) : handle(dlopen(path, RTLD_LOCAL | RTLD_NOW)) {}
    ~Library() {
        if (handle != nullptr)
            dlclose(handle);
    }
    void* symbol(const char* name) const { return dlsym(handle, name); }
#endif
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;
};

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
                            const auto n =
                                static_cast<std::size_t>(std::min<std::uint64_t>(size, r.bytes.size() - r.at));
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

struct Setting {
    std::string name;
    double value = 0.0;
};

std::optional<Setting> parseSetting(std::string_view text) {
    const auto eq = text.find('=');
    if (eq == std::string_view::npos || eq == 0)
        return std::nullopt;
    const std::string value(text.substr(eq + 1));
    char* end = nullptr;
    const double v = std::strtod(value.c_str(), &end);
    if (value.empty() || end != value.c_str() + value.size() || !std::isfinite(v))
        return std::nullopt;
    return Setting{std::string(text.substr(0, eq)), v};
}

void requireTailSetting(std::string_view id, const std::vector<Setting>& settings) {
    const auto require = [&](std::string_view name) {
        if (std::none_of(settings.begin(), settings.end(),
                         [&](const Setting& setting) { return setting.name == name && setting.value == 1.0; }))
            fail(std::string(id) + ": set HBA_CLAP_INFINITE_TAIL " + std::string(name) + "=1 on the plug-in target");
    };
    if (id == "com.humanbeingmusic.aperture")
        require("Freeze");
    if (id == "com.humanbeingmusic.livecutredux")
        require("Hold");
}

void checkInfinite(Player& player, const Setting& setting) {
    const auto info = player.find(setting.name);
    if (!info) {
        fail("no parameter is named \"" + setting.name + "\" for --infinite: name one the plug-in lists");
        return;
    }
    if (!onAudioThread([&] { return player.block({valueEvent(*info, setting.value)}); }))
        fail("the block that set " + setting.name + " did not play");
    const auto infinite = player.tailSamples();
    std::printf("%s at %g: tail %u samples\n", setting.name.c_str(), setting.value, infinite);
    if (infinite != static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()))
        fail(
            "with " + setting.name + " set the tail is " + std::to_string(infinite) +
            " samples, not CLAP's infinite INT32_MAX: clap-juce-extensions must report an infinite (or too long) "
            "getTailLengthSeconds as INT32_MAX (cmake/patches/juce/clap-juce-extensions-callback-lock-and-tail.cmake)");
    if (!onAudioThread([&] { return player.block({valueEvent(*info, info->default_value)}); }))
        fail("the block that set " + setting.name + " back did not play");
    const auto finite = player.tailSamples();
    std::printf("%s at its default %g: tail %u samples\n", setting.name.c_str(), info->default_value, finite);
    if (finite >= static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()))
        fail("with " + setting.name + " at its default the tail is still infinite");
}

void checkQuality(Player& player) {
    const auto info = player.find("Quality");
    if (!info)
        return;
    // With the host stopped, as a plug-in may wait for that to replace what it plays.
    std::vector<std::vector<std::uint8_t>> states;
    std::vector<std::uint32_t> latencies;
    for (const double value : {info->min_value, info->max_value}) {
        if (!onAudioThread([&] { return player.block({valueEvent(*info, value)}, false); }))
            fail("the block that set Quality did not play");
        auto saved = player.save();
        if (!saved) {
            fail("the plug-in did not save its state");
            return;
        }
        if (!player.load(*saved))
            fail("the plug-in did not load the state it saved");
        latencies.push_back(player.latencySamples());
        states.push_back(std::move(*saved));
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
    int applied = 0;
    for (int i = 0; i < kLoads && played.load(); ++i) {
        const auto which = static_cast<std::size_t>(i % 2);
        if (!player.load(states[which]))
            fail("a state load while playing failed");
        if (latencies[0] != latencies[1] && player.latencySamples() == latencies[which])
            ++applied;
    }
    playing = false;
    audio.join();
    std::printf("Quality: latency %u and %u samples; %d state loads while %llu blocks played, %d taking effect at "
                "once\n",
                latencies[0], latencies[1], kLoads, static_cast<unsigned long long>(blocks.load()), applied);
    if (!played.load())
        fail("a block played while states were loading failed or played a value that is not a number");
    if (latencies[0] != latencies[1] && applied == 0)
        fail("no state load changed the latency while the plug-in played, so the loads rebuilt nothing: a load that "
             "changes Quality must rebuild the engine before it returns, as the VST3 and AU builds do");
}

} // namespace

int main(int argc, char** argv) {
    mainThread = std::this_thread::get_id();
    if (argc < 3 || (argc - 3) % 2 != 0) {
        std::fprintf(stderr, "usage: %s <binary> <plug-in path> [--infinite Name=value]...\n", argv[0]);
        return 2;
    }
    std::vector<Setting> infinite;
    for (int i = 3; i < argc; i += 2) {
        const std::string_view flag = argv[i];
        const auto setting = parseSetting(argv[i + 1]);
        if (!setting || flag != "--infinite") {
            std::fprintf(stderr, "expected --infinite Name=value, got %s %s\n", argv[i], argv[i + 1]);
            return 2;
        }
        infinite.push_back(*setting);
    }

    Library library(argv[1]);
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
    requireTailSetting(desc->id, infinite);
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
        if (tail > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()))
            fail("the tail is " + std::to_string(tail) + " samples, past CLAP's INT32_MAX");
        for (const auto& setting : infinite)
            checkInfinite(player, setting);
        checkQuality(player);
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
