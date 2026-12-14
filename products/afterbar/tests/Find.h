// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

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
} // namespace afterbar::test
