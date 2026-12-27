// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/test/render_clock.h>

#include <catch2/catch_test_macros.hpp>

#include <thread>

using namespace std::chrono_literals;

#if !defined(_WIN32)
TEST_CASE("A thread's own time passes while it works and not while it waits", "[core][testing]") {
    const auto wall = [] { return std::chrono::steady_clock::now(); };
    const double before = hba::core::test::threadSeconds();
    std::this_thread::sleep_for(200ms);
    const double waited = hba::core::test::threadSeconds() - before;
    CHECK(waited < 0.1);
    const auto start = wall();
    while (hba::core::test::threadSeconds() - before - waited < 0.02 && wall() - start < 20s) {
    }
    CHECK(hba::core::test::threadSeconds() - before - waited >= 0.02);
}
#endif

TEST_CASE("A render over its budget is measured again, and one within it once", "[core][testing]") {
    int renders = 0;
    CHECK(hba::core::test::leastMs(1.0e6, [&] { ++renders; }) < 1.0e6);
    CHECK(renders == 1);
    renders = 0;
    CHECK(hba::core::test::leastMs(5.0, [&] {
              ++renders;
              std::this_thread::sleep_for(20ms);
          }) >= 20.0);
    CHECK(renders == 5);
    renders = 0;
    CHECK(hba::core::test::leastMs(1000.0, [&] {
              if (++renders == 1)
                  std::this_thread::sleep_for(1100ms);
          }) < 1000.0);
    CHECK(renders == 2);
}
