// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Favourites.h"
#include <hba/core/user_library.h>
#include <hba/host/latest_render.h>
#include <algorithm>
#include <map>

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
struct Save {
    std::vector<std::string> names;
    std::uint64_t revision{};
};
struct Saved {
    std::uint64_t revision{};
};
bool write(const juce::File& file, const std::vector<std::string>& names) {
    if (!file.getParentDirectory().createDirectory().wasOk())
        return false;
    juce::TemporaryFile temp(file);
    return temp.getFile().replaceWithText(hba::core::serialiseNameList(names)) &&
           temp.overwriteTargetFileWithTemporary();
}
} // namespace

struct Favourites::Writer {
    Favourites& owner;
    hba::host::LatestRender<Save, Saved> thread;
    explicit Writer(Favourites& f)
        : owner(f), thread([this](const Save& job) -> std::shared_ptr<const Saved> {
              if (!write(owner.path, job.names))
                  return {};
              auto seen = owner.written.load();
              while (seen < job.revision && !owner.written.compare_exchange_weak(seen, job.revision)) {
              }
              return std::make_shared<Saved>(Saved{job.revision});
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
    if (path.getSize() < 4 * 1024 * 1024)
        for (const auto& name : hba::core::parseNameList(path.loadFileAsString().toStdString()))
            if (const auto digest = parse(name))
                sorted.push_back(*digest);
    std::ranges::sort(sorted);
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    writer = std::make_unique<Writer>(*this);
}

Favourites::~Favourites() {
    writer.reset();
    if (!saved()) {
        std::vector<std::string> names;
        for (const auto& d : sorted)
            names.push_back(hex(d));
        write(path, names);
    }
}

bool Favourites::has(const Digest& sound) const {
    const std::lock_guard guard(lock);
    return std::ranges::binary_search(sorted, sound);
}

void Favourites::set(const Digest& sound, bool starred) {
    Save job;
    {
        const std::lock_guard guard(lock);
        const auto at = std::ranges::lower_bound(sorted, sound);
        const bool present = at != sorted.end() && *at == sound;
        if (present == starred)
            return;
        if (starred)
            sorted.insert(at, sound);
        else
            sorted.erase(at);
        job.revision = ++changes;
        job.names.reserve(sorted.size());
        for (const auto& d : sorted)
            job.names.push_back(hex(d));
    }
    writer->thread.request(std::move(job));
}
} // namespace kd
