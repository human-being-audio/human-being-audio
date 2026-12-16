// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Design.h"
#include <hba/host/latest_render.h>

namespace kd::ui {
void drawFormation(Canvas&, Rect bounds, const ScanState&, float seconds, bool reduced);
class MapsPanel final : public juce::Component {
  public:
    explicit MapsPanel(Browser&);
    void show(std::vector<juce::File> folders = {});
    void drop(const std::vector<juce::File>& paths);
    void poll();
    void paint(Canvas&) override;
    void mouseDown(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;
    std::function<void()> onDismiss;

  private:
    enum class Task { list, rename, remove, folders };
    struct Request {
        Task task;
        Text id, title;
        std::uint64_t serial;
        std::vector<juce::File> paths;
    };
    struct Result {
        std::vector<MapInfo> maps;
        Text error;
        std::uint64_t serial{};
        bool renamed{}, checkedFolders{};
    };
    void request(Task task);
    void redraw();
    void updateProgress();
    Text note() const;
    void select(MapInfo next);
    void buttons();
    void close();
    void choose();
    void run(bool refresh);
    void addFolders(const std::vector<juce::File>& paths);
    void fillList();
    void fillSources();
    Browser& browser;
    MapInfo selected;
    std::vector<MapInfo> saved;
    std::vector<juce::File> dropped;
    juce::Component list, sources;
    juce::Viewport left, right;
    std::vector<std::unique_ptr<Action>> rows, folders;
    Action dismiss, add, create, copy, save, open, refresh, remove, cancel, minimize;
    juce::TextEditor name;
    std::unique_ptr<juce::FileChooser> dialog;
    bool confirm{}, loading{}, pending{};
    std::uint64_t serial{};
    Text error;
    std::optional<ScanState> lastProgress;
    double began{};
    hba::host::LatestRender<Request, Result> worker;
};
} // namespace kd::ui
