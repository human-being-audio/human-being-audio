// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace afterbar::test {
// A component by ID among root's children, or inside one that has no ID of its own: a sheet in the sheet frame or a
// zone of the editor, which only lay controls out.
inline juce::Component* byId(juce::Component& root, const juce::String& id) {
    if (auto* c = root.findChildWithID(id))
        return c;
    for (auto* child : root.getChildren())
        if (child->getComponentID().isEmpty())
            if (auto* c = byId(*child, id))
                return c;
    return nullptr;
}
// The components a player meets in root: its children, with those inside a part that has no ID in its place.
inline std::vector<juce::Component*> controls(juce::Component& root) {
    std::vector<juce::Component*> all;
    for (auto* child : root.getChildren())
        if (child->getComponentID().isEmpty() && child->getNumChildComponents() > 0)
            for (auto* c : controls(*child))
                all.push_back(c);
        else
            all.push_back(child);
    return all;
}
// Where a component is drawn in root, through the parts and the scale between them.
inline juce::Rectangle<int> drawn(juce::Component& root, juce::Component& c) {
    return root.getLocalArea(&c, c.getLocalBounds());
}
} // namespace afterbar::test
