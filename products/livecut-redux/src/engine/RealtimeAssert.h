// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// assert() for audio-thread code. A failed assert() formats and prints a message
// (__assert_rtn and friends), which no [[clang::nonblocking]] function may call, so
// debug builds trap instead. Like assert(), it compiles out under NDEBUG.
#ifdef NDEBUG
#define LC_ASSERT(condition) static_cast<void>(0)
#else
#define LC_ASSERT(condition) ((condition) ? static_cast<void>(0) : __builtin_trap())
#endif
