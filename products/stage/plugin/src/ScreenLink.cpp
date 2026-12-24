// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ScreenLink.h"

#include <hba/core/value_text.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <iterator>
#include <random>
#include <string>
#include <thread>
#include <vector>

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#else
#include <cerrno>
#include <sys/socket.h>
#include <sys/time.h>
#endif

namespace st {
namespace {

constexpr const char* kThisComputer = "127.0.0.1";

std::string randomId() {
    std::random_device device;
    std::string id;
    for (int i = 0; i < 4; ++i) {
        char part[9];
        std::snprintf(part, sizeof part, "%08x", static_cast<unsigned>(device()));
        id += part;
    }
    return id;
}

// Called once on each new connection, before anything is written to it.
void prepare(const juce::StreamingSocket& socket) {
#if JUCE_MAC
    // Writing after the Screen quits must not raise SIGPIPE: that would take the whole DAW down.
    const int on = 1;
    ::setsockopt(socket.getRawSocketHandle(), SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
    // A Screen that is running but has stopped reading must not hold the pump thread, and with it
    // the plug-in's destructor, for ever. A write that times out counts as a lost connection.
#if JUCE_WINDOWS
    const DWORD limit = 2000; // milliseconds
    ::setsockopt(static_cast<SOCKET>(socket.getRawSocketHandle()), SOL_SOCKET, SO_SNDTIMEO,
                 reinterpret_cast<const char*>(&limit), sizeof limit);
#else
    const timeval limit{2, 0};
    ::setsockopt(socket.getRawSocketHandle(), SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
#endif
}

// Writes all of it, or returns false. Never raises SIGPIPE, and never touches the process's signal
// handling: macOS sets SO_NOSIGPIPE on the socket (see prepare), Linux has no such option and
// passes MSG_NOSIGNAL with every send instead, Windows has no SIGPIPE.
bool writeAll(juce::StreamingSocket& socket, const void* data, std::size_t size) {
#if JUCE_LINUX || JUCE_BSD
    // JUCE's own write sends with no flags, so go through the raw handle.
    const auto* bytes = static_cast<const char*>(data);
    while (size > 0) {
        const auto sent = ::send(socket.getRawSocketHandle(), bytes, size, MSG_NOSIGNAL);
        if (sent < 0 && errno == EINTR)
            continue;
        if (sent <= 0)
            return false;
        bytes += sent;
        size -= static_cast<std::size_t>(sent);
    }
    return true;
#else
    const auto bytes = static_cast<int>(size);
    return socket.write(data, bytes) == bytes;
#endif
}

// Never through the C locale, which a host may set to one with a decimal comma. What is not a number reads 0.
void append(std::string& out, const char* before, double value, int decimals, const char* after = "") {
    out += before + hba::core::value_text_detail::number(value, decimals, false) + after;
}

template <typename Values> void appendList(std::string& out, const char* name, const Values& values) {
    out += std::string(",\"") + name + "\":[";
    for (std::size_t i = 0; i < values.size(); ++i)
        append(out, i == 0 ? "" : ",", static_cast<double>(values[i]), 3);
    out += "]";
}

} // namespace

juce::File ScreenLink::hubFile() {
#if JUCE_MAC
    constexpr auto path = "Application Support/Stage Screen/hub.json"; // ~/Library/...
#else
    constexpr auto path = "Stage Screen/hub.json"; // %APPDATA%/... on Windows, ~/.config/... on Linux
#endif
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile(path);
}

struct ScreenLink::State {
    Wire& wire;
    const juce::File hubJson;
    const std::string id{randomId()}; // this instance, on every line
    std::atomic<bool> running{true};
    std::atomic<bool> connected{false};
    std::atomic<int> role{1};
    std::atomic<double> sampleRate{48000.0};
    std::atomic<std::uint64_t> rateFrom{0}; // the first frame played at it

    // Touched only by the pump thread.
    juce::StreamingSocket lines, sound;
    int soundPort = 0;
    std::uint64_t framesSent = 0;
    double streamRate = 0.0; // what the sound's header said
    std::string prefix;
    juce::int64 nextAttempt = 0;
    std::vector<Event> held;
    std::string notes; // the note events no line has carried yet

    std::thread pump; // last, so it stops before what it uses goes

    State(Wire& w, const juce::File& hub) : wire(w), hubJson(hub) {}

    void drop() {
        lines.close();
        sound.close();
        connected.store(false);
    }

    // Tries once a second while there is no Screen.
    bool reach() {
        if (lines.isConnected())
            return true;
        drop();
        const auto now = juce::Time::currentTimeMillis();
        if (now < nextAttempt)
            return false;
        nextAttempt = now + 1000;
        const auto info = juce::JSON::parse(hubJson);
        const int port = info["port"];
        if (port <= 0 || !lines.connect(kThisComputer, port, 200)) {
            lines.close();
            return false;
        }
        prepare(lines);
        soundPort = info["soundPort"];
        prefix = "{\"token\":\"" + info["token"].toString().toStdString() + "\",\"id\":\"" + id + "\",";
        connected.store(true);
        return true;
    }

    // The sound at the input, if there is any: one header line saying where in the stream it starts and at what rate,
    // then raw interleaved float samples. Nothing is taken from the ring while there is no connection, so the audio
    // thread's frame count and this one always agree.
    void sendSound() {
        // Read in this order: what is counted here was played at this rate, or before `rateFrom`.
        const auto end = wire.samples.framesPushed();
        const double rate = sampleRate.load();
        if (!lines.isConnected() || framesSent == end)
            return;
        if (rate != streamRate) {
            // A stream has one rate. What was played before the change still goes out under the old one, if it is open.
            const auto from = rateFrom.load();
            if (sound.isConnected())
                sendFrames(from);
            sound.close();
            for (float unheard[4096]; framesSent < from;)
                popFrames(unheard, from);
            streamRate = rate;
        }
        if (!sound.isConnected()) {
            if (soundPort <= 0 || !sound.connect(kThisComputer, soundPort, 200)) {
                sound.close();
                return;
            }
            prepare(sound);
            std::string header = prefix + "\"sound\":{\"channels\":2,\"frame\":" + std::to_string(framesSent);
            append(header, ",\"rate\":", rate, 1, "}}\n");
            if (!writeAll(sound, header.data(), header.size())) {
                sound.close();
                return;
            }
        }
        sendFrames(end);
    }

    // The next samples before frame `until`, which has been pushed. How many.
    template <std::size_t Size> std::size_t popFrames(float (&chunk)[Size], std::uint64_t until) {
        const auto count = wire.samples.pop(chunk, std::min<std::uint64_t>(Size, (until - framesSent) * 2));
        framesSent += count / 2;
        return count;
    }

    void sendFrames(std::uint64_t until) {
        float chunk[4096];
        while (framesSent < until) {
            const auto count = popFrames(chunk, until);
            if (!writeAll(sound, chunk, count * sizeof(float))) {
                sound.close();
                return;
            }
        }
    }

    void addNote(const Event& event, bool on) {
        notes += notes.empty() ? "[" : ",[";
        notes += on ? "1," : "0,";
        notes += std::to_string(event.note) + "," + std::to_string(event.channel) + ",";
        append(notes, "", static_cast<double>(event.velocity), 3, ",");
        append(notes, "", event.ppq, 5, ",");
        notes += std::to_string(event.micros) + "]";
    }

    void take(const Event& event) {
        if (event.type == Event::Type::allNotesOff) {
            for (Event off : held) {
                off.ppq = event.ppq;
                off.micros = event.micros;
                addNote(off, false);
            }
            held.clear();
            return;
        }
        std::erase_if(held, [&](const Event& h) { return h.note == event.note && h.channel == event.channel; });
        const bool on = event.type == Event::Type::noteOn;
        if (on)
            held.push_back(event);
        addNote(event, on);
    }

    // The newest block, every note since the last line, and the notes held now: events alone are not enough, as a
    // Screen that connects mid-note never saw it start.
    std::string line(const Event& block, const Heard* heard) const {
        std::string text = prefix + "\"role\":" + std::to_string(role.load());
        text += ",\"us\":" + std::to_string(block.micros);
        append(text, ",\"ppq\":", block.ppq, 5);
        if (block.frame >= 0)
            text += ",\"frame\":" + std::to_string(block.frame);
        append(text, ",\"bpm\":", block.bpm, 3);
        text += std::string(",\"playing\":") + (block.playing ? "true" : "false");
        text += ",\"sig\":[" + std::to_string(block.sigNumerator) + "," + std::to_string(block.sigDenominator) + "]";
        append(text, ",\"level\":", static_cast<double>(block.level), 4);
        appendList(text, "knobs", block.knobs);
        text += ",\"notes\":[" + notes + "],\"held\":[";
        for (std::size_t i = 0; i < held.size(); ++i) {
            text += (i == 0 ? "[" : ",[") + std::to_string(held[i].note) + "," + std::to_string(held[i].channel);
            append(text, ",", held[i].ppq, 5, "]");
        }
        text += "]";
        if (heard != nullptr) {
            append(text, ",\"hear\":{\"low\":", static_cast<double>(heard->low), 3);
            append(text, ",\"mid\":", static_cast<double>(heard->mid), 3);
            append(text, ",\"high\":", static_cast<double>(heard->high), 3);
            append(text, ",\"onset\":", static_cast<double>(heard->onset), 3);
            append(text, ",\"bright\":", static_cast<double>(heard->bright), 3);
            append(text, ",\"noise\":", static_cast<double>(heard->noise), 3);
            if (heard->pitch >= 0.0f)
                append(text, ",\"pitch\":", static_cast<double>(heard->pitch), 2);
            else
                text += ",\"pitch\":null";
            appendList(text, "bands", heard->bands);
            appendList(text, "spectrum", heard->spectrum);
            text += "}";
        }
        return text + "}\n";
    }

    void run() {
        Event event;
        Heard heard;
        while (running.load()) {
            Event block;
            bool haveBlock = false;
            while (wire.events.pop(event)) {
                if (event.type == Event::Type::block) {
                    block = event;
                    haveBlock = true;
                } else {
                    take(event);
                }
            }
            bool haveHeard = false;
            while (wire.heard.pop(heard))
                haveHeard = true;
            if (haveBlock) {
                if (reach()) {
                    const std::string text = line(block, haveHeard ? &heard : nullptr);
                    if (!writeAll(lines, text.data(), text.size()))
                        drop();
                }
                notes.clear(); // with no Screen, `held` still says what a new one needs to know
            }
            sendSound();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
};

ScreenLink::ScreenLink(Wire& wire, const juce::File& hub) : state_(std::make_unique<State>(wire, hub)) {
    state_->pump = std::thread([&s = *state_] { s.run(); });
}

ScreenLink::~ScreenLink() {
    state_->running.store(false);
    if (state_->pump.joinable())
        state_->pump.join();
}

void ScreenLink::setRole(int role) noexcept { state_->role.store(role); }
void ScreenLink::setSampleRate(double rate) noexcept {
    if (state_->sampleRate.load() == rate)
        return;
    state_->rateFrom.store(state_->wire.samples.framesPushed());
    state_->sampleRate.store(rate);
}
bool ScreenLink::connected() const noexcept { return state_->connected.load(); }

} // namespace st
