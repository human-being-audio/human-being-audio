// SPDX-License-Identifier: GPL-3.0-or-later
// hba_realtime_suite builds this into every product's suite. Were RealtimeSanitizer not watching, with the mark empty,
// the flag missing or nested_watch.cpp losing count, every other test there would pass and check nothing.
#include <hba/dsp/nonblocking.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <sys/wait.h>
#include <unistd.h>

namespace {
void* volatile kept = nullptr;

[[gnu::noinline]] void block() {
    kept = std::malloc(16);
    std::free(kept);
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wfunction-effects" // the calls the sanitizer is to stop
[[gnu::noinline]] void returns() noexcept HBA_NONBLOCKING { kept = nullptr; }
[[gnu::noinline]] void blocks() noexcept HBA_NONBLOCKING { block(); }
[[gnu::noinline]] void blocksNested() noexcept HBA_NONBLOCKING {
    blocks();
    kept = nullptr;
}
[[gnu::noinline]] void blocksAfterNested() noexcept HBA_NONBLOCKING {
    returns();
    block();
}
#pragma clang diagnostic pop

void blocksOutside() {
    returns();
    block();
}

// Whether a process that plays `play` ends as it would unwatched. Its report is not this test's, so it goes nowhere.
bool passes(void (*play)()) {
    const pid_t child = fork();
    if (child == 0) {
        close(STDERR_FILENO);
        play();
        _exit(0);
    }
    REQUIRE(child > 0);
    int status = 0;
    REQUIRE(waitpid(child, &status, 0) == child);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
} // namespace

TEST_CASE("RealtimeSanitizer stops a blocking call anywhere under a nonblocking function", "[realtime]") {
    CHECK_FALSE(passes(blocks));
    CHECK_FALSE(passes(blocksNested));
    CHECK_FALSE(passes(blocksAfterNested));
    CHECK(passes(blocksOutside));
}
