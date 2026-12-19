#pragma once

#include <string>
#include <string_view>

#include "ScoreboardState.h"

namespace ScoreboardProduct::ShareCode {
    struct DecodeResult {
        bool ok = false;
        const char* error = nullptr;

        explicit operator bool() const {
            return ok && error == nullptr;
        }
    };

    // Short, versioned token for sharing scoreboard layout, columns, sizing,
    // position, and colors ("WOLPER-SB-..."). Does not affect keys or account.
    std::string Encode(const State& source);
    DecodeResult Decode(std::string_view code, State& target);
} // namespace ScoreboardProduct::ShareCode
