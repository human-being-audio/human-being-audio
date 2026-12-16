// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/snapshot_main.h>

#include <hba/core/test/environment.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace hba::kit {

namespace {

std::optional<float> parseDisplayScale(const std::string& text) {
    if (text.empty())
        return std::nullopt;
    char* end = nullptr;
    const float scale = std::strtof(text.c_str(), &end);
    if (end != text.c_str() + text.size() || !std::isfinite(scale) || scale < kMinDisplayScale ||
        scale > kMaxDisplayScale)
        return std::nullopt;
    return scale;
}

} // namespace

std::optional<float> takeDisplayScale(int& argc, char** argv, const std::string& tool) {
    std::optional<std::string> given;
    std::string from;
    // Every one comes off, and the last is the scale, as a command line repeated with one more option reads. Nothing
    // past argc is read: some harnesses pass a vector of arguments with no null after them.
    for (int i = 1; i < argc;) {
        if (std::string(argv[i]) != kDisplayScaleOption) {
            ++i;
            continue;
        }
        if (i + 1 >= argc) {
            std::fprintf(stderr, "%s: %s needs a scale\n", tool.c_str(), kDisplayScaleOption);
            return std::nullopt;
        }
        given = argv[i + 1];
        from = kDisplayScaleOption;
        for (int j = i; j + 2 < argc; ++j)
            argv[j] = argv[j + 2];
        argc -= 2;
        argv[argc] = nullptr;
    }
    if (!given) {
        given = hba::core::test::environment(kDisplayScaleVariable);
        from = kDisplayScaleVariable;
    }
    if (!given)
        return 1.0f;
    const auto scale = parseDisplayScale(*given);
    if (!scale)
        std::fprintf(stderr,
                     "%s: %s wants a display's scale from %g to %g (2 draws as a Retina display does), not '%s'\n",
                     tool.c_str(), from.c_str(), static_cast<double>(kMinDisplayScale),
                     static_cast<double>(kMaxDisplayScale), given->c_str());
    return scale;
}

} // namespace hba::kit
