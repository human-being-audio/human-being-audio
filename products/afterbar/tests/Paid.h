// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <catch2/catch_test_macros.hpp>
#include <hba/core/test/environment.h>
#include <optional>
#include <string>

namespace afterbar::test {
// The key a case that sends requests to OpenAI sends them with. A name pattern selects hidden cases too, and a shell
// that exports the key has it in every run, so neither is a decision to spend: that is AFTERBAR_PAID=1.
inline std::optional<std::string> paidKey() {
    if (hba::core::test::environment("AFTERBAR_PAID") != std::optional<std::string>("1"))
        SKIP("This case sends paid requests to OpenAI. Set AFTERBAR_PAID=1 to run it.");
    return hba::core::test::environment("OPENAI_API_KEY");
}
} // namespace afterbar::test
