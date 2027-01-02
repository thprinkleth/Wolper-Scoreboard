#pragma once

#include <string>
#include <string_view>

#include "ext/imgui/imgui.h"
#include "src/Overlay/HudCard.h"

namespace PlayerProfileClient {
    struct MarkDetails;
}
namespace Scoreboard {
    struct PlayerEntry;
}

// Drawing pieces shared by the scoreboard and the panels beside it, so both follow
// the same density, type, and tinting.
namespace ScoreboardWidgets {
    inline constexpr float PortraitSize = 32.0f;
    inline constexpr float RowVerticalPad = 4.0f;

    // Unscaled sizes for the chosen row density.
    float RowBaseHeight();
    float PortraitBaseSize();

    using HudCard::CenteredText;
    using HudCard::Chip;
    using HudCard::PutText;
    using HudCard::TextWidth;
    using HudCard::TrackedText;
    using HudCard::TrackedWidth;
    using HudCard::VerticalLabel;

    void PlatformIcon(std::string_view platform, const ImVec2& minimum, float size, ImU32 color);
    // A struck-through eye: a private profile, as Tempest Stats marks one.
    void EyeOffIcon(const ImVec2& minimum, float size, ImU32 color);

    // A filled shield: a cheater's own account. Its left half alone: an account a cheater shares
    // with its owner. As Tempest Stats marks them.
    void CheaterIcon(const ImVec2& minimum, float size, ImU32 color);
    void SharedAccountIcon(const ImVec2& minimum, float size, ImU32 color);
    // The cheater and shared-account chips hold only their icon; they return their right edge.
    float IconChipWidth(float scale);
    float CheaterChip(float x, float centerY, ImU32 iconColor, float scale);
    float SharedAccountChip(float x, float centerY, float scale);
    // Two people: someone who often queued with a cheater in their party.
    void QueuedWithCheatersIcon(const ImVec2& minimum, float size, ImU32 color);
    // Explain the marks above while the mouse is over them: why a cheater is one and whom a
    // player queued with, when the stats site sent it (`marks` may be null).
    void CheaterTooltip(const ImVec2& minimum, const ImVec2& maximum, const PlayerProfileClient::MarkDetails* marks);
    void SharedAccountTooltip(const ImVec2& minimum, const ImVec2& maximum);
    void QueuedWithCheatersTooltip(const ImVec2& minimum, const ImVec2& maximum, int matches, const PlayerProfileClient::MarkDetails* marks);

    // A pending portrait is dimmed: a draft pick that is not locked in yet.
    void ChampionPortrait(const std::string& champion, const ImVec2& position, float size, ImU32 border, bool pending = false);
    // The portrait of someone in the match or its draft. Viewers of a stream get the one of an unknown champion where the
    // game doesn't show the pick yet.
    void PlayerPortrait(const Scoreboard::PlayerEntry& player, const ImVec2& position, float size, ImU32 border);

    // Copies text when its area is clicked. Hovering underlines it, and the
    // underline turns the ally colour for a moment after a copy.
    void CopyOnClick(const char* id, const ImVec2& minimum, const ImVec2& maximum, float underlineY, ImU32 color, const std::string& text);
} // namespace ScoreboardWidgets
