// SPDX-License-Identifier: AGPL-3.0-or-later
// PF_NONBLOCKING marks a function as real-time safe. It is the studio's HBA_NONBLOCKING ([[clang::nonblocking]]
// with clang), and pf_engine is built with -Werror=function-effects, so the compiler proves that nothing reachable
// from Engine::process allocates, locks, throws or makes a system call.
#pragma once

#include <hba/dsp/nonblocking.h>

#define PF_NONBLOCKING HBA_NONBLOCKING
