// SPDX-License-Identifier: AGPL-3.0-or-later
#include <hba/core/hash.h>
#include <hba/core/test_signals.h>
#include <juce_audio_processors_headless/juce_audio_processors_headless.h>

#include <libproc.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <pthread/qos.h>
#include <sys/resource.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>

namespace {
using namespace juce;

void require(bool ok, const std::string& reason) {
    if (!ok)
        throw std::runtime_error(reason);
}

String childHash(const XmlElement& session, const String& name) {
    const XmlElement* found = nullptr;
    for (const auto* child : session.getChildIterator())
        if (child->getTagName() == name) {
            require(!found, "More than one state child named " + name.toStdString());
            found = child;
        }
    if (!found)
        return {};
    const auto xml = found->toString(XmlElement::TextFormat().withoutHeader().singleLine()).toStdString();
    const auto hash = hba::core::Fnv1a().bytes(xml.data(), xml.size()).value();
    return String::toHexString(static_cast<int64>(hash)).paddedLeft('0', 16);
}

// IDs of the other threads that are running, waiting for a core or in an uninterruptible wait, sorted.
std::vector<uint64_t> runnableThreads() {
    const auto task = mach_task_self();
    thread_act_array_t threads = nullptr;
    mach_msg_type_number_t count = 0;
    require(task_threads(task, &threads, &count) == KERN_SUCCESS, "Cannot list the process's threads");
    const auto self = mach_thread_self();
    std::vector<uint64_t> ids;
    for (mach_msg_type_number_t i = 0; i < count; ++i) {
        thread_basic_info_data_t info{};
        thread_identifier_info_data_t id{};
        mach_msg_type_number_t infoSize = THREAD_BASIC_INFO_COUNT, idSize = THREAD_IDENTIFIER_INFO_COUNT;
        if (threads[i] != self &&
            thread_info(threads[i], THREAD_BASIC_INFO, reinterpret_cast<thread_info_t>(&info), &infoSize) ==
                KERN_SUCCESS &&
            (info.run_state == TH_STATE_RUNNING || info.run_state == TH_STATE_UNINTERRUPTIBLE) &&
            thread_info(threads[i], THREAD_IDENTIFIER_INFO, reinterpret_cast<thread_info_t>(&id), &idSize) ==
                KERN_SUCCESS)
            ids.push_back(id.thread_id);
        mach_port_deallocate(task, threads[i]);
    }
    mach_port_deallocate(task, self);
    vm_deallocate(task, reinterpret_cast<vm_address_t>(threads), count * sizeof(thread_act_t));
    std::sort(ids.begin(), ids.end());
    return ids;
}

struct Memory {
    rusage_info_v4 usage{};
    void read() {
        require(proc_pid_rusage(getpid(), RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*>(&usage)) == 0,
                "Cannot read process memory");
    }
    var json() const {
        DynamicObject::Ptr o = new DynamicObject;
        o->setProperty("footprint_bytes", static_cast<int64>(usage.ri_phys_footprint));
        o->setProperty("peak_footprint_bytes", static_cast<int64>(usage.ri_lifetime_max_phys_footprint));
        o->setProperty("rss_bytes", static_cast<int64>(usage.ri_resident_size));
        return o.get();
    }
};

struct Transport final : AudioPlayHead {
    int frame = 0;
    int rate = 48000;
    bool playing = false;
    Optional<PositionInfo> getPosition() const override {
        const double seconds = static_cast<double>(frame) / rate;
        PositionInfo p;
        p.setTimeInSamples(frame);
        p.setTimeInSeconds(seconds);
        p.setBpm(120);
        p.setTimeSignature(TimeSignature{4, 4});
        p.setPpqPosition(seconds * 2);
        p.setPpqPositionOfLastBarStart(std::floor(seconds / 2) * 4);
        p.setIsPlaying(playing);
        return p;
    }
};

struct Timing {
    int64 wall, cpu, late;
    int events;
};

struct Trial {
    const std::string role;
    const int rate, block, warmup, count;
    const bool instrument = role == "bass" || role == "chord" || role == "kick" || role == "snare" ||
                            role == "sequence" || role == "audition";
    const bool key = role == "sidechain";
    Transport transport;
    AudioBuffer<float> audio{key ? 4 : 2, block};
    MidiBuffer midi, score;
    const std::vector<float> mix =
        hba::core::testSignal(hba::core::TestSource::mix, (warmup + count) * block, rate, 120);
    const std::vector<float> drums =
        hba::core::testSignal(hba::core::TestSource::drums, key ? (warmup + count) * block : 0, rate, 120);
    std::vector<float> output = std::vector<float>(2 * count * block, 1.0f);
    std::vector<Timing> trace = std::vector<Timing>(count, Timing{1, 1, 1, 1});
    Memory before, prepared, warm, end;
    int64 processCpu = 0;
    std::unique_ptr<AudioPluginInstance> plugin;

    void prepareScore() {
        require(instrument || key || role == "mix" || role == "midi-fx", "Unknown stimulus");
        transport.rate = rate;
        audio.clear();
        midi.ensureSize(8192);
        const int beat = rate / 2;
        for (int t = 0; t < (warmup + count) * block; t += beat) {
            const auto note = [&](int pitch, int length) {
                score.addEvent(MidiMessage::noteOn(1, pitch, 0.85f), t);
                score.addEvent(MidiMessage::noteOff(1, pitch), t + length);
            };
            if (role == "bass")
                note(std::array{29, 29, 32, 36}[(t / beat) % 4], beat * 7 / 8);
            if (role == "audition")
                note(36 + (t / beat) % 9, beat / 4);
            if (role == "kick" || role == "snare")
                note(role == "kick" ? 36 : 60, beat / 4);
            if ((role == "chord" || role == "midi-fx") && t % (beat * 2) == 0)
                for (int pitch : {53, 56, 60, 67})
                    note(pitch, beat * 7 / 4);
        }
    }

    void load(VST3PluginFormatHeadless& format, const String& path, int program, DynamicObject& report) {
        OwnedArray<PluginDescription> types;
        format.findAllTypesForFile(types, path);
        require(types.size() == 1, "Expected exactly one VST3 class in " + path.toStdString());
        const auto& desc = *types[0];
        require(instrument == desc.isInstrument, "Stimulus does not match VST3 class");
        String error;
        plugin = format.createInstanceFromDescription(desc, rate, block, error);
        require(plugin != nullptr, error.toStdString());
        auto layout = plugin->getBusesLayout();
        const int inputs = instrument ? 0 : key ? 2 : 1;
        require(layout.inputBuses.size() >= inputs, "Missing input bus");
        for (int i = 0; i < layout.inputBuses.size(); ++i)
            layout.inputBuses.getReference(i) = i < inputs ? AudioChannelSet::stereo() : AudioChannelSet::disabled();
        require(plugin->setBusesLayout(layout) && plugin->getTotalNumOutputChannels() == 2 &&
                    plugin->getTotalNumInputChannels() == 2 * inputs,
                "Cannot open requested stereo buses");
        const bool browser = role == "audition";
        if (browser)
            require(program == -1 && plugin->getNumPrograms() == 0, "Expected a browser without VST3 programs");
        else
            require(program >= 0 && program < plugin->getNumPrograms(), "Missing factory program");
        plugin->setPlayHead(&transport);
        plugin->setNonRealtime(false);
        plugin->prepareToPlay(rate, block);
        const auto select = [&](int index) {
            if (!browser)
                plugin->setCurrentProgram(index);
            // JUCE delivers the VST3 program change in process(). Apply it before starting transport.
            audio.clear();
            midi.clear();
            plugin->processBlock(audio, midi);
            MessageManager::getInstance()->runDispatchLoopUntil(50);
        };
        // A new instance can report zero before it has loaded a program. JUCE skips a same-program pick.
        const bool primeFirst = program == 0 && plugin->getNumPrograms() > 1;
        if (primeFirst)
            select(1);
        select(program);
        settle(report);
        report.setProperty("prime_blocks", primeFirst ? 2 : 1);
        if (!browser)
            require(plugin->getCurrentProgram() == program, "Factory program did not take");
        report.setProperty("name", desc.name);
        report.setProperty("version", desc.version);
        report.setProperty("vendor", desc.manufacturerName);
        report.setProperty("instrument", desc.isInstrument);
        report.setProperty("program", program);
        report.setProperty("preset", browser ? String{} : plugin->getProgramName(program));
    }

    // A program can start work on another thread, such as rendering an asset, that the engine takes in whenever it
    // lands. Playback waits until the process is idle: a quiet slice used under a tenth of a core and no other thread
    // stayed runnable at every sample. A thread with work stays runnable even while it waits for a core, which an
    // idle thread woken for a moment on a loaded machine does not.
    static constexpr int kSliceMs = 20, kSamples = 4, kQuietSlices = 10;
    static constexpr uint64_t kQuietNs = 2'000'000;

    void settle(DynamicObject& report) {
        using Clock = std::chrono::steady_clock;
        const auto start = Clock::now();
        const auto deadline = start + std::chrono::seconds(12);
        for (int quiet = 0; quiet < kQuietSlices;) {
            require(Clock::now() < deadline, "Timed out after 12 s waiting for the plug-in to go idle");
            const auto cpu = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
            auto runnable = runnableThreads();
            for (int i = 0; i < kSamples; ++i) {
                MessageManager::getInstance()->runDispatchLoopUntil(kSliceMs / kSamples);
                const auto now = runnableThreads();
                std::erase_if(runnable, [&](uint64_t id) { return !std::binary_search(now.begin(), now.end(), id); });
            }
            const auto used = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - cpu;
            quiet = used < kQuietNs && runnable.empty() ? quiet + 1 : 0;
        }
        report.setProperty(
            "settle_ms",
            static_cast<int64>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count()));
    }

    std::unique_ptr<XmlElement> sessionForProgram(const DynamicObject& report) {
        // getCurrentProgram() reads the host's cache. The processor itself records its selection in the session.
        MemoryBlock state, component;
        plugin->getStateInformation(state);
        const auto xml = AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
        const auto* chunk = xml ? xml->getChildByName("IComponent") : nullptr;
        require(chunk && component.fromBase64Encoding(chunk->getAllSubText()), "Missing VST3 component state");
        auto session = AudioProcessor::getXmlFromBinary(component.getData(), static_cast<int>(component.getSize()));
        if (role == "audition") {
            require(session && session->hasTagName("Kindred") && session->getStringAttribute("folder").isEmpty() &&
                        session->getStringAttribute("pin") == String::fromUTF8("Cutline/Snare 18 · Dry.wav"),
                    "The browser did not load its pinned studio sound");
            return session;
        }
        const int program = report.getProperty("program");
        require(session && session->getIntAttribute("hostProgram", -1) == program &&
                    plugin->getCurrentProgram() == program,
                "Processor did not retain the selected factory program");
        return session;
    }

    void waitForStateChild(const String& name, DynamicObject& report) {
        using Clock = std::chrono::steady_clock;
        const auto deadline = Clock::now() + std::chrono::seconds(12);
        String hash;
        while (Clock::now() < deadline) {
            hash = childHash(*sessionForProgram(report), name);
            if (hash.isNotEmpty())
                break;
            MessageManager::getInstance()->runDispatchLoopUntil(20);
        }
        require(hash.isNotEmpty(), "Timed out after 12 s waiting for state child " + name.toStdString());
        // Give the audio thread one stopped block to consume the published asset before the first note.
        audio.clear();
        midi.clear();
        plugin->processBlock(audio, midi);
        report.setProperty("prime_blocks", static_cast<int>(report.getProperty("prime_blocks")) + 1);
        report.setProperty("state_child", name);
        report.setProperty("state_child_fnv64", hash);
    }

    void verifyProgram(DynamicObject& report) {
        const auto session = sessionForProgram(report);
        const auto childName = report.getProperty("state_child").toString();
        if (childName.isNotEmpty()) {
            const auto hash = childHash(*session, childName);
            require(hash.isNotEmpty(), "State child disappeared after priming: " + childName.toStdString());
            require(hash == report.getProperty("state_child_fnv64").toString(),
                    "State child changed after priming: " + childName.toStdString());
        }
        report.setProperty("latency_frames", plugin->getLatencySamples());
        for (auto* p : plugin->getParameters()) {
            const auto name = p->getName(100);
            if (name.equalsIgnoreCase("Quality") || name.equalsIgnoreCase("Oversample"))
                report.setProperty("quality", p->getCurrentValueAsText());
        }
    }

    void fill(int frame) {
        transport.frame = frame;
        midi.clear();
        midi.addEvents(score, frame, block, -frame);
        if (instrument) {
            audio.clear();
            return;
        }
        for (int c = 0; c < audio.getNumChannels(); ++c) {
            const float* src = (c < 2 ? mix : drums).data() + 2 * frame + c % 2;
            auto* dst = audio.getWritePointer(c);
            for (int i = 0; i < block; ++i)
                dst[i] = src[2 * i];
        }
    }

    void play() {
        require(pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0) == 0, "Cannot set playback QoS");
        ScopedNoDenormals noDenormals;
        mach_timebase_info_data_t tb{};
        mach_timebase_info(&tb);
        const double nsPerTick = static_cast<double>(tb.numer) / tb.denom;
        const double period = 1e9 * block / rate / nsPerTick;
        transport.playing = true;
        const auto start = mach_absolute_time() + static_cast<uint64_t>(period);
        for (int i = 0; i < warmup + count; ++i) {
            const int index = i - warmup;
            fill(i * block);
            const int events = midi.getNumEvents();
            const auto due = start + static_cast<uint64_t>(i * period);
            if (index == 0)
                warm.read();
            while (mach_absolute_time() < due)
                mach_wait_until(due);
            if (index == 0)
                processCpu = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
            const auto cpu = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
            const auto begin = mach_absolute_time();
            if (plugin)
                plugin->processBlock(audio, midi);
            const auto finish = mach_absolute_time();
            const auto used = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) - cpu;
            if (index < 0)
                continue;
            trace[index] = {std::llround((finish - begin) * nsPerTick), static_cast<int64>(used),
                            std::llround((begin - due) * nsPerTick), events};
            for (int c = 0; c < 2; ++c)
                std::copy_n(audio.getReadPointer(c), block, output.data() + c * count * block + index * block);
        }
        processCpu = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - processCpu;
        end.read();
    }

    void run(DynamicObject& report) {
        prepared.read();
        std::atomic<bool> finished = false;
        std::exception_ptr failure;
        std::thread worker([&] {
            try {
                play();
            } catch (...) {
                failure = std::current_exception();
            }
            finished = true;
        });
        while (!finished)
            MessageManager::getInstance()->runDispatchLoopUntil(10);
        worker.join();
        if (failure)
            std::rethrow_exception(failure);
        const int latency = plugin ? plugin->getLatencySamples() : 0;
        if (plugin) {
            verifyProgram(report);
            plugin->releaseResources();
            plugin->setPlayHead(nullptr);
        }
        double energy = 0, peak = 0;
        double residual = 0;
        for (int i = 0; i < count * block; ++i)
            for (int c = 0; c < 2; ++c) {
                const double x = output[c * count * block + i];
                energy += x * x;
                peak = std::max(peak, std::abs(x));
                const int source = i + warmup * block - latency;
                if (source >= 0) {
                    const double delta = x - mix[2 * source + c];
                    residual += delta * delta;
                }
            }
        require(std::isfinite(energy) && energy > 1e-12 * output.size(), "Silent or non-finite output");
        require(!plugin || instrument || residual > 1e-12 * output.size(), "Effect returned unchanged input");
        DynamicObject::Ptr memory = new DynamicObject;
        memory->setProperty("before", before.json());
        memory->setProperty("prepared", prepared.json());
        memory->setProperty("warm", warm.json());
        memory->setProperty("end", end.json());
        report.setProperty("memory", memory.get());
        report.setProperty("rate", rate);
        report.setProperty("block", block);
        report.setProperty("role", String(role));
        report.setProperty("warmup_blocks", warmup);
        report.setProperty("process_cpu_ns", processCpu);
        // These snapshots already bracket playback. Some kernels leave hardware counters at zero.
        if (end.usage.ri_instructions > warm.usage.ri_instructions && end.usage.ri_cycles > warm.usage.ri_cycles) {
            report.setProperty("process_instructions",
                               static_cast<int64>(end.usage.ri_instructions - warm.usage.ri_instructions));
            report.setProperty("process_cycles", static_cast<int64>(end.usage.ri_cycles - warm.usage.ri_cycles));
        }
        if (plugin && !instrument)
            report.setProperty("residual_rms", std::sqrt(residual / output.size()));
        report.setProperty("rms", std::sqrt(energy / output.size()));
        report.setProperty("peak", peak);
        const auto hash = hba::core::Fnv1a().bytes(output.data(), output.size() * sizeof(float)).value();
        report.setProperty("output_fnv64", String::toHexString(static_cast<int64>(hash)));
        Array<var> blocks;
        for (const auto& t : trace)
            blocks.add(Array<var>{t.wall, t.cpu, t.late, t.events});
        report.setProperty("blocks", blocks);
    }
};
} // namespace

int main(int argc, char** argv) try {
    require(argc == 7 || (argc == 9 && String(argv[7]) == "--wait-for-state-child"),
            "Usage: vst3-probe PATH|- ROLE RATE BLOCK PROGRAM SECONDS|--check [--wait-for-state-child TAG]");
    const String child = argc == 9 ? argv[8] : "";
    if (argc == 9) {
        const String initial = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_";
        require(child.isNotEmpty() && initial.containsChar(child[0]) && child.containsOnly(initial + "0123456789.-"),
                "--wait-for-state-child needs one tag matching [A-Za-z_][A-Za-z0-9_.-]*");
        require(String(argv[1]) != "-", "--wait-for-state-child requires a plug-in");
    }
    const bool check = String(argv[6]) == "--check";
    const int rate = std::stoi(argv[3]), block = std::stoi(argv[4]), program = std::stoi(argv[5]),
              seconds = check ? 1 : std::stoi(argv[6]);
    require(rate >= 8000 && rate <= 192000 && block >= 16 && block <= 4096 && seconds >= 1 && seconds <= 120,
            "Out of range rate, block size or duration");
    ScopedJuceInitialiser_GUI init;
    VST3PluginFormatHeadless format;
    DynamicObject::Ptr report = new DynamicObject;
    Trial trial{argv[2], rate, block, (2 * rate + block - 1) / block, (rate * seconds + block - 1) / block};
    report->setProperty("schema", 2);
    trial.prepareScore();
    trial.before.read();
    if (String(argv[1]) != "-")
        trial.load(format, argv[1], program, *report);
    if (child.isNotEmpty())
        trial.waitForStateChild(child, *report);
    if (check) {
        require(trial.plugin != nullptr, "Use --check with a plug-in");
        trial.verifyProgram(*report);
        trial.plugin->releaseResources();
        trial.plugin->setPlayHead(nullptr);
    } else {
        trial.run(*report);
    }
    std::cout << JSON::toString(report.get(), true) << '\n';
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
