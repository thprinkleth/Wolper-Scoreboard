#pragma once

#include <string>

namespace ScoreboardFormat {
    struct Text {
        char value[64] = {};

        [[nodiscard]] const char* c_str() const {
            return value;
        }
    };

    Text Integer(int value);
    // Digit-grouped, e.g. 1234567 becomes "1,234,567".
    Text Thousands(long long value);
    // Abbreviated, e.g. 1234567 becomes "1.2M".
    Text Compact(long long value);
    Text Duration(int seconds);
    // "62.5%", or "--" when nothing has been played.
    Text WinRate(int wins, int losses);

    double KdaRatio(int kills, int deaths, int assists);

    // UTF-8 of a wide string, or the fallback when it is null or empty.
    std::string Utf8(const wchar_t* text, const char* fallback);

    // Turns an ISO-8601 UTC timestamp into "just now" or "3,5 hours ago".
    std::string RelativeTime(const std::string& timestamp);
} // namespace ScoreboardFormat
