// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PrintStore.h"

#include <hba/core/note_name.h>
#include <hba/host/audio_file_loader.h>
#include <hba/host/audio_files.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <utility>

namespace ln {

using Peaks = std::array<float, PrintBuffer::kWaveformPoints>;

// A print's audio, shared by every version of the print that sounds the same.
struct PrintStore::Sound {
    PrintHandle audio;
    Peaks peaks{};       // until there is audio, those of the print it replaces
    bool pinned = false; // cannot be made again here: an import, or a session's own copy
};

struct PrintStore::Print {
    Chain below;
    Recipe recipe; // none for an import, or for a print saved before 2.3
    std::shared_ptr<Sound> sound;
    int generation = 2;
};

namespace {
// A drag hears each pass it starts. Once it rests this long, the pass gives way to where it stopped.
constexpr std::int64_t kRestMs = 150;

std::int64_t nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

std::size_t bytesOf(const PrintBuffer& print) {
    std::size_t samples = print.left.size() + print.right.size();
    for (std::size_t i = 0; i < print.mipLeft.size(); ++i)
        samples += print.mipLeft[i].size() + print.mipRight[i].size();
    return samples * sizeof(float);
}

template <class Chain> bool takesAnother(const Chain& prints) {
    return !prints || prints->generation <= kMaxPresetPrints;
}

template <class Chain> PrintKind kindOf(const Chain& print) {
    return print.below ? PrintKind::stacked : PrintKind::first;
}

template <class Print> int rootOf(const Print* print) {
    while (print->below)
        print = print->below.get();
    if (print->recipe)
        return std::clamp(print->recipe->root, 12, 84);
    return print->sound->audio ? print->sound->audio->rootMidiNote : kDefaultPrintRoot;
}

template <class Print> std::string labelOf(const Print& print) {
    if (print.recipe)
        return printLabel(print.generation, rootOf(&print), print.recipe->params);
    return print.sound->audio ? print.sound->audio->label : "GEN " + std::to_string(print.generation);
}

constexpr double kMaxFileRate = 384000.0;

// An audio file as a print. An empty one is a file that does not play, and `error` says why, in words for the player.
PrintBuffer readAudioFile(const juce::File& file, double targetSampleRate, std::string& error) {
    const auto fail = [&](const char* why) {
        error = file.getFileName().toStdString() + why;
        return PrintBuffer{};
    };
    const double dstRate = std::isfinite(targetSampleRate) && targetSampleRate > 8000.0
                               ? std::clamp(targetSampleRate, 22050.0, 96000.0)
                               : 48000.0;
    const auto loaded = hba::host::loadAudioFile(file, {.maxSeconds = PrintBuffer::kMaxPrintSamples / dstRate});
    if (!loaded.ok()) {
        error = loaded.error;
        return {};
    }
    if (loaded.audio.sampleRate > kMaxFileRate)
        return fail(" has a sample rate above 384 kHz; Subprint plays files from 8 kHz to 384 kHz.");
    if (loaded.audio.frames() <= 64u)
        return fail(" is too short to play.");
    const double srcRate = loaded.audio.sampleRate;
    const int maxSrcSamples = static_cast<int>(loaded.audio.frames());
    const float* inL = loaded.audio.channels[0].data();
    const float* inR = loaded.audio.channels[1].data();

    PrintBuffer buf;
    PrintBuffer::resampleLanczos(inL, inR, maxSrcSamples, srcRate, dstRate, buf.left, buf.right,
                                 PrintBuffer::kMaxPrintSamples);
    const int dstLen = static_cast<int>(buf.left.size());
    if (dstLen <= 64)
        return fail(" is too short to play.");

    float peak = 0.0f;
    for (int i = 0; i < dstLen; ++i) {
        const auto ii = static_cast<std::size_t>(i);
        if (!std::isfinite(buf.left[ii]) || !std::isfinite(buf.right[ii]))
            return fail(" is too loud to play.");
        peak = std::max(peak, std::max(std::abs(buf.left[ii]), std::abs(buf.right[ii])));
    }
    if (peak > 1e-5f) {
        const float norm = 0.84f / peak;
        for (int i = 0; i < dstLen; ++i) {
            buf.left[static_cast<std::size_t>(i)] *= norm;
            buf.right[static_cast<std::size_t>(i)] *= norm;
        }
    }

    // 2 ms edge taper for click-free loops
    const int fade = std::min(static_cast<int>(std::lround(0.002 * dstRate)), dstLen / 16);
    for (int i = 0; i < fade; ++i) {
        const float w = static_cast<float>(i) / static_cast<float>(std::max(1, fade));
        buf.left[static_cast<std::size_t>(i)] *= w;
        buf.right[static_cast<std::size_t>(i)] *= w;
        const auto tail = static_cast<std::size_t>(dstLen - 1 - i);
        buf.left[tail] *= w;
        buf.right[tail] *= w;
    }

    buf.length = dstLen;
    buf.sampleRate = dstRate;
    // Automatic YIN fundamental pitch detection so imported stems play in tune chromatically!
    buf.rootMidiNote = PrintBuffer::detectPitchMidi(buf.left.data(), buf.right.data(), dstLen, dstRate, 29);
    buf.generation = 2;

    auto stem = file.getFileNameWithoutExtension();
    if (stem.length() > 14)
        stem = stem.substring(0, 13) + juce::String::fromUTF8("\xe2\x80\xa6");
    buf.label = "EXT \xc2\xb7 " + stem.toStdString() + " \xc2\xb7 " + hba::core::midiNoteName(buf.rootMidiNote, false);
    buf.finalize();
    return buf;
}

constexpr std::size_t kFrameBytes = 2 * sizeof(float);

void writeAudio(juce::ValueTree& tree, const PrintBuffer& print) {
    juce::MemoryOutputStream pcm(static_cast<std::size_t>(print.length) * kFrameBytes);
    for (std::size_t i = 0; i < static_cast<std::size_t>(print.length); ++i) {
        pcm.writeFloat(print.left[i]);
        pcm.writeFloat(print.right[i]);
    }
    tree.setProperty("pcm", pcm.getMemoryBlock(), nullptr);
    tree.setProperty("rate", print.sampleRate, nullptr);
    tree.setProperty("root", print.rootMidiNote, nullptr);
    tree.setProperty("generation", print.generation, nullptr);
    tree.setProperty("label", juce::String(print.label), nullptr);
}

PrintHandle readAudio(const juce::ValueTree& tree) {
    const auto* pcm = tree["pcm"].getBinaryData();
    if (pcm == nullptr || pcm->getSize() % kFrameBytes != 0 || pcm->getSize() <= 64 * kFrameBytes ||
        pcm->getSize() > PrintBuffer::kMaxPrintSamples * kFrameBytes || !tree.hasProperty("root") ||
        !tree.hasProperty("generation") || !tree.hasProperty("rate"))
        return nullptr;
    auto print = std::make_shared<PrintBuffer>();
    print->rootMidiNote = tree["root"];
    print->generation = tree["generation"];
    print->sampleRate = tree["rate"];
    if (print->rootMidiNote < 0 || print->rootMidiNote > 127 || print->generation < 2 ||
        print->generation == std::numeric_limits<int>::max() || !std::isfinite(print->sampleRate) ||
        print->sampleRate < 8000.0 || print->sampleRate > 384000.0)
        return nullptr;
    print->label = tree["label"].toString().toStdString();
    const auto frames = pcm->getSize() / kFrameBytes;
    print->length = static_cast<int>(frames);
    print->left.resize(frames);
    print->right.resize(frames);
    juce::MemoryInputStream input(*pcm, false);
    for (std::size_t i = 0; i < frames; ++i) {
        print->left[i] = input.readFloat();
        print->right[i] = input.readFloat();
        if (!std::isfinite(print->left[i]) || !std::isfinite(print->right[i]))
            return nullptr;
    }
    print->finalize(); // the peaks and the octave levels
    return print;
}

void writeRecipe(juce::ValueTree& tree, const PrintRecipe& recipe) {
    tree.setProperty("patch", juce::String::fromUTF8(serialisePatch(recipe).c_str()), nullptr);
    tree.setProperty("rate", recipe.sampleRate, nullptr);
    tree.setProperty("bpm", recipe.bpm, nullptr);
    tree.setProperty("root", recipe.root, nullptr);
}

void writeWave(juce::ValueTree& tree, const Peaks& peaks) {
    juce::MemoryOutputStream wave;
    for (const float peak : peaks)
        wave.writeFloat(peak);
    tree.setProperty("wave", wave.getMemoryBlock(), nullptr);
}

std::shared_ptr<const PrintRecipe> readRecipe(const juce::ValueTree& tree) {
    auto patch = parsePatch(tree["patch"].toString().toStdString());
    const double rate = tree["rate"], bpm = tree["bpm"];
    if (!patch || !std::isfinite(rate) || rate < 8000.0 || rate > 384000.0 || !std::isfinite(bpm) || bpm <= 0.0 ||
        !tree.hasProperty("root"))
        return nullptr;
    return std::make_shared<const PrintRecipe>(PrintRecipe{std::move(*patch), rate, bpm, tree["root"]});
}

Peaks readWave(const juce::ValueTree& tree) {
    Peaks peaks{};
    if (const auto* wave = tree["wave"].getBinaryData(); wave != nullptr && wave->getSize() == sizeof(Peaks)) {
        juce::MemoryInputStream input(*wave, false);
        for (auto& peak : peaks)
            if (const float value = input.readFloat(); std::isfinite(value))
                peak = std::clamp(value, 0.0f, 1.0f);
    }
    return peaks;
}
} // namespace

PrintStore::PrintStore(std::function<void(const Playing&)> onPlay, std::size_t keptBytes)
    : juce::Thread("Subprint Print Worker"), onPlay_(std::move(onPlay)), keptBytes_(keptBytes) {
    startThread();
}

PrintStore::~PrintStore() {
    *alive_ = false;
    signalThreadShouldExit();
    cancelAt_.store(0, std::memory_order_release);
    wakeEvent_.signal();
    stopThread(5000);
}

bool PrintStore::Snapshot::operator==(const Snapshot& other) const {
    if (open != other.open || legacy != other.legacy)
        return false;
    const auto *a = prints.get(), *b = other.prints.get();
    for (; a != b; a = a->below.get(), b = b->below.get()) {
        if (a == nullptr || b == nullptr || a->generation != b->generation)
            return false;
        if (a->recipe && b->recipe ? *a->recipe != *b->recipe : a->sound != b->sound || a->recipe != b->recipe)
            return false;
    }
    return true;
}

const PrintStore::Print* PrintStore::at(int generation) const {
    const auto* print = current_.prints.get();
    while (print != nullptr && print->generation != generation)
        print = print->below.get();
    return print;
}

// A print of `recipe` over `below`. Where it sounds as this generation does now, it is the same sound, rendered or on
// its way; until another has sounded, it shows the wave of the one it replaces.
PrintStore::Chain PrintStore::over(Chain below, Recipe recipe) const {
    auto print = std::make_shared<Print>();
    print->generation = below ? below->generation + 1 : 2;
    print->recipe = std::move(recipe);
    print->below = std::move(below);
    print->sound = std::make_shared<Sound>();
    if (const auto* now = at(print->generation)) {
        const auto soundBelow = [](const Print& p) { return p.below ? p.below->sound : nullptr; };
        if (now->recipe && soundBelow(*now) == soundBelow(*print) &&
            printsAlike(*now->recipe, *print->recipe, kindOf(*print)))
            print->sound = now->sound;
        else
            print->sound->peaks = now->sound->peaks;
    }
    return print;
}

PrintStore::Chain PrintStore::rebuilt(const Chain& print, int generation, const Recipe& recipe) const {
    if (print->generation == generation)
        return over(print->below, recipe);
    return over(rebuilt(print->below, generation, recipe), print->recipe);
}

// `print` with every sound that is here already, so opening a session again makes nothing twice.
PrintStore::Chain PrintStore::known(const Chain& print) const {
    if (!print || !print->recipe || print->sound->audio)
        return print;
    return over(known(print->below), print->recipe);
}

PrintStore::Chain PrintStore::lowestMissing(const Chain& prints) {
    Chain job;
    for (auto print = prints; print && !print->sound->audio; print = print->below)
        job = print;
    return job;
}

PrintStore::Chain PrintStore::nextJob() {
    if (solo_)
        if (const auto* open = at(current_.open))
            if (auto job = lowestMissing(open->below))
                return job;
    if (auto job = lowestMissing(making_))
        return job;
    making_ = current_.prints;
    return lowestMissing(making_);
}

// When the worker may drop `job`: never while the chain as it stands plays it, else once an edit has come to rest.
std::int64_t PrintStore::letGoAt(const Print* job) const {
    if (job == nullptr)
        return kNever;
    for (const auto* print = current_.prints.get(); print != nullptr; print = print->below.get())
        if (print->sound == job->sound)
            return kNever;
    return editedAt_ + kRestMs;
}

void PrintStore::change(Snapshot next, bool edited) {
    current_ = std::move(next);
    if (at(current_.open) == nullptr)
        current_.open = 0;
    solo_ = solo_ && current_.open != 0;
    editedAt_ = edited ? nowMs() : 0;
    if (!edited || !lowestMissing(making_) || !lowestMissing(current_.prints))
        making_ = current_.prints;
    cancelAt_.store(letGoAt(rendering_.get()), std::memory_order_release);
    refresh();
    wakeEvent_.signal();
}

// What plays, and what the editor is told, after any change.
void PrintStore::refresh() {
    auto finished = making_ ? making_->sound->audio : nullptr;
    if (making_ && !finished)
        finished = finished_;
    Playing next{finished, nullptr, PrintKind::first};
    bool waiting = lowestMissing(current_.prints) != nullptr;
    if (const auto* open = solo_ ? at(current_.open) : nullptr) {
        if (!lowestMissing(open->below))
            next = {open->below ? open->below->sound->audio : nullptr, open->recipe, kindOf(*open)};
        else
            waiting = true;
    }
    if (next != played_) {
        onPlay_(next);
        played_ = std::move(next);
    }
    finished_ = std::move(finished);
    state_.store(waiting     ? ui::PrintState::printing
                 : finished_ ? ui::PrintState::ready
                             : ui::PrintState::idle,
                 std::memory_order_release);
    revision_.fetch_add(1, std::memory_order_release);
}

void PrintStore::trim() {
    std::erase_if(sounds_, [](const auto& sound) { return sound.expired(); });
    std::size_t bytes = 0;
    for (const auto& held : sounds_)
        if (const auto sound = held.lock(); sound && sound->audio)
            bytes += bytesOf(*sound->audio);
    const auto plays = [&](const Sound* sound) {
        for (const auto& prints : {current_.prints, making_})
            for (const auto* print = prints.get(); print != nullptr; print = print->below.get())
                if (print->sound.get() == sound)
                    return true;
        return false;
    };
    for (const auto& held : sounds_) {
        if (bytes <= keptBytes_)
            return;
        if (const auto sound = held.lock(); sound && sound->audio && !sound->pinned && !plays(sound.get())) {
            bytes -= bytesOf(*sound->audio);
            sound->audio = nullptr;
        }
    }
}

void PrintStore::run() {
    while (!threadShouldExit()) {
        const juce::ScopedLock sl(lock_);
        rendering_ = state() == ui::PrintState::failed ? nullptr : nextJob();
        if (!rendering_ || !rendering_->recipe) {
            const juce::ScopedUnlock unlock(lock_);
            wakeEvent_.wait();
            continue;
        }

        cancelAt_.store(letGoAt(rendering_.get()), std::memory_order_release);
        const auto input = rendering_->below ? rendering_->below->sound->audio : nullptr;
        const auto cancelled = [&] {
            return threadShouldExit() || nowMs() >= cancelAt_.load(std::memory_order_acquire);
        };
        const auto& sound = rendering_->sound;
        try {
            PrintBuffer print;
            {
                const juce::ScopedUnlock unlock(lock_);
                print = Engine::renderPrint(*rendering_->recipe, input.get(), cancelled);
            }
            if (print.valid()) {
                std::erase_if(sounds_, [&](const auto& held) { return held.lock() == sound; });
                sounds_.push_back(sound);
                sound->audio = std::make_shared<const PrintBuffer>(std::move(print));
                refresh();
                sound->peaks = sound->audio->peaks;
                trim();
            } else {
                making_ = current_.prints;
            }
        } catch (...) {
            sound->audio = nullptr;
            making_ = current_.prints;
            // A superseded job must not stall the edit that replaced it.
            if (const auto pending = nextJob(); pending && pending->sound == sound) {
                state_.store(ui::PrintState::failed, std::memory_order_release);
                revision_.fetch_add(1, std::memory_order_release);
            }
        }
        rendering_ = nullptr;
    }
}

PrintHandle PrintStore::playing() const {
    const juce::ScopedLock sl(lock_);
    return finished_;
}

int PrintStore::generation() const {
    const auto print = playing();
    return print ? print->generation : 0;
}

std::string PrintStore::label() const {
    const juce::ScopedLock sl(lock_);
    if (current_.prints)
        return labelOf(*current_.prints);
    if (current_.legacy.isValid())
        return !current_.legacy["SubprintPrintFile"].toString().isEmpty() ? "File unavailable" : "Stack unavailable";
    return "GEN 1 LIVE";
}

bool PrintStore::hasClearablePrint() const {
    const juce::ScopedLock sl(lock_);
    return current_.prints != nullptr || current_.legacy.isValid();
}

std::vector<ui::PrintTile> PrintStore::tiles() const {
    const juce::ScopedLock sl(lock_);
    std::vector<ui::PrintTile> tiles;
    for (const auto* print = current_.prints.get(); print != nullptr; print = print->below.get()) {
        const auto& audio = print->sound->audio;
        auto& tile = tiles.emplace_back(ui::PrintTile{.generation = print->generation,
                                                      .label = labelOf(*print),
                                                      .peaks = print->sound->peaks,
                                                      .opens = print->recipe != nullptr,
                                                      .rendering = audio == nullptr});
        if (print->recipe) {
            const auto length = printLength(*print->recipe);
            tile.samples = length.samples;
            tile.sampleRate = length.sampleRate;
        } else if (audio) {
            tile.samples = audio->length;
            tile.sampleRate = audio->sampleRate;
        }
    }
    std::reverse(tiles.begin(), tiles.end());
    // A print below a finished one is made again only when it is wanted: nothing is waiting for it.
    if (!tiles.empty() && (!tiles.back().rendering || state() == ui::PrintState::failed))
        for (auto& tile : tiles)
            tile.rendering = false;
    return tiles;
}

std::vector<PrintRecipe> PrintStore::recipes() const {
    const juce::ScopedLock sl(lock_);
    std::vector<PrintRecipe> recipes;
    for (const auto* print = current_.prints.get(); print != nullptr; print = print->below.get()) {
        if (!print->recipe)
            return {};
        recipes.push_back(*print->recipe);
    }
    std::reverse(recipes.begin(), recipes.end());
    return recipes;
}

void PrintStore::print(const PrintRecipe& recipe, bool stack) {
    const juce::ScopedLock sl(lock_);
    if (stack && !canStack())
        return;
    change({over(stack ? current_.prints : nullptr, std::make_shared<const PrintRecipe>(recipe)), {}});
}

void PrintStore::setPrints(std::span<const PrintRecipe> recipes) {
    const juce::ScopedLock sl(lock_);
    Chain prints;
    for (const auto& recipe : recipes)
        prints = over(std::move(prints), std::make_shared<const PrintRecipe>(recipe));
    change({std::move(prints), {}});
}

std::string PrintStore::loadAudioFile(const juce::File& file, double targetSampleRate) {
    std::string error;
    auto print = readAudioFile(file, targetSampleRate, error);
    if (!print.valid())
        return error;
    restore({heard(std::make_shared<const PrintBuffer>(std::move(print))), {}});
    return {};
}

void PrintStore::browseAudioFileAsync(std::function<void(const juce::File&)> onChosen) {
    chooser_ = std::make_unique<juce::FileChooser>("Load Audio into Subprint Strata",
                                                   juce::File::getSpecialLocation(juce::File::userMusicDirectory),
                                                   hba::host::audioFileWildcards());
    const auto alive = alive_;
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [alive, onChosen = std::move(onChosen)](const juce::FileChooser& fc) {
                              if (!*alive || !onChosen)
                                  return;
                              const auto file = fc.getResult();
                              if (file.existsAsFile())
                                  onChosen(file);
                          });
}

bool PrintStore::canStack() const {
    const juce::ScopedLock sl(lock_);
    return takesAnother(current_.prints);
}

bool PrintStore::canStepBack() const {
    const juce::ScopedLock sl(lock_);
    return current_.prints && current_.prints->below;
}

bool PrintStore::stepBack() {
    const juce::ScopedLock sl(lock_);
    if (!canStepBack())
        return false;
    change({current_.prints->below, {}});
    return true;
}

void PrintStore::clear() { restore({}); }

bool PrintStore::open(int generation) {
    const juce::ScopedLock sl(lock_);
    if (const auto* print = at(generation); generation != 0 && (print == nullptr || !print->recipe))
        return false;
    current_.open = generation;
    solo_ = solo_ && generation != 0;
    refresh();
    wakeEvent_.signal();
    return true;
}

int PrintStore::openGeneration() const {
    const juce::ScopedLock sl(lock_);
    return current_.open;
}

PrintStore::Recipe PrintStore::openRecipe() const {
    const juce::ScopedLock sl(lock_);
    const auto* print = at(current_.open);
    return print != nullptr ? print->recipe : nullptr;
}

void PrintStore::edit(const PrintRecipe& recipe) {
    const juce::ScopedLock sl(lock_);
    if (const auto* print = at(current_.open); print == nullptr || *print->recipe == recipe)
        return;
    auto next = current_;
    next.prints = rebuilt(current_.prints, current_.open, std::make_shared<const PrintRecipe>(recipe));
    next.savedUnmade = false;
    change(std::move(next), true);
}

void PrintStore::setSolo(bool on) {
    const juce::ScopedLock sl(lock_);
    if (const bool next = on && current_.open != 0; next != solo_) {
        solo_ = next;
        refresh();
        wakeEvent_.signal();
    }
}

bool PrintStore::isSolo() const {
    const juce::ScopedLock sl(lock_);
    return solo_;
}

PrintStore::Snapshot PrintStore::snapshot() const {
    const juce::ScopedLock sl(lock_);
    return current_;
}

void PrintStore::restore(Snapshot print) {
    const juce::ScopedLock sl(lock_);
    if (print.savedUnmade)
        print.prints = known(print.prints);
    change(std::move(print));
}

void PrintStore::recoverLegacy(Snapshot& print, const Patch& patch, double sampleRate) const {
    if (!print.legacy.isValid())
        return;
    if (const auto path = print.legacy["SubprintPrintFile"].toString(); path.isNotEmpty()) {
        if (!juce::File::isAbsolutePath(path))
            return;
        std::string error;
        if (auto found = readAudioFile(juce::File(path), sampleRate, error); found.valid())
            print = {heard(std::make_shared<const PrintBuffer>(std::move(found))), {}};
    } else if (static_cast<int>(print.legacy["SubprintPrintGen"]) == 2) {
        const int root = print.legacy.getProperty("SubprintPrintRoot", kDefaultPrintRoot);
        const double bpm = print.legacy.getProperty("SubprintPrintBpm", 172.0);
        const juce::ScopedLock sl(lock_);
        if (std::isfinite(bpm))
            print = {over(nullptr, std::make_shared<const PrintRecipe>(PrintRecipe{patch, sampleRate, bpm, root})), {}};
    }
}

// The last print's audio is what 2.2 and earlier read, and all they read. What made the prints sits inside it, so a
// session those releases save again drops both together.
void PrintStore::appendState(juce::ValueTree& session) const {
    Snapshot saved;
    std::vector<Sound> sounds; // the last print's first
    {
        const juce::ScopedLock sl(lock_);
        saved = current_;
        for (const auto* print = current_.prints.get(); print != nullptr; print = print->below.get())
            sounds.push_back(*print->sound);
    }
    if (saved.legacy.isValid())
        for (int i = 0; i < saved.legacy.getNumProperties(); ++i) {
            const auto key = saved.legacy.getPropertyName(i);
            session.setProperty(key, saved.legacy[key], nullptr);
        }
    if (!saved.prints)
        return;

    const bool made = sounds.front().audio && !saved.savedUnmade;
    juce::ValueTree chain("Prints");
    const auto* print = saved.prints.get();
    for (const auto& sound : sounds) {
        juce::ValueTree generation("Generation");
        if (print->recipe) {
            writeRecipe(generation, *print->recipe);
            if (made)
                writeWave(generation, sound.peaks);
        } else if (print != saved.prints.get()) {
            writeAudio(generation, *sound.audio);
        }
        chain.addChild(generation, 0, nullptr);
        print = print->below.get();
    }
    if (!made) {
        session.appendChild(chain, nullptr); // the prints are made when it opens
        return;
    }
    juce::ValueTree asset("Print");
    asset.setProperty("version", 1, nullptr);
    writeAudio(asset, *sounds.front().audio);
    if (saved.prints->recipe)
        asset.appendChild(chain, nullptr);
    session.appendChild(asset, nullptr);
}

PrintStore::Chain PrintStore::heard(PrintHandle audio) {
    auto print = std::make_shared<Print>();
    print->generation = audio->generation;
    print->sound = std::make_shared<Sound>(Sound{audio, audio->peaks, true});
    return print;
}

// The prints `saved` holds, the last of them heard as `audio` where the session kept it. Null unless every one can be
// made again.
PrintStore::Chain PrintStore::readChain(const juce::ValueTree& saved, const PrintHandle& audio) {
    if (saved.getNumChildren() > kMaxPresetPrints)
        return nullptr;
    Chain prints;
    for (const auto made : saved) {
        auto print = std::make_shared<Print>();
        if (auto recipe = takesAnother(prints) ? readRecipe(made) : nullptr) {
            print->generation = prints ? prints->generation + 1 : 2;
            print->recipe = std::move(recipe);
            print->sound = std::make_shared<Sound>(Sound{nullptr, readWave(made)});
            print->below = std::move(prints);
            prints = std::move(print);
        } else if (auto base = prints ? nullptr : readAudio(made)) {
            prints = heard(std::move(base));
        } else {
            return nullptr;
        }
    }
    if (prints && audio) {
        if (prints->generation != audio->generation)
            return nullptr;
        *prints->sound = {audio, audio->peaks, true};
    }
    return prints;
}

bool PrintStore::decodeState(juce::ValueTree& session, Snapshot& print) {
    const auto asset = session.getChildWithName("Print");
    const auto pending = session.getChildWithName("Prints");
    const bool hasLegacyFile =
        session.hasProperty("SubprintPrintFile") && !session["SubprintPrintFile"].toString().isEmpty();
    if (!asset.isValid() && !pending.isValid() && (hasLegacyFile || static_cast<int>(session["SubprintPrintGen"]) >= 2))
        print.legacy = juce::ValueTree("LegacyPrint");
    for (auto key : {"SubprintPrintFile", "SubprintPrintGen", "SubprintPrintRoot", "SubprintPrintBpm"}) {
        if (print.legacy.isValid() && session.hasProperty(key))
            print.legacy.setProperty(key, session[key], nullptr);
        session.removeProperty(key, nullptr);
    }

    PrintHandle audio;
    if (asset.isValid()) {
        audio = static_cast<int>(asset["version"]) == 1 ? readAudio(asset) : nullptr;
        if (!audio)
            return false;
    }
    print.prints = readChain(audio ? asset.getChildWithName("Prints") : pending, audio);
    print.savedUnmade = print.prints && !audio;
    if (!print.prints && audio)
        print.prints = heard(audio);
    session.removeChild(asset, nullptr);
    session.removeChild(pending, nullptr);
    return true;
}

bool PrintStore::waitForIdle(int timeoutMs) {
    const auto deadline = nowMs() + std::max(1, timeoutMs);
    while (state() == ui::PrintState::printing) {
        if (nowMs() >= deadline)
            return false;
        juce::Thread::sleep(5);
    }
    return true;
}

} // namespace ln
