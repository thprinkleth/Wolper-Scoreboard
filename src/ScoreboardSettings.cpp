#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "ext/json.hpp"
#include "src/Input/InputBinding.h"
#include "src/ScoreboardState.h"
#include "src/Settings/Settings.h"

namespace {
    using Json = nlohmann::json;
    using namespace ScoreboardProduct;

    template<typename T>
    void ReadValue(const Json& object, const char* key, T& value) {
        try {
            if (object.contains(key)) value = object.at(key).get<T>();
        } catch (...) {
            // A malformed entry keeps the value it already had.
        }
    }

    template<typename Enum>
    void ReadEnum(const Json& object, const char* key, Enum& value, const int count) {
        int raw = static_cast<int>(value);
        ReadValue(object, key, raw);
        value = static_cast<Enum>(std::clamp(raw, 0, count - 1));
    }

    void ReadColor(const Json& object, const char* key, float (&color)[3]) {
        if (!object.contains(key) || !object.at(key).is_array()) return;
        const Json& entry = object.at(key);
        if (entry.size() < 3) return;
        for (int channel = 0; channel < 3; ++channel) {
            try {
                const float value = entry.at(channel).get<float>();
                if (std::isfinite(value)) color[channel] = std::clamp(value, 0.0f, 1.0f);
            } catch (...) {
            }
        }
    }

    Json WriteColor(const float (&color)[3]) {
        return Json::array({color[0], color[1], color[2]});
    }

    const Json* Section(const Json& root, const char* key) {
        if (!root.contains(key) || !root.at(key).is_object()) return nullptr;
        return &root.at(key);
    }

    int ClampBinding(const int code) {
        return InputBinding::IsValidCode(code) ? code : InputBinding::Unbound;
    }

    SortMode ReadSortMode(const Json& features, const SortMode current) {
        int mode = static_cast<int>(current);
        if (features.contains("scoreboardSortMode")) {
            ReadValue(features, "scoreboardSortMode", mode);
        } else if (features.contains("scoreboardSortByPerformance")) {
            bool sortByPerformance = true;
            ReadValue(features, "scoreboardSortByPerformance", sortByPerformance);
            mode = static_cast<int>(sortByPerformance ? SortMode::Credits : SortMode::None);
        }
        return static_cast<SortMode>(std::clamp(mode, 0, SortModeCount - 1));
    }

    bool ReadColumns(const Json& object, const char* key, StatColumnList& columns) {
        if (!object.contains(key) || !object.at(key).is_array()) return false;
        const Json& list = object.at(key);
        StatColumnList loaded{};
        std::array<bool, StatColumnCount> seen{};
        int count = 0;

        for (const Json& entry : list) {
            if (!entry.is_object() || !entry.contains("id")) continue;
            try {
                const int id = entry.at("id").get<int>();
                if (id < 0 || id >= StatColumnCount || seen[id]) continue;
                bool visible = true;
                if (entry.contains("visible")) visible = entry.at("visible").get<bool>();
                if (id == static_cast<int>(StatColumn::Player)) visible = true;
                float width = 0.0f;
                if (entry.contains("width")) width = std::clamp(entry.at("width").get<float>(), 0.0f, MaximumColumnWidth);
                seen[id] = true;
                loaded[count++] = {static_cast<StatColumn>(id), visible, width};
            } catch (...) {
            }
        }

        const int playerId = static_cast<int>(StatColumn::Player);
        if (!seen[playerId] && count < StatColumnCount) {
            for (int shift = count; shift > 0; --shift) {
                loaded[shift] = loaded[shift - 1];
            }
            loaded[0] = {StatColumn::Player, true};
            seen[playerId] = true;
            ++count;
        }

        // Insert missing Cards/Items into the combat columns region when upgrading older configs.
        const auto insertCombatSlot = [&](const StatColumn col) {
            const int id = static_cast<int>(col);
            if (seen[id] || count >= StatColumnCount) return;
            int at = count;
            for (int i = 0; i < count; ++i) {
                const StatColumn c = loaded[i].id;
                if (c == StatColumn::Damage || c == StatColumn::Shielding || c == StatColumn::Healing || c == StatColumn::Ping) {
                    at = c == StatColumn::Damage ? i + 1 : i;
                    break;
                }
            }
            for (int shift = count; shift > at; --shift) {
                loaded[shift] = loaded[shift - 1];
            }
            loaded[at] = {col, true};
            seen[id] = true;
            ++count;
        };
        insertCombatSlot(StatColumn::Cards);
        insertCombatSlot(StatColumn::Items);

        // Append any missing columns in their default order so updates never drop columns.
        for (const StatColumnConfig& fallback : DefaultStatColumns()) {
            const int id = static_cast<int>(fallback.id);
            if (seen[id] || count >= StatColumnCount) continue;
            seen[id] = true;
            loaded[count++] = fallback;
        }
        if (count != StatColumnCount) return false;
        columns = loaded;
        return true;
    }

    void ReadColumnShades(const Json& object, const char* key, ColumnShades& shades) {
        if (!object.contains(key) || !object.at(key).is_array()) return;
        const Json& list = object.at(key);
        for (std::size_t id = 0; id < shades.size() && id < list.size(); ++id) {
            try {
                const float shade = list.at(id).get<float>();
                if (std::isfinite(shade)) shades[id] = std::clamp(shade, -1.0f, 1.0f);
            } catch (...) {
            }
        }
    }

    Json WriteColumns(const StatColumnList& columns) {
        Json result = Json::array();
        for (const StatColumnConfig& column : columns) {
            Json entry = {{"id", static_cast<int>(column.id)}, {"visible", column.visible}};
            if (column.width > 0.0f) entry["width"] = column.width;
            result.push_back(std::move(entry));
        }
        return result;
    }

    // Layouts from before tabs keep one column list, which becomes Stats and Loadouts.
    void ReadTabs(const Json& features, std::vector<ScoreboardTab>& tabs) {
        if (features.contains("scoreboardTabs") && features.at("scoreboardTabs").is_array()) {
            std::vector<ScoreboardTab> loaded;
            for (const Json& entry : features.at("scoreboardTabs")) {
                if (static_cast<int>(loaded.size()) >= MaximumTabs) break;
                if (!entry.is_object()) continue;
                std::string name;
                ReadValue(entry, "name", name);
                ScoreboardTab tab = MakeTab(name, DefaultStatColumns());
                ReadColumns(entry, "columns", tab.columns);
                loaded.push_back(tab);
            }
            if (!loaded.empty()) tabs = std::move(loaded);
            return;
        }
        StatColumnList stats = DefaultStatColumns();
        if (ReadColumns(features, "scoreboardColumns", stats)) tabs = TabsFromStatsColumns(stats);
    }

    Json WriteTabs(const std::vector<ScoreboardTab>& tabs) {
        Json result = Json::array();
        for (const ScoreboardTab& tab : tabs) {
            result.push_back({{"name", tab.name}, {"columns", WriteColumns(tab.columns)}});
        }
        return result;
    }

    void Reset() {
        State& state = ScoreboardProduct::state;
        state.visible.store(false, std::memory_order_relaxed);
        state.enabled.store(DefaultEnabled, std::memory_order_relaxed);
        state.previewOnScreen.store(false, std::memory_order_relaxed);
        state.layoutStyle.store(LayoutStyle::Current, std::memory_order_relaxed);
        state.blurBehind.store(DefaultBlurBehind, std::memory_order_relaxed);
        ResetCustomization(state);
        state.toggleKey.store(DefaultToggleKey, std::memory_order_relaxed);
        state.holdKey.store(DefaultHoldKey, std::memory_order_relaxed);
        state.switchTabKey.store(DefaultSwitchTabKey, std::memory_order_relaxed);
        state.undoKey = DefaultUndoKey;
    }

    void Load(const Json& root) {
        State& state = ScoreboardProduct::state;
        bool enabled = state.enabled.load(std::memory_order_relaxed);
        int toggleKey = state.toggleKey.load(std::memory_order_relaxed);
        int holdKey = state.holdKey.load(std::memory_order_relaxed);
        int switchTabKey = state.switchTabKey.load(std::memory_order_relaxed);

        if (const Json* features = Section(root, "features")) {
            ReadValue(*features, "scoreboardEnabled", enabled);
            LayoutStyle layoutStyle = state.layoutStyle.load(std::memory_order_relaxed);
            ReadEnum(*features, "scoreboardLayoutStyle", layoutStyle, LayoutStyleCount);
            state.layoutStyle.store(layoutStyle, std::memory_order_relaxed);
            bool blurBehind = state.blurBehind.load(std::memory_order_relaxed);
            ReadValue(*features, "scoreboardBlurBehind", blurBehind);
            state.blurBehind.store(blurBehind, std::memory_order_relaxed);

            // Size & position
            ReadEnum(*features, "scoreboardScaleMode", state.scaleMode, ScaleModeCount);
            ReadValue(*features, "scoreboardCustomScale", state.customScale);
            ReadValue(*features, "scoreboardWidthScale", state.widthScale);
            ReadEnum(*features, "scoreboardRowDensity", state.rowDensity, RowDensityCount);
            ReadValue(*features, "scoreboardCornerRounding", state.cornerRounding);
            ReadValue(*features, "scoreboardOpacity", state.opacity);
            ReadValue(*features, "scoreboardPositionX", state.position.x);
            ReadValue(*features, "scoreboardPositionY", state.position.y);

            // Theme & colors
            ReadEnum(*features, "scoreboardThemePreset", state.themePreset, ThemePresetCount);
            if (state.themePreset != ThemePreset::Custom) {
                state.colors = PaletteForPreset(state.themePreset);
            }
            if (const Json* colors = Section(*features, "scoreboardColors")) {
                ReadColor(*colors, "panelBg", state.colors.panelBg);
                ReadColor(*colors, "headerBg", state.colors.headerBg);
                ReadColor(*colors, "rowBg", state.colors.rowBg);
                ReadColor(*colors, "allyColor", state.colors.allyColor);
                ReadColor(*colors, "enemyColor", state.colors.enemyColor);
                ReadColor(*colors, "localColor", state.colors.localColor);
                ReadColor(*colors, "bestStatColor", state.colors.bestStatColor);
                ReadValue(*colors, "colorizeStats", state.colors.colorizeStats);
            }
            // Saved under the name it had as a left-edge gradient.
            ReadValue(*features, "scoreboardTeamGradient", state.teamTint);
            ReadColumnShades(*features, "scoreboardColumnShades", state.columnShades);

            // Layout & chrome
            ReadEnum(*features, "scoreboardTeamStyle", state.teamStyle, TeamStyleCount);
            ReadValue(*features, "scoreboardShowTeamAvgElo", state.showTeamAvgElo);
            ReadValue(*features, "scoreboardShowTeamTotals", state.showTeamTotals);
            ReadValue(*features, "scoreboardAllyTotalsAbove", state.allyTotalsAbove);
            ReadValue(*features, "scoreboardEnemyTotalsAbove", state.enemyTotalsAbove);
            ReadValue(*features, "scoreboardShowMatchId", state.showMatchId);
            ReadValue(*features, "scoreboardShowCauterize", state.showCauterize);

            // Player cell
            ReadValue(*features, "scoreboardShowPortraits", state.showPortraits);
            ReadValue(*features, "scoreboardShowPassiveIcon", state.showPassiveIcon);
            ReadValue(*features, "scoreboardShowPlatformIcon", state.showPlatformIcon);
            ReadValue(*features, "scoreboardShowPartyBadges", state.showPartyBadges);
            ReadValue(*features, "scoreboardShowReportBadges", state.showReportBadges);
            ReadValue(*features, "scoreboardShowPlayerElo", state.showPlayerElo);
            ReadValue(*features, "scoreboardShowLevel", state.showLevel);
            ReadValue(*features, "scoreboardShowWinRate", state.showWinRate);
            ReadValue(*features, "scoreboardShowCareerKda", state.showCareerKda);
            ReadEnum(*features, "scoreboardMuteVisibility", state.muteVisibility, MuteVisibilityCount);

            int schemaVersion = 1;
            ReadValue(*features, "scoreboardSchemaVersion", schemaVersion);
            if (schemaVersion < 2) {
                state.showWinRate = true;
                state.showCareerKda = true;
            }
            if (schemaVersion < 3) {
                state.teamTint = 0.0f;
            }
            if (schemaVersion < 4) {
                state.showPlayerElo = true;
                for (ScoreboardTab& tab : state.tabs) {
                    for (StatColumnConfig& col : tab.columns) {
                        if (col.id == StatColumn::Elo) col.visible = false;
                    }
                }
            }

            // Stats view
            state.sortMode = ReadSortMode(*features, state.sortMode);
            ReadTabs(*features, state.tabs);
            ReadEnum(*features, "scoreboardNumberStyle", state.numberStyle, NumberStyleCount);
            ReadValue(*features, "scoreboardHighlightBest", state.highlightBest);
            ReadValue(*features, "scoreboardShowKdaRatio", state.showKdaRatio);
            ReadValue(*features, "scoreboardShowKillStreak", state.showKillStreak);
            ReadValue(*features, "scoreboardShowDamageTaken", state.showDamageTaken);
            ReadValue(*features, "scoreboardShowSelfHealing", state.showSelfHealing);
            // Saved off by default while no switch could turn them on.
            if (schemaVersion < 5) {
                state.showDamageTaken = true;
                state.showSelfHealing = true;
            }
            ReadValue(*features, "scoreboardHideZeroHealShield", state.hideZeroHealShield);

            // Loadouts view
            ReadValue(*features, "scoreboardShowLoadoutPlaceholders", state.showLoadoutPlaceholders);
            ReadValue(*features, "scoreboardHighlightMaxCards", state.highlightMaxCards);
        }

        if (const Json* keybinds = Section(root, "keybinds")) {
            ReadValue(*keybinds, "scoreboard", toggleKey);
            ReadValue(*keybinds, "scoreboardToggle", toggleKey);
            ReadValue(*keybinds, "scoreboardHold", holdKey);
            ReadValue(*keybinds, "scoreboardSwitchTab", switchTabKey);
            ReadValue(*keybinds, "scoreboardUndo", state.undoKey);
            state.undoKey = ClampBinding(state.undoKey);
        }

        state.customScale = std::clamp(state.customScale, MinimumScale, MaximumScale);
        state.widthScale = std::clamp(state.widthScale, MinimumWidthScale, MaximumWidthScale);
        state.cornerRounding = std::clamp(state.cornerRounding, 0.0f, MaximumCornerRounding);
        state.opacity = std::clamp(state.opacity, MinimumOpacity, 1.0f);
        state.teamTint = std::clamp(state.teamTint, 0.0f, 1.0f);
        state.position.x = std::clamp(state.position.x, 0.0f, 1.0f);
        state.position.y = std::clamp(state.position.y, 0.0f, 1.0f);
        state.enabled.store(enabled, std::memory_order_relaxed);
        state.toggleKey.store(ClampBinding(toggleKey), std::memory_order_relaxed);
        state.holdKey.store(ClampBinding(holdKey), std::memory_order_relaxed);
        state.switchTabKey.store(ClampBinding(switchTabKey), std::memory_order_relaxed);
    }

    void Save(Json&, Json& features, Json& keybinds) {
        const State& state = ScoreboardProduct::state;
        features["scoreboardEnabled"] = state.enabled.load(std::memory_order_relaxed);
        features["scoreboardLayoutStyle"] = static_cast<int>(state.layoutStyle.load(std::memory_order_relaxed));
        features["scoreboardBlurBehind"] = state.blurBehind.load(std::memory_order_relaxed);

        // Size & position
        features["scoreboardScaleMode"] = static_cast<int>(state.scaleMode);
        features["scoreboardCustomScale"] = state.customScale;
        features["scoreboardWidthScale"] = state.widthScale;
        features["scoreboardRowDensity"] = static_cast<int>(state.rowDensity);
        features["scoreboardCornerRounding"] = state.cornerRounding;
        features["scoreboardOpacity"] = state.opacity;
        features["scoreboardPositionX"] = state.position.x;
        features["scoreboardPositionY"] = state.position.y;

        // Theme & colors
        features["scoreboardThemePreset"] = static_cast<int>(state.themePreset);
        features["scoreboardColors"] = {
            {"panelBg", WriteColor(state.colors.panelBg)},       {"headerBg", WriteColor(state.colors.headerBg)},           {"rowBg", WriteColor(state.colors.rowBg)},     {"allyColor", WriteColor(state.colors.allyColor)}, {"enemyColor", WriteColor(state.colors.enemyColor)},
            {"localColor", WriteColor(state.colors.localColor)}, {"bestStatColor", WriteColor(state.colors.bestStatColor)}, {"colorizeStats", state.colors.colorizeStats},
        };
        features["scoreboardTeamGradient"] = state.teamTint;
        features["scoreboardColumnShades"] = state.columnShades;
        features["scoreboardSchemaVersion"] = 5;

        // Layout & chrome
        features["scoreboardTeamStyle"] = static_cast<int>(state.teamStyle);
        features["scoreboardShowTeamAvgElo"] = state.showTeamAvgElo;
        features["scoreboardShowTeamTotals"] = state.showTeamTotals;
        features["scoreboardAllyTotalsAbove"] = state.allyTotalsAbove;
        features["scoreboardEnemyTotalsAbove"] = state.enemyTotalsAbove;
        features["scoreboardShowMatchId"] = state.showMatchId;
        features["scoreboardShowCauterize"] = state.showCauterize;

        // Player cell
        features["scoreboardShowPortraits"] = state.showPortraits;
        features["scoreboardShowPassiveIcon"] = state.showPassiveIcon;
        features["scoreboardShowPlatformIcon"] = state.showPlatformIcon;
        features["scoreboardShowPartyBadges"] = state.showPartyBadges;
        features["scoreboardShowReportBadges"] = state.showReportBadges;
        features["scoreboardShowPlayerElo"] = state.showPlayerElo;
        features["scoreboardShowLevel"] = state.showLevel;
        features["scoreboardShowWinRate"] = state.showWinRate;
        features["scoreboardShowCareerKda"] = state.showCareerKda;
        features["scoreboardMuteVisibility"] = static_cast<int>(state.muteVisibility);

        // Stats view
        features["scoreboardSortMode"] = static_cast<int>(state.sortMode);
        features["scoreboardTabs"] = WriteTabs(state.tabs);
        features["scoreboardNumberStyle"] = static_cast<int>(state.numberStyle);
        features["scoreboardHighlightBest"] = state.highlightBest;
        features["scoreboardShowKdaRatio"] = state.showKdaRatio;
        features["scoreboardShowKillStreak"] = state.showKillStreak;
        features["scoreboardShowDamageTaken"] = state.showDamageTaken;
        features["scoreboardShowSelfHealing"] = state.showSelfHealing;
        features["scoreboardHideZeroHealShield"] = state.hideZeroHealShield;

        // Loadouts view
        features["scoreboardShowLoadoutPlaceholders"] = state.showLoadoutPlaceholders;
        features["scoreboardHighlightMaxCards"] = state.highlightMaxCards;

        keybinds["scoreboardToggle"] = state.toggleKey.load(std::memory_order_relaxed);
        keybinds["scoreboardHold"] = state.holdKey.load(std::memory_order_relaxed);
        keybinds["scoreboardSwitchTab"] = state.switchTabKey.load(std::memory_order_relaxed);
        keybinds["scoreboardUndo"] = state.undoKey;
    }
} // namespace

namespace ScoreboardProduct {
    void RegisterSettings() {
        Settings::RegisterProduct({Reset, Load, Save});
    }
} // namespace ScoreboardProduct
