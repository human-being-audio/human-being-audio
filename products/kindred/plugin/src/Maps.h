// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Library.h"
#include <optional>

namespace kd {
struct Asset {
    juce::String relative;
    Clip clip;
    Digest block{};
    int slot{};
};
struct Source {
    std::vector<Asset> files;
    std::vector<juce::String> issues;
    std::size_t hits{};
    std::int64_t bytes{};
};
struct MapInfo {
    juce::String id, name;
    std::vector<juce::File> roots;
    juce::String revision{};
    std::size_t count{};
};
// The map's own entry is unreadable, and with it which folders it held: no rebuild can mend it.
struct DamagedEntry : std::runtime_error {
    using std::runtime_error::runtime_error;
};
// The name of a map made from `folder` beside the maps in `all`: the folder's, then with the folder above, then
// numbered.
juce::String mapName(const juce::File& folder, const std::vector<MapInfo>& all);
enum class Update { cached, refresh, rebuild };
class Maps {
  public:
    static juce::File directory();
    explicit Maps(juce::File home = directory()) : base(std::move(home)) {}
    std::optional<Source> ingest(const juce::File& root, const Cancel&, const Progress&,
                                 Update = Update::refresh) const;
    juce::File baseDirectory() const { return base; }
    std::vector<MapInfo> list() const;
    MapInfo info(const juce::String& id) const;
    void rename(const juce::String& id, juce::String name) const;
    void remove(const juce::String& id) const;
    // A new map with no name takes its first folder's, by mapName.
    std::shared_ptr<Library> build(MapInfo map, const Cancel&, const Progress&, Update = Update::cached) const;
    std::shared_ptr<Library> open(const juce::String& id, const Cancel& = {}) const;
    std::shared_ptr<Library> qualify(const juce::String& id, const Cancel& = {}, const Progress& = {}) const;
    Source source(const juce::File&) const;

  private:
    juce::File base;
};
} // namespace kd
