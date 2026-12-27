// SPDX-License-Identifier: GPL-3.0-or-later
// RealtimeSanitizer calls its runtime on entering and leaving every nonblocking function, and asks one thing of what
// they counted: whether any is running on this thread. hba_realtime_suite links those calls through --wrap to these,
// which call the runtime where the answer changes, at the outermost function, and only count under it.
extern "C" {
void __real___rtsan_realtime_enter();
void __real___rtsan_realtime_exit();
void __wrap___rtsan_realtime_enter();
void __wrap___rtsan_realtime_exit();
}

namespace {
constinit thread_local int running = 0;
}

void __wrap___rtsan_realtime_enter() {
    if (running++ == 0)
        __real___rtsan_realtime_enter();
}

void __wrap___rtsan_realtime_exit() {
    if (--running == 0)
        __real___rtsan_realtime_exit();
}
