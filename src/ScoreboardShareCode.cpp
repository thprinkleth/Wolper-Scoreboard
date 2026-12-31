#include "ScoreboardShareCode.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

#include "src/Settings/ShareCode.h"

namespace {
    using namespace ScoreboardProduct;

    constexpr std::string_view kPrefix = "WOLPER-SB-";
    constexpr std::size_t kMaxInputLength = 256;
    constexpr std::uint8_t kFormatV1 = 1;
    constexpr std::uint8_t kFormatV2 = 2;
    constexpr std::uint8_t kFormatV3 = 3;
    constexpr std::uint8_t kFormatV4 = 4;
    constexpr std::uint8_t kFormatV5 = 5;
    constexpr std::uint8_t kFormatV6 = 6;
    constexpr std::uint8_t kFormatV7 = 7;
    constexpr std::uint8_t kFormatV8 = 8;
    constexpr std::uint8_t kFormatV9 = 9;
    constexpr std::uint8_t kFormatV10 = 10;
    // Codes before version 9 have no Rank column, before version 10 no hit rate and headshots.
    constexpr int kColumnCountBeforeV9 = 12;
    constexpr int kColumnCountBeforeV10 = 13;
    // Column shades travel in whole percent, offset by 100 so they are never negative.
    constexpr int kShadeUnits = 200;
    // Column widths travel in 2 px steps.
    constexpr float kColumnWidthStep = 2.0f;
    constexpr std::size_t kBodySizeV1 = 39;
    constexpr std::size_t kBodySizeV3 = 41;

    class BitWriter {
    public:
        void Write(const std::uint32_t value, const int bits) {
            for (int bit = bits - 1; bit >= 0; --bit) {
                if (m_bits % 8 == 0) m_bytes.push_back(0);
                if ((value >> bit) & 1u) m_bytes.back() |= static_cast<std::uint8_t>(0x80u >> (m_bits % 8));
                ++m_bits;
            }
        }

        void WriteQuantized(const float value, const float minVal, const float maxVal, const float scale, const int bits) {
            const float clamped = std::clamp(value, minVal, maxVal);
            const auto encoded = static_cast<std::uint32_t>(std::lround((clamped - minVal) * scale));
            Write(encoded, bits);
        }

        void WriteRgb(const float (&rgb)[3]) {
            for (int i = 0; i < 3; ++i) {
                Write(static_cast<std::uint32_t>(std::lround(std::clamp(rgb[i], 0.0f, 1.0f) * 255.0f)), 8);
            }
        }

        void PadToByte() {
            while (m_bits % 8 != 0)
                Write(0, 1);
        }

        const std::vector<std::uint8_t>& Bytes() const {
            return m_bytes;
        }

    private:
        std::vector<std::uint8_t> m_bytes;
        std::size_t m_bits = 0;
    };

    class BitReader {
    public:
        BitReader(const std::uint8_t* data, const std::size_t size) : m_data(data), m_size(size) {}

        std::uint32_t Read(const int bits) {
            std::uint32_t value = 0;
            for (int bit = 0; bit < bits; ++bit) {
                const std::size_t index = m_bits / 8;
                const bool set = index < m_size && (m_data[index] & (0x80u >> (m_bits % 8)));
                value = (value << 1) | (set ? 1u : 0u);
                ++m_bits;
            }
            return value;
        }

        float ReadQuantized(const float minVal, const int maxUnits, const float scale, const int bits, bool& ok) {
            const std::uint32_t raw = Read(bits);
            if (raw > static_cast<std::uint32_t>(maxUnits)) ok = false;
            return minVal + static_cast<float>(std::min(raw, static_cast<std::uint32_t>(maxUnits))) / scale;
        }

        void ReadRgb(float (&rgb)[3]) {
            for (int i = 0; i < 3; ++i) {
                rgb[i] = static_cast<float>(Read(8)) / 255.0f;
            }
        }

        // Only the zero bits that pad the last byte are left.
        bool AtPaddedEnd() {
            if (m_bits > m_size * 8 || m_size * 8 - m_bits >= 8) return false;
            while (m_bits < m_size * 8) {
                if (Read(1)) return false;
            }
            return true;
        }

    private:
        const std::uint8_t* m_data;
        std::size_t m_size;
        std::size_t m_bits = 0;
    };

    void WriteColumns(BitWriter& writer, const StatColumnList& columns) {
        for (const StatColumnConfig& col : columns) {
            writer.Write(static_cast<std::uint32_t>(col.id), 4);
            writer.Write(col.visible ? 1u : 0u, 1);
            const auto width = static_cast<std::uint32_t>(std::lround(std::clamp(col.width, 0.0f, MaximumColumnWidth) / kColumnWidthStep));
            writer.Write(width > 0 ? 1u : 0u, 1);
            if (width > 0) writer.Write(width, 8);
        }
    }

    // Version 1 codes left out the player column, which leads every list; widths
    // came with version 5.
    bool ReadColumns(BitReader& reader, const int encodedCount, const bool prependPlayer, const bool withWidths, StatColumnList& columns) {
        std::array<bool, StatColumnCount> seen{};
        int outCount = 0;
        if (prependPlayer) {
            columns[outCount++] = {StatColumn::Player, true};
            seen[static_cast<std::size_t>(StatColumn::Player)] = true;
        }
        for (int i = 0; i < encodedCount; ++i) {
            const std::uint32_t id = reader.Read(4);
            const bool visible = reader.Read(1) != 0;
            const float width = withWidths && reader.Read(1) != 0 ? static_cast<float>(reader.Read(8)) * kColumnWidthStep : 0.0f;
            if (id >= static_cast<std::uint32_t>(StatColumnCount) || seen[id]) return false;
            seen[id] = true;
            columns[outCount++] = {static_cast<StatColumn>(id), visible || id == static_cast<std::uint32_t>(StatColumn::Player), width};
        }
        for (const StatColumnConfig& fallback : DefaultStatColumns()) {
            const std::size_t id = static_cast<std::size_t>(fallback.id);
            if (seen[id] || outCount >= StatColumnCount) continue;
            seen[id] = true;
            columns[outCount++] = fallback;
        }
        return true;
    }

    void WriteColumnShades(BitWriter& writer, const ColumnShades& shades) {
        for (const float shade : shades) {
            const long percent = std::lround(std::clamp(shade, -1.0f, 1.0f) * 100.0f);
            writer.Write(percent != 0 ? 1u : 0u, 1);
            if (percent != 0) writer.Write(static_cast<std::uint32_t>(percent + 100), 8);
        }
    }

    void ReadColumnShades(BitReader& reader, const int encodedCount, ColumnShades& shades, bool& ok) {
        for (int id = 0; id < encodedCount; ++id) {
            shades[id] = reader.Read(1) != 0 ? reader.ReadQuantized(0.0f, kShadeUnits, 100.0f, 8, ok) - 1.0f : 0.0f;
        }
    }

    void WriteTabs(BitWriter& writer, const std::vector<ScoreboardTab>& tabs) {
        writer.Write(static_cast<std::uint32_t>(tabs.size() - 1), 3);
        for (const ScoreboardTab& tab : tabs) {
            const std::size_t length = std::strlen(tab.name);
            writer.Write(static_cast<std::uint32_t>(length), 4);
            for (std::size_t i = 0; i < length; ++i)
                writer.Write(static_cast<unsigned char>(tab.name[i]), 8);
            WriteColumns(writer, tab.columns);
        }
    }

    bool ReadTabs(BitReader& reader, const int encodedCount, const bool withWidths, std::vector<ScoreboardTab>& tabs) {
        const int count = static_cast<int>(reader.Read(3)) + 1;
        if (count > MaximumTabs) return false;
        tabs.clear();
        for (int index = 0; index < count; ++index) {
            const std::uint32_t length = reader.Read(4);
            ScoreboardTab tab;
            for (std::uint32_t i = 0; i < length; ++i)
                tab.name[i] = static_cast<char>(reader.Read(8));
            if (!ReadColumns(reader, encodedCount, false, withWidths, tab.columns)) return false;
            tabs.push_back(tab);
        }
        return true;
    }
} // namespace

namespace ScoreboardProduct::ShareCode {
    std::string Encode(const State& source) {
        BitWriter writer;
        writer.Write(kFormatV10, 8);

        writer.Write(static_cast<std::uint32_t>(source.scaleMode), 1);
        writer.WriteQuantized(source.customScale, MinimumScale, MaximumScale, 100.0f, 7);
        writer.WriteQuantized(source.widthScale, MinimumWidthScale, MaximumWidthScale, 100.0f, 6);
        writer.Write(static_cast<std::uint32_t>(source.rowDensity), 2);
        writer.WriteQuantized(source.cornerRounding, 0.0f, MaximumCornerRounding, 1.0f, 5);
        writer.WriteQuantized(source.opacity, MinimumOpacity, 1.0f, 100.0f, 7);
        writer.WriteQuantized(source.position.x, 0.0f, 1.0f, 1000.0f, 10);
        writer.WriteQuantized(source.position.y, 0.0f, 1.0f, 1000.0f, 10);

        writer.Write(static_cast<std::uint32_t>(source.themePreset), 2);
        writer.WriteRgb(source.colors.panelBg);
        writer.WriteRgb(source.colors.headerBg);
        writer.WriteRgb(source.colors.rowBg);
        writer.WriteRgb(source.colors.allyColor);
        writer.WriteRgb(source.colors.enemyColor);
        writer.WriteRgb(source.colors.localColor);
        writer.WriteRgb(source.colors.bestStatColor);
        writer.Write(source.colors.colorizeStats ? 1u : 0u, 1);
        writer.WriteQuantized(source.teamTint, 0.0f, 1.0f, 100.0f, 7);

        writer.Write(static_cast<std::uint32_t>(source.teamStyle), 2);
        writer.Write(static_cast<std::uint32_t>(source.muteVisibility), 2);
        writer.Write(static_cast<std::uint32_t>(source.sortMode), 3);
        writer.Write(static_cast<std::uint32_t>(source.numberStyle), 1);

        const bool flags[] = {
            source.showTeamAvgElo, source.showMatchId,    source.showPortraits,   source.showPassiveIcon, source.showPlatformIcon,   source.showPartyBadges,         source.showReportBadges,  source.showPlayerElo,  source.showLevel,     source.showWinRate,     source.showCareerKda,    source.highlightBest,
            source.showKdaRatio,   source.showKillStreak, source.showDamageTaken, source.showSelfHealing, source.hideZeroHealShield, source.showLoadoutPlaceholders, source.highlightMaxCards, source.showTeamTotals, source.showCauterize, source.allyTotalsAbove, source.enemyTotalsAbove,
        };
        for (const bool flag : flags)
            writer.Write(flag ? 1u : 0u, 1);

        WriteColumnShades(writer, source.columnShades);
        WriteTabs(writer, source.tabs);
        writer.PadToByte();

        return ConfigCode::Encode(kPrefix, writer.Bytes());
    }

    DecodeResult Decode(const std::string_view code, State& target) {
        const ConfigCode::DecodeResult raw = ConfigCode::Decode(code, kPrefix, kMaxInputLength, "This is not a scoreboard code.");
        if (!raw) return {false, raw.error};
        BitReader reader(raw.bytes.data(), raw.bytes.size());
        const std::uint32_t format = reader.Read(8);
        if (format < kFormatV1 || format > kFormatV10) return {false, "This scoreboard code was made by a newer version."};
        const int columnCount = format >= kFormatV10 ? StatColumnCount : (format == kFormatV9 ? kColumnCountBeforeV10 : kColumnCountBeforeV9);
        // Codes from version 4 on grow with their tabs; AtPaddedEnd checks their
        // length.
        const bool hasTabs = format >= kFormatV4;
        const std::size_t fixedSize = format == kFormatV3 ? kBodySizeV3 : kBodySizeV1;
        if (!hasTabs && raw.bytes.size() != fixedSize) return {false, "This scoreboard code is damaged or incomplete."};

        struct DecodedLayout {
            ScaleMode scaleMode = ScaleMode::Auto;
            float customScale = DefaultCustomScale;
            float widthScale = DefaultWidthScale;
            RowDensity rowDensity = RowDensity::Standard;
            float cornerRounding = DefaultCornerRounding;
            float opacity = DefaultOpacity;
            OverlayPlacement::Spot position;
            ThemePreset themePreset = ThemePreset::TempestStats;
            ColorPalette colors;
            float teamTint = 0.0f;
            ColumnShades columnShades{};
            TeamStyle teamStyle = TeamStyle::SideRail;
            MuteVisibility muteVisibility = MuteVisibility::OnHover;
            SortMode sortMode = DefaultSortMode;
            NumberStyle numberStyle = NumberStyle::Thousands;
            bool showTeamAvgElo = true;
            bool showTeamTotals = false;
            bool allyTotalsAbove = false;
            bool enemyTotalsAbove = false;
            bool showMatchId = true;
            bool showCauterize = false;
            bool showPortraits = DefaultShowPortraits;
            bool showPassiveIcon = true;
            bool showPlatformIcon = true;
            bool showPartyBadges = true;
            bool showReportBadges = true;
            bool showPlayerElo = true;
            bool showLevel = true;
            bool showWinRate = true;
            bool showCareerKda = true;
            bool highlightBest = true;
            bool showKdaRatio = true;
            bool showKillStreak = true;
            bool showDamageTaken = false;
            bool showSelfHealing = false;
            bool hideZeroHealShield = false;
            bool showLoadoutPlaceholders = true;
            bool highlightMaxCards = true;
            std::vector<ScoreboardTab> tabs;
        };

        DecodedLayout decoded;
        bool ok = true;

        const std::uint32_t scaleMode = reader.Read(1);
        if (scaleMode >= ScaleModeCount) ok = false;
        decoded.scaleMode = static_cast<ScaleMode>(std::min(scaleMode, static_cast<std::uint32_t>(ScaleModeCount - 1)));
        decoded.customScale = reader.ReadQuantized(MinimumScale, 100, 100.0f, 7, ok);
        decoded.widthScale = reader.ReadQuantized(MinimumWidthScale, 55, 100.0f, 6, ok);

        const std::uint32_t density = reader.Read(2);
        if (density >= RowDensityCount) ok = false;
        decoded.rowDensity = static_cast<RowDensity>(std::min(density, static_cast<std::uint32_t>(RowDensityCount - 1)));

        decoded.cornerRounding = reader.ReadQuantized(0.0f, 18, 1.0f, 5, ok);
        decoded.opacity = reader.ReadQuantized(MinimumOpacity, 65, 100.0f, 7, ok);
        decoded.position.x = reader.ReadQuantized(0.0f, 1000, 1000.0f, 10, ok);
        decoded.position.y = reader.ReadQuantized(0.0f, 1000, 1000.0f, 10, ok);

        const std::uint32_t preset = reader.Read(2);
        if (preset >= ThemePresetCount) ok = false;
        decoded.themePreset = static_cast<ThemePreset>(std::min(preset, static_cast<std::uint32_t>(ThemePresetCount - 1)));
        reader.ReadRgb(decoded.colors.panelBg);
        reader.ReadRgb(decoded.colors.headerBg);
        reader.ReadRgb(decoded.colors.rowBg);
        reader.ReadRgb(decoded.colors.allyColor);
        reader.ReadRgb(decoded.colors.enemyColor);
        reader.ReadRgb(decoded.colors.localColor);
        reader.ReadRgb(decoded.colors.bestStatColor);
        decoded.colors.colorizeStats = reader.Read(1) != 0;
        decoded.teamTint = reader.ReadQuantized(0.0f, 100, 100.0f, 7, ok);

        const std::uint32_t teamStyle = reader.Read(2);
        if (teamStyle >= TeamStyleCount) ok = false;
        decoded.teamStyle = static_cast<TeamStyle>(std::min(teamStyle, static_cast<std::uint32_t>(TeamStyleCount - 1)));

        const std::uint32_t muteVis = reader.Read(2);
        if (muteVis >= MuteVisibilityCount) ok = false;
        decoded.muteVisibility = static_cast<MuteVisibility>(std::min(muteVis, static_cast<std::uint32_t>(MuteVisibilityCount - 1)));

        const std::uint32_t sortMode = reader.Read(3);
        if (sortMode >= SortModeCount) ok = false;
        decoded.sortMode = static_cast<SortMode>(std::min(sortMode, static_cast<std::uint32_t>(SortModeCount - 1)));

        const std::uint32_t numStyle = reader.Read(1);
        if (numStyle >= NumberStyleCount) ok = false;
        decoded.numberStyle = static_cast<NumberStyle>(std::min(numStyle, static_cast<std::uint32_t>(NumberStyleCount - 1)));

        decoded.showTeamAvgElo = reader.Read(1) != 0;
        decoded.showMatchId = reader.Read(1) != 0;
        decoded.showPortraits = reader.Read(1) != 0;
        decoded.showPassiveIcon = reader.Read(1) != 0;
        decoded.showPlatformIcon = reader.Read(1) != 0;
        decoded.showPartyBadges = reader.Read(1) != 0;
        decoded.showReportBadges = reader.Read(1) != 0;
        decoded.showPlayerElo = reader.Read(1) != 0;
        decoded.showLevel = reader.Read(1) != 0;
        decoded.showWinRate = reader.Read(1) != 0;
        decoded.showCareerKda = reader.Read(1) != 0;
        decoded.highlightBest = reader.Read(1) != 0;
        decoded.showKdaRatio = reader.Read(1) != 0;
        decoded.showKillStreak = reader.Read(1) != 0;
        decoded.showDamageTaken = reader.Read(1) != 0;
        decoded.showSelfHealing = reader.Read(1) != 0;
        decoded.hideZeroHealShield = reader.Read(1) != 0;
        decoded.showLoadoutPlaceholders = reader.Read(1) != 0;
        decoded.highlightMaxCards = reader.Read(1) != 0;
        if (format >= kFormatV6) {
            decoded.showTeamTotals = reader.Read(1) != 0;
            decoded.showCauterize = reader.Read(1) != 0;
        }
        if (format >= kFormatV7) {
            decoded.allyTotalsAbove = reader.Read(1) != 0;
            decoded.enemyTotalsAbove = reader.Read(1) != 0;
        }
        if (format >= kFormatV8) ReadColumnShades(reader, columnCount, decoded.columnShades, ok);

        if (hasTabs) {
            if (!ReadTabs(reader, columnCount, format >= kFormatV5, decoded.tabs)) ok = false;
        } else {
            // Earlier codes hold one column list.
            const int encodedCount = format == kFormatV1 ? 9 : (format == kFormatV2 ? 10 : columnCount);
            StatColumnList stats = DefaultStatColumns();
            if (ReadColumns(reader, encodedCount, format == kFormatV1, false, stats)) {
                decoded.tabs = TabsFromStatsColumns(stats);
            } else {
                ok = false;
            }
        }

        if (!ok || !reader.AtPaddedEnd()) return {false, "This scoreboard code is invalid."};

        target.scaleMode = decoded.scaleMode;
        target.customScale = decoded.customScale;
        target.widthScale = decoded.widthScale;
        target.rowDensity = decoded.rowDensity;
        target.cornerRounding = decoded.cornerRounding;
        target.opacity = decoded.opacity;
        target.position = decoded.position;
        target.themePreset = decoded.themePreset;
        target.colors = decoded.colors;
        target.teamTint = decoded.teamTint;
        target.columnShades = decoded.columnShades;
        target.teamStyle = decoded.teamStyle;
        target.muteVisibility = decoded.muteVisibility;
        target.sortMode = decoded.sortMode;
        target.numberStyle = decoded.numberStyle;
        target.showTeamAvgElo = decoded.showTeamAvgElo;
        target.showTeamTotals = decoded.showTeamTotals;
        target.allyTotalsAbove = decoded.allyTotalsAbove;
        target.enemyTotalsAbove = decoded.enemyTotalsAbove;
        target.showMatchId = decoded.showMatchId;
        target.showCauterize = decoded.showCauterize;
        target.showPortraits = decoded.showPortraits;
        target.showPassiveIcon = decoded.showPassiveIcon;
        target.showPlatformIcon = decoded.showPlatformIcon;
        target.showPartyBadges = decoded.showPartyBadges;
        target.showReportBadges = decoded.showReportBadges;
        target.showPlayerElo = decoded.showPlayerElo;
        target.showLevel = decoded.showLevel;
        target.showWinRate = decoded.showWinRate;
        target.showCareerKda = decoded.showCareerKda;
        target.highlightBest = decoded.highlightBest;
        target.showKdaRatio = decoded.showKdaRatio;
        target.showKillStreak = decoded.showKillStreak;
        target.showDamageTaken = decoded.showDamageTaken;
        target.showSelfHealing = decoded.showSelfHealing;
        target.hideZeroHealShield = decoded.hideZeroHealShield;
        target.showLoadoutPlaceholders = decoded.showLoadoutPlaceholders;
        target.highlightMaxCards = decoded.highlightMaxCards;
        target.tabs = std::move(decoded.tabs);
        return {true, nullptr};
    }
} // namespace ScoreboardProduct::ShareCode
