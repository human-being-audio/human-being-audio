// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Favourites.h"
#include <hba/core/user_library.h>
#include <hba/host/directory.h>
#include <hba/host/latest_render.h>
#include <algorithm>
#include <optional>
#include <set>
#include <string>

namespace kd {
namespace {
std::string hex(const Digest& d) {
    return juce::String::toHexString(d.data(), static_cast<int>(d.size()), 0).toStdString();
}
std::optional<Digest> parse(const std::string& text) {
    if (text.size() != 64 || !juce::String(text).containsOnly("0123456789abcdef"))
        return {};
    Digest d{};
    for (std::size_t i = 0; i < d.size(); ++i)
        d[i] = static_cast<std::uint8_t>(std::stoi(text.substr(i * 2, 2), nullptr, 16));
    return d;
}
// Every entry of the file, one another version wrote included; none for no file, and nothing for one that is not a
// list of names.
std::optional<std::set<std::string>> read(const juce::File& file) {
    if (!file.exists())
        return std::set<std::string>{};
    juce::MemoryBlock bytes;
    if (file.getSize() >= 4 * 1024 * 1024 || !file.loadFileAsData(bytes))
        return {};
    const auto* text = static_cast<const char*>(bytes.getData());
    const auto root = hba::core::Json::parse(text, text + bytes.getSize(), nullptr, false);
    const auto names = hba::core::readNameList(root);
    if (!root.is_array() || names.size() != root.size())
        return {};
    return std::set<std::string>(names.begin(), names.end());
}
std::vector<Digest> starsOf(const std::set<std::string>& names) {
    std::vector<Digest> out;
    for (const auto& name : names)
        if (const auto digest = parse(name))
            out.push_back(*digest);
    std::ranges::sort(out);
    return out;
}
void put(std::vector<Digest>& sorted, const Digest& sound, bool starred) {
    const auto at = std::ranges::lower_bound(sorted, sound);
    const bool present = at != sorted.end() && *at == sound;
    if (starred && !present)
        sorted.insert(at, sound);
    else if (!starred && present)
        sorted.erase(at);
}
} // namespace

struct Favourites::Writer {
    struct Ask {};
    hba::host::LatestRender<Ask, Ask> thread;
    explicit Writer(Favourites& f)
        : thread([&f](const Ask&) {
              f.write();
              return std::shared_ptr<const Ask>{};
          }) {}
};

std::shared_ptr<Favourites> Favourites::at(const juce::File& file) {
    static std::mutex registryLock;
    static std::map<juce::String, std::weak_ptr<Favourites>> registry;
    const std::lock_guard guard(registryLock);
    std::erase_if(registry, [](const auto& entry) { return entry.second.expired(); });
    auto& slot = registry[file.getFullPathName()];
    if (auto current = slot.lock())
        return current;
    std::shared_ptr<Favourites> fresh(new Favourites(file));
    slot = fresh;
    return fresh;
}

Favourites::Favourites(juce::File file) : path(std::move(file)) {
    if (const auto names = read(path))
        sorted = starsOf(*names);
    else
        listed = false;
    writer = std::make_unique<Writer>(*this);
}

Favourites::~Favourites() {
    writer.reset();
    write();
}

bool Favourites::has(const Digest& sound) const {
    const std::lock_guard guard(lock);
    return std::ranges::binary_search(sorted, sound);
}

bool Favourites::saved() const {
    const std::lock_guard guard(lock);
    return unsaved.empty();
}

void Favourites::set(const Digest& sound, bool starred) {
    {
        const std::lock_guard guard(lock);
        if (std::ranges::binary_search(sorted, sound) == starred)
            return;
        put(sorted, sound, starred);
        unsaved[sound] = {starred, ++changes};
    }
    writer->thread.request({});
}

void Favourites::write() {
    std::map<Digest, Change> made;
    {
        const std::lock_guard guard(lock);
        made = unsaved;
    }
    if (made.empty())
        return;
    // A POSIX record lock is the process's, so a list closing here and one opened after it take turns by the mutex.
    static std::mutex local;
    const std::lock_guard one(local);
    juce::InterProcessLock others("Kindred-stars-" + juce::String::toHexString(path.getFullPathName().hashCode64()));
    if (!others.enter(2000) || hba::host::ensureDirectory(path.getParentDirectory()).failed())
        return;
    auto names = read(path);
    listed = names.has_value();
    if (!names)
        return;
    for (const auto& [sound, change] : made)
        if (change.starred)
            names->insert(hex(sound));
        else
            names->erase(hex(sound));
    juce::TemporaryFile temp(path);
    if (!temp.getFile().replaceWithText(hba::core::serialiseNameList({names->begin(), names->end()})) ||
        !temp.overwriteTargetFileWithTemporary())
        return;

    auto stars = starsOf(*names);
    const std::lock_guard guard(lock);
    for (const auto& [sound, change] : made)
        if (const auto at = unsaved.find(sound); at != unsaved.end() && at->second.revision == change.revision)
            unsaved.erase(at);
    for (const auto& [sound, change] : unsaved)
        put(stars, sound, change.starred);
    if (stars != sorted) {
        sorted = std::move(stars);
        ++changes;
    }
}
} // namespace kd
