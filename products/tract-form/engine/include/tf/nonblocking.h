// TF_NONBLOCKING marks a function as real-time safe. With clang it expands to
// [[clang::nonblocking]], and tf_engine is built with -Werror=function-effects,
// so the compiler proves that nothing reachable from such a function allocates,
// locks, throws or makes a system call. Other compilers see nothing.
#pragma once

#include <hba/dsp/nonblocking.h>

#define TF_NONBLOCKING HBA_NONBLOCKING
