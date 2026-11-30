// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Member-wise equality for plain parameter structs, used to store settings
// only when they change. Floats compare exactly by value (+0 equals -0); the
// settings reader never produces NaN. -Wfloat-equal is silenced only here.
#if defined(__clang__) || defined(__GNUC__)
#define LIVECUT_EXACT_EQUALITY(Type)                                                                                   \
    _Pragma("GCC diagnostic push") _Pragma("GCC diagnostic ignored \"-Wfloat-equal\"") bool operator==(const Type&)    \
        const = default;                                                                                               \
    _Pragma("GCC diagnostic pop")
#else
#define LIVECUT_EXACT_EQUALITY(Type) bool operator==(const Type&) const = default;
#endif
