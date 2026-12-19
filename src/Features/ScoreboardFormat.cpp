#include "ScoreboardFormat.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace {
    constexpr double kMinutesPerHour = 60.0;
    constexpr double kMinutesPerDay = 24.0 * 60.0;

    bool ParseUtcTimestamp(const std::string& timestamp, std::tm& parsed) {
        int year = 0;
        int month = 0;
        int day = 0;
        int hour = 0;
        int minute = 0;
        int second = 0;
        if (std::sscanf(timestamp.c_str(), "%d-%d-%dT%d:%d:%d", &year, &month, &day, &hour, &minute, &second) != 6) {
            return false;
        }
        parsed = {};
        parsed.tm_year = year - 1900;
        parsed.tm_mon = month - 1;
        parsed.tm_mday = day;
        parsed.tm_hour = hour;
        parsed.tm_min = minute;
        parsed.tm_sec = second;
        return true;
    }
} // namespace

namespace ScoreboardFormat {
    Text Integer(int value) {
        Text text;
        std::snprintf(text.value, sizeof(text.value), "%d", value);
        return text;
    }

    Text Thousands(long long value) {
        char digits[32];
        const auto converted = std::to_chars(digits, digits + sizeof(digits), std::max(0LL, value));

        Text text;
        if (converted.ec != std::errc{}) return text;

        const size_t digitCount = static_cast<size_t>(converted.ptr - digits);
        size_t out = 0;
        for (size_t index = 0; index < digitCount; ++index) {
            if (index != 0 && (digitCount - index) % 3 == 0) {
                text.value[out++] = ',';
            }
            text.value[out++] = digits[index];
        }
        text.value[out] = '\0';
        return text;
    }

    Text Compact(long long value) {
        value = std::max(0LL, value);
        Text text;
        if (value >= 1000000) {
            std::snprintf(text.value, sizeof(text.value), "%.1fM", static_cast<double>(value) / 1000000.0);
        } else if (value >= 1000) {
            std::snprintf(text.value, sizeof(text.value), "%.1fk", static_cast<double>(value) / 1000.0);
        } else {
            std::snprintf(text.value, sizeof(text.value), "%lld", value);
        }
        return text;
    }

    Text Duration(int seconds) {
        seconds = std::max(0, seconds);
        Text text;
        std::snprintf(text.value, sizeof(text.value), "%d:%02d", seconds / 60, seconds % 60);
        return text;
    }

    Text WinRate(int wins, int losses) {
        const int played = std::max(0, wins) + std::max(0, losses);
        Text text;
        if (played == 0) {
            std::snprintf(text.value, sizeof(text.value), "--");
        } else {
            std::snprintf(text.value, sizeof(text.value), "%.1f%%", static_cast<float>(std::max(0, wins)) * 100.0f / static_cast<float>(played));
        }
        return text;
    }

    double KdaRatio(int kills, int deaths, int assists) {
        return (std::max(0, kills) + std::max(0, assists) * 0.5) / std::max(1, deaths);
    }

    std::string RelativeTime(const std::string& timestamp) {
        std::tm updated{};
        if (!ParseUtcTimestamp(timestamp, updated)) return "--";

        const std::time_t updatedAt = _mkgmtime64(&updated);
        const std::time_t now = std::time(nullptr);
        if (updatedAt == static_cast<std::time_t>(-1) || now == static_cast<std::time_t>(-1)) return "--";

        const double minutes = std::max(0.0, std::difftime(now, updatedAt) / 60.0);
        if (minutes <= 5.0) return "just now";

        double elapsed = minutes;
        const char* unit = "minutes";
        if (minutes > kMinutesPerDay) {
            elapsed = minutes / kMinutesPerDay;
            unit = "days";
        } else if (minutes > kMinutesPerHour) {
            elapsed = minutes / kMinutesPerHour;
            unit = "hours";
        }

        char result[48];
        std::snprintf(result, sizeof(result), "%.1f %s ago", elapsed, unit);
        std::replace(result, result + std::strlen(result), '.', ',');
        return result;
    }

    std::string Utf8(const wchar_t* text, const char* fallback) {
        if (!text || !*text) return fallback;
        const int bytes = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
        if (bytes <= 1) return fallback;
        std::string result(static_cast<size_t>(bytes), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), bytes, nullptr, nullptr);
        result.pop_back();
        return result;
    }
} // namespace ScoreboardFormat
