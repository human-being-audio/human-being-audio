// SPDX-License-Identifier: GPL-3.0-or-later
// An environment variable as a test reads it; no plug-in ships it.
#pragma once

#include <cstddef>
#include <cstdlib>
#include <optional>
#include <string>

namespace hba::core::test {

// Windows' C runtime deprecates getenv, so _dupenv_s there.
inline std::optional<std::string> environment(const char* name) {
#if defined(_WIN32)
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0 || value == nullptr)
        return std::nullopt;
    std::string out(value);
    std::free(value);
    return out;
#else
    const char* value = std::getenv(name);
    if (value == nullptr)
        return std::nullopt;
    return std::string(value);
#endif
}

} // namespace hba::core::test
