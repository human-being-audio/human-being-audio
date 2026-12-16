// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Rail.h"

namespace kd::ui {
// The rail's Results and Starred pages: every sound the search, families and starred filter let through, in the
// chosen order. Up and Down move and audition, Return pins, Space replays, a right-click opens the sound's menu and
// a row dragged out carries its file.
class SoundList final : public juce::Component, private juce::ListBoxModel {
  public:
    SoundList(Browser& browser, Highlight& state);
    ~SoundList() override;
    // Which list it shows: the results or the starred among them.
    void showStarred(bool starred);
    bool starredPage() const { return starredOnly; }
    // Does nothing while hidden; a page shown again catches up.
    void refresh();
    void refreshPlayback(Id prior);
    void visibilityChanged() override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    Id rowSound(int row) const;
    int rowOf(Id sound) const;
    juce::ListBox& box() { return list; }
    // How often the list caught up with the browser, for the test that hidden pages do no work.
    std::uint64_t updates() const { return caught; }
    std::function<void(Id)> onHover;
    static constexpr int rowHeight = 40;

  private:
    int getNumRows() override;
    void paintListBoxItem(int row, Canvas& g, int w, int h, bool selected) override;
    void selectedRowsChanged(int row) override;
    void returnKeyPressed(int row) override;
    void listBoxItemClicked(int row, const juce::MouseEvent& e) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent& e) override;
    juce::String getTooltipForRow(int row) override;
    juce::String getNameForRow(int row) override;
    const std::vector<Id>& rows() const;
    Browser& browser;
    Highlight& state;
    juce::ListBox list;
    bool starredOnly = false, syncing = false, dragged = false;
    std::uint64_t seen = ~std::uint64_t{}, caught = 0;
    int hot = -1;
    Rect starArea(int w) const;
};
} // namespace kd::ui
