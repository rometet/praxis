#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace praxis::companion {
struct BlockInfoPanelLayout {
    float x{}, y{}, width{}, height{};
    bool valid{};
};
// Jade-style top-centre anchor with an explicit physical top margin. The panel
// is clamped to the current screen and never leaves the viewport at compact
// resolutions. All arguments are physical viewport pixels; the renderer converts
// them to Minecraft GUI units exactly once with lx/ly.
inline BlockInfoPanelLayout blockInfoPanelLayoutAt(
    float screenWidth, float screenHeight,
    float contentWidth, float contentHeight,
    float topMargin, float offsetX, float offsetY) noexcept {
    if (!std::isfinite(screenWidth) || !std::isfinite(screenHeight)
        || !std::isfinite(contentWidth) || !std::isfinite(contentHeight)
        || !std::isfinite(topMargin) || !std::isfinite(offsetX) || !std::isfinite(offsetY)
        || screenWidth <= 0 || screenHeight <= 0 || contentWidth <= 0 || contentHeight <= 0
        || topMargin < 0) return {};
    float const width = std::min(screenWidth - 8.0f, std::max(40.0f, contentWidth));
    float const height = std::min(screenHeight, std::max(16.0f, contentHeight));
    if (width <= 0 || height <= 0) return {};
    float const x = std::clamp((screenWidth - width) * 0.5f + offsetX,
        0.0f, std::max(0.0f, screenWidth - width));
    float const y = std::clamp(topMargin + offsetY,
        0.0f, std::max(0.0f, screenHeight - height));
    return {x, y, width, height, true};
}
// Compatibility helper for callers/tests that only have the user HUD scale.
// The top margin is a physical pixel value, exactly like the panel itself.
inline BlockInfoPanelLayout blockInfoPanelLayout(
    float screenWidth, float screenHeight,
    float contentWidth, float contentHeight,
    float scale, float offsetX, float offsetY) noexcept {
    if (!std::isfinite(scale) || scale <= 0) return {};
    return blockInfoPanelLayoutAt(screenWidth, screenHeight, contentWidth, contentHeight,
        6.0f * scale, offsetX, offsetY);
}
// Shared Jade panel dimensions, in physical viewport pixels. The native
// renderer and the tests use this one source so the published rectangle, text
// positions and TabTPS reservation cannot drift apart.
//
// Round 6 removed the GUI-scale multiplication round 5 added to every metric.
// The native fillRectangle rectangles are converted once with lx/ly, so
// multiplying padding/typography by the GUI scale amplified the panel a second
// time and made it huge next to the vanilla HUD. These metrics are therefore
// fixed physical sizes at scale 1 and only grow with the user's own "panel
// scale" setting; the Minecraft GUI scale is never applied here.
//
// Round 7 keeps the physical layout and feeds the text to the shared ImGui
// Japanese font at these physical pixel sizes. The native item keeps an integer
// multiple of the 16-unit canvas so the block texture is never resampled at a
// fractional scale; blockInfoIconPlacement() is the single origin+scale
// conversion for the item renderer.
//
// Five detail rows are available for opt-in debug information. Default Jade-
// style rows remain compact; the final distance/registry rows are reserved
// ahead of verbose state data rather than silently hidden by truncation.
struct BlockInfoPanelStyle {
    float scale{};
    float pad{};
    float gap{};
    float topMargin{};
    float titlePixels{};
    float detailPixels{};
    float attributionPixels{};
    float lineGap{};
    float iconMultiple{};
    float iconPixels{};
    float bodyHeight{};
    // Measured width of the widest text line, already capped to the compact
    // text-column limit. The column is consumed by name, not reconstructed by
    // subtracting paddings from the panel, so float round-off cannot shave the
    // final glyph.
    float textWidth{};
    float contentWidth{};
    float contentHeight{};
    bool hasIcon{};
    bool valid{};
};
// Physical text column geometry. The native renderer, the ImGui text pass and
// the regression tests all consume this one source so a line cannot drift away
// from the panel it belongs to.
struct BlockInfoTextLayout {
    float textX{};
    float titleY{};
    float firstDetailY{};
    float detailStep{};
    float attributionY{};
    float availableWidth{};
    bool valid{};
};
struct BlockInfoIconPlacement {
    float x{};
    float y{};
    float scale{};
    bool valid{};
};
inline constexpr std::size_t kBlockInfoMaxDetailLines = 5;
// Keep distance and opt-in registry name visible when debug block states exceed
// the compact detail budget. No hidden tail rows that the user explicitly enabled.
inline std::size_t blockInfoStateBudget(std::size_t alreadyUsed,
    bool showId, bool showDistance) noexcept {
    std::size_t const reserved = static_cast<std::size_t>(showId)
        + static_cast<std::size_t>(showDistance);
    return alreadyUsed + reserved < kBlockInfoMaxDetailLines
        ? kBlockInfoMaxDetailLines - alreadyUsed - reserved : 0;
}
inline constexpr float kBlockInfoMinIconPixels = 16.0f;
inline constexpr float kBlockInfoMaxIconPixels = 64.0f;
// Java Jade uses a compact tooltip: small padding, a text hierarchy and a
// 16-unit icon. The panel is still authored in physical pixels so it stays the
// compact HUD the user asked for at every Minecraft GUI scale. Round 7 keeps
// that physical layout but raises the typography to sizes the shared 18 px
// ImGui font can actually rasterize without the round-6 crushing: 18/16/14 px
// title/detail/attribution at scale 1, a 4 px padding and a 1 px line gap.
// The three-detail default panel is ~93 px tall, still below the round-6
// 100 px compactness gate and far below the rejected round-5 GUI-scale panel.
// "scale" is the user's panel multiplier (0.5 - 2.5), not the GUI scale.
inline BlockInfoPanelStyle blockInfoPanelStyle(
    float requestedScale, bool showIcon, std::size_t detailCount,
    bool hasAttribution, float textWidth) noexcept {
    BlockInfoPanelStyle style;
    if (!std::isfinite(requestedScale) || requestedScale <= 0
        || !std::isfinite(textWidth) || textWidth < 0
        || detailCount > kBlockInfoMaxDetailLines) return style;
    float const scale = std::clamp(requestedScale, 0.5f, 2.5f);
    style.scale = scale;
    style.pad = 4.0f * scale;
    style.gap = 5.0f * scale;
    style.topMargin = 6.0f * scale;
    style.titlePixels = 18.0f * scale;
    style.detailPixels = 16.0f * scale;
    style.attributionPixels = 14.0f * scale;
    style.lineGap = 1.0f * scale;
    // 32 px at the default scale, 16 px at 0.5 and 64 px at 2.5. The multiple is
    // an integer so the item canvas stays crisp, and it never depends on the
    // Minecraft GUI scale.
    style.iconMultiple = std::clamp(std::round(26.0f * scale / 16.0f), 1.0f,
        kBlockInfoMaxIconPixels / 16.0f);
    style.iconPixels = style.iconMultiple * 16.0f;
    style.hasIcon = showIcon;
    style.bodyHeight = style.titlePixels
        + (detailCount ? style.lineGap + static_cast<float>(detailCount)
              * (style.detailPixels + style.lineGap) : 0.0f)
        + (hasAttribution ? style.attributionPixels + style.lineGap : 0.0f);
    style.textWidth = textWidth;
    style.contentWidth = style.pad
        + (showIcon ? style.iconPixels + style.gap : 0.0f) + textWidth + style.pad;
    style.contentHeight = std::max(showIcon ? style.iconPixels : 0.0f, style.bodyHeight)
        + 2.0f * style.pad;
    style.valid = true;
    return style;
}
// Physical line positions inside the already-placed panel. The title starts at
// the top padding, details follow by one line gap and the attribution follows
// the last detail. The available column excludes the icon, both paddings and
// the accent rail, so text can never overlap the item or leave the panel.
inline BlockInfoTextLayout blockInfoTextLayoutAt(
    float panelX, float panelY, float panelWidth, float panelHeight,
    BlockInfoPanelStyle const& style, std::size_t detailCount,
    bool hasAttribution) noexcept {
    BlockInfoTextLayout layout;
    if (!style.valid || detailCount > kBlockInfoMaxDetailLines
        || !std::isfinite(panelX) || !std::isfinite(panelY)
        || !std::isfinite(panelWidth) || !std::isfinite(panelHeight)
        || panelWidth <= 0 || panelHeight <= 0) return layout;
    layout.textX = panelX + style.pad
        + (style.hasIcon ? style.iconPixels + style.gap : 0.0f);
    layout.titleY = panelY + style.pad;
    layout.firstDetailY = layout.titleY + style.titlePixels + style.lineGap;
    layout.detailStep = style.detailPixels + style.lineGap;
    layout.attributionY = layout.firstDetailY
        + static_cast<float>(detailCount) * layout.detailStep;
    // When the viewport did not clamp the panel, the text column is exactly the
    // measured width the panel was sized from. Reconstructing it from the panel
    // and paddings loses a few ULP at fractional font sizes, which used to make
    // the renderer drop the final glyph. Only a genuinely clamped panel (tiny
    // screen) narrows the column, and that case uses a visible ellipsis.
    if (panelWidth + 1.0e-3f >= style.contentWidth) {
        layout.availableWidth = style.textWidth;
    } else {
        layout.availableWidth = panelWidth - (layout.textX - panelX) - style.pad;
    }
    if (!std::isfinite(layout.availableWidth) || layout.availableWidth <= 0)
        return {};
    float const lastBottom = hasAttribution
        ? layout.attributionY + style.attributionPixels
        : (detailCount ? layout.firstDetailY
              + static_cast<float>(detailCount - 1) * layout.detailStep
              + style.detailPixels
            : layout.titleY + style.titlePixels);
    if (lastBottom > panelY + panelHeight + 0.51f) return {};
    layout.valid = true;
    return layout;
}
// One and only physical -> logical conversion for the native item origin. The
// round-6 path rounded the logical value and then divided by lx again, so at
// GUI scale 5 the item was submitted at five times its logical position,
// outside the viewport, while the draw log still said submitted=1. Snapping the
// physical origin first and multiplying by lx exactly once keeps the icon on
// the panel at every GUI scale. The scale follows the same verified Shulker
// preview convention: physical square * min(lx, ly) / 16.
inline BlockInfoIconPlacement blockInfoIconPlacement(
    float physicalX, float physicalY, float iconPixels,
    float logicalPerPixelX, float logicalPerPixelY) noexcept {
    BlockInfoIconPlacement placement;
    if (!std::isfinite(physicalX) || !std::isfinite(physicalY)
        || !std::isfinite(iconPixels) || iconPixels < kBlockInfoMinIconPixels
        || iconPixels > kBlockInfoMaxIconPixels
        || !std::isfinite(logicalPerPixelX) || logicalPerPixelX <= 0
        || !std::isfinite(logicalPerPixelY) || logicalPerPixelY <= 0) return placement;
    placement.x = std::round(physicalX) * logicalPerPixelX;
    placement.y = std::round(physicalY) * logicalPerPixelY;
    placement.scale = std::clamp(
        iconPixels * std::min(logicalPerPixelX, logicalPerPixelY) / 16.0f, 0.1f, 8.0f);
    placement.valid = std::isfinite(placement.x) && std::isfinite(placement.y)
        && placement.x >= 0 && placement.y >= 0;
    return placement;
}
// Scale-only helper retained for its existing regression checks and for callers
// that already have a logical origin. blockInfoIconPlacement() is the production
// path and applies this same convention together with the origin. The argument
// is the multiple of a 16-unit item canvas, exactly like nativeTextScale is the
// multiple of the font's logical line height. min(lx, ly) keeps the icon square
// on a non-square pixel grid (the same convention as the working equipment HUD).
inline float blockInfoIconLogicalScale(float iconPixels, float logicalPerPixelX,
    float logicalPerPixelY) noexcept {
    if (!std::isfinite(iconPixels) || iconPixels < kBlockInfoMinIconPixels
        || iconPixels > kBlockInfoMaxIconPixels
        || !std::isfinite(logicalPerPixelX) || logicalPerPixelX <= 0
        || !std::isfinite(logicalPerPixelY) || logicalPerPixelY <= 0) return 0;
    return std::clamp(iconPixels * std::min(logicalPerPixelX, logicalPerPixelY) / 16.0f,
        0.1f, 8.0f);
}
// Long block/add-on names should not stretch the panel across the viewport.
// The text column is capped to a compact physical width and the renderer
// truncates at a UTF-8 boundary.
inline float blockInfoTextColumnLimit(float screenWidth, float scale) noexcept {
    if (!std::isfinite(screenWidth) || screenWidth <= 0
        || !std::isfinite(scale) || scale <= 0) return 0;
    return std::max(96.0f * scale,
        std::min(screenWidth * 0.5f, 260.0f * scale));
}
} // namespace praxis::companion
