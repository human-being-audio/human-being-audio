// SPDX-License-Identifier: GPL-3.0-or-later
// FNV-1a, 64-bit, over exact bytes: a cache key equal only when what it was fed is the same bit for bit (a float
// by its bits, so -0 and 0 differ). Not for anything kept on disk without its own version: a key from here may
// change with what a product feeds it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

namespace hba::core {

class Fnv1a {
  public:
    static constexpr std::uint64_t kOffset = 14695981039346656037ull;
    static constexpr std::uint64_t kPrime = 1099511628211ull;

    Fnv1a& bytes(const void* data, std::size_t size) noexcept {
        const auto* b = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < size; ++i)
            value_ = (value_ ^ b[i]) * kPrime;
        return *this;
    }
    // A number or enum by its bytes in memory. Structs go through bytes(), field by field where they have padding.
    template <class T>
        requires std::is_arithmetic_v<T> || std::is_enum_v<T>
    Fnv1a& add(T v) noexcept {
        return bytes(&v, sizeof v);
    }
    // Text, then its length, so "ab" then "c" differs from "a" then "bc".
    Fnv1a& add(std::string_view text) noexcept {
        bytes(text.data(), text.size());
        return add(text.size());
    }
    // The same as add(), so a picture's key reads key(a)(b)(c).
    template <class T> Fnv1a& operator()(const T& v) noexcept { return add(v); }

    constexpr std::uint64_t value() const noexcept { return value_; }

  private:
    std::uint64_t value_ = kOffset;
};

} // namespace hba::core
