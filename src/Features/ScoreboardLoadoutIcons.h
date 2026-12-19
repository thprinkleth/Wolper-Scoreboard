#pragma once

#include "ext/imgui/imgui.h"
#include "src/Game/LoadoutCatalogue.h"

namespace ScoreboardLoadoutIcons {
    struct Icon {
        ImTextureID texture = ImTextureID_Invalid;
        bool loading = false;
    };

    // The entry's icon for drawing at drawSize pixels. Its art is read from the
    // game's own packages on a worker thread and is loading until then. The
    // texture is invalid when the art or the device is unavailable.
    Icon Get(const LoadoutCatalogue::Entry& entry, float drawSize);
} // namespace ScoreboardLoadoutIcons
