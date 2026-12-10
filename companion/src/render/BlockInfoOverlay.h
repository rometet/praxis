#pragma once
#include <array>
#include <cmath>
#include <cstddef>

namespace praxis::companion {
// Round-7 Jade text hand-off.
//
// The native AfterUIRenderEvent text API receives a logical font scale and
// rasterizes Japanese glyphs at roughly GUI-scale-1 size; at GUI scale ~5 the
// result is the crushed 12-14 px text the user reported. The panel and item
// icon stay on the native path (the icon is a real native item submission),
// but the text is published here as physical-pixel lines and drawn later with
// the same ImGui Japanese font used by the other HUDs. That font is loaded at
// 18 px, so it does not get re-rasterized at a tiny logical size.
//
// This header deliberately has no Windows/ImGui/Minecraft dependency so the
// pure regression tests can validate the hand-off frame without the game host.
struct BlockInfoOverlayLine {
    float y{};
    float size{};
    // 0 = title, 1 = detail, 2 = attribution. Stored as an integer rather than
    // an ImGui colour so the publisher stays independent of the renderer.
    unsigned role{};
    char text[256]{};
};

struct BlockInfoOverlayFrame {
    float x{};
    float y{};
    float width{};
    float height{};
    float textX{};
    float textWidth{};
    // Round 8: five detail lines plus the title and the attribution line.
    std::array<BlockInfoOverlayLine, 8> lines{};
    std::size_t lineCount{};
    unsigned long long publishedAt{};

    bool valid() const noexcept {
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(width)
            || !std::isfinite(height) || !std::isfinite(textX) || !std::isfinite(textWidth)
            || width <= 0 || height <= 0 || textWidth <= 0 || lineCount == 0
            || lineCount > lines.size() || !publishedAt) return false;
        for (std::size_t i = 0; i < lineCount; ++i) {
            auto const& line = lines[i];
            if (!std::isfinite(line.y) || !std::isfinite(line.size) || line.size <= 0
                || line.role > 2 || line.text[0] == '\0') return false;
            if (line.y < y - 0.01f || line.y + line.size > y + height + 0.51f) return false;
        }
        return true;
    }
};

// Implemented in render/InformationHud.cpp. Passing nullptr clears the frame;
// the reader fails closed when the frame is older than the Jade rectangle
// freshness window.
void publishBlockInfoOverlay(BlockInfoOverlayFrame const* frame) noexcept;
} // namespace praxis::companion
