#pragma once

#include <cstdint>

#include "src/Runtime/ProductExtension.h"

namespace ScoreboardUi {
    // Settings rows that a build with a local/ folder adds to the page, else null.
    inline void (*localRows)() = nullptr;

    std::uint32_t __cdecl RenderTab(ImGuiContext*, int, ImGuiMemAllocFunc, ImGuiMemFreeFunc, void*);
    std::uint32_t __cdecl RenderKeybinds(ImGuiContext*, int, ImGuiMemAllocFunc, ImGuiMemFreeFunc, void*);
    void __cdecl RenderOverlay(ImGuiContext*, ImGuiMemAllocFunc, ImGuiMemFreeFunc, void*, bool);
    void __cdecl DrawGlyph(ImDrawList*, ImVec2, float, ImU32);
} // namespace ScoreboardUi
