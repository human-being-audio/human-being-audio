// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <string_view>

namespace hba::ui {

struct ParameterControl {
    virtual ~ParameterControl() = default;
    virtual std::string_view parameterKey() const = 0;
    virtual std::string valueText() const = 0;
    // What it shows, 0..1 of its travel: the host parameter's own value, unless the editor shows another sound's.
    virtual float shownNormalised() const = 0;
    virtual void setFromNormalised(float value) = 0;
    // What the control does to the sound, read after its name.
    virtual std::string_view description() const { return {}; }
};

// A part of the editor a screen reader enters as a group (a deck page): its title, and a sentence on what it is for.
struct DescribedGroup {
    virtual ~DescribedGroup() = default;
    virtual std::string groupTitle() const = 0;
    virtual std::string_view groupDescription() const = 0;
};

struct ActionControl {
    virtual ~ActionControl() = default;
    virtual void activate() = 0;
};

} // namespace hba::ui
