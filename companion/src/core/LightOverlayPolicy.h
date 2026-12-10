#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cmath>

namespace praxis::companion {
struct LightOverlayOptions {
    // Java MiniHUD defaults: range 24 (1..64), threshold 8, square markers,
    // block-light numbers. The label orientation is deliberately fixed to
    // north-up (the user override) instead of following the camera.
    int range{24};
    int spawnThreshold{8};
    int scanBudget{512};
    // Bounded default keeps the fixed-orientation label field readable rather
    // than carpeting every nearby surface.
    int drawBudget{1024};
    bool showAllLevels{true};
    bool onlyTopSurface{true};
    // Retained for old configs; effective light is always max(sky, block).
    bool ignoreSkyLight{};
    bool numericDisplay{true};
    // 0 none, 1 square, 2 cross. Mirrors LightLevelMarkerMode.
    int markerMode{1};
    // 0 none, 1 block, 2 sky, 3 both. Mirrors LightLevelNumberMode plus a
    // "both" mode that draws the two digits side by side on the block top.
    int numberMode{1};
    // Draw every Nth accepted surface; 1 keeps the dense MiniHUD field.
    int densityStep{1};
    bool thresholdColors{true};
    // Height of the label above the accepted top face, in blocks. MiniHUD's
    // lightLevelZOffset default is 0.005.
    float surfaceOffset{0.005f};
    // When false, labels use the overlay material so they remain visible
    // behind terrain; when true, ordinary depth-tested selection lines win.
    bool depthTest{true};
    // Retained for compatibility with the first Praxis overlay; no longer
    // selects the displayed component (numberMode does).
    int labelMode{};
    int minLevel{};
    int maxLevel{15};
    float labelScale{1.2f};
    float labelOpacity{0.95f};
    // LightLevelMarkerSize default.
    float markerSize{0.84f};
    // Only used in numberMode=3, in block-local units on the top face.
    float blockNumberOffsetX{-0.18f};
    float blockNumberOffsetZ{0.0f};
    float skyNumberOffsetX{0.18f};
    float skyNumberOffsetZ{0.0f};
    // MiniHUD colours, packed ABGR for the Tessellator helper.
    std::uint32_t blockNumberDark{0xFF3030C0u};  // #C03030
    std::uint32_t blockNumberLit{0xFF409020u};   // #209040
    std::uint32_t skyNumberDark{0xFF30F0FFu};    // #FFF030
    std::uint32_t skyNumberLit{0xFFFFE040u};     // #40E0FF
    std::uint32_t markerDark{0xFF4848FFu};       // #FF4848
    std::uint32_t markerLit{0xFF33FFFFu};        // #FFFF33
    bool operator==(LightOverlayOptions const&) const = default;
};

enum class LightNumberMode : int { None = 0, Block = 1, Sky = 2, Both = 3 };
enum class LightMarkerMode : int { None = 0, Square = 1, Cross = 2 };

struct LightSample {
    int x{}, y{}, z{};
    std::uint8_t sky{}, block{};
    bool operator==(LightSample const&) const = default;
};

inline int effectiveLight(LightSample const& sample, LightOverlayOptions const&) noexcept {
    return std::max<int>(sample.sky, sample.block);
}
inline bool validLightOverlayOptions(LightOverlayOptions const& options) noexcept {
    return options.range >= 1 && options.range <= 64
        && options.spawnThreshold >= 0 && options.spawnThreshold <= 15
        && options.scanBudget >= 1 && options.scanBudget <= 2048
        && options.drawBudget >= 16 && options.drawBudget <= 4096
        && options.labelMode >= 0 && options.labelMode <= 2
        && options.markerMode >= 0 && options.markerMode <= 2
        && options.numberMode >= 0 && options.numberMode <= 3
        && options.densityStep >= 1 && options.densityStep <= 8
        && options.minLevel >= 0 && options.minLevel <= 15
        && options.maxLevel >= options.minLevel && options.maxLevel <= 15
        && std::isfinite(options.surfaceOffset)
        && options.surfaceOffset >= 0.0f && options.surfaceOffset <= 1.0f
        && std::isfinite(options.labelScale)
        && options.labelScale >= 0.6f && options.labelScale <= 2.0f
        && std::isfinite(options.labelOpacity)
        && options.labelOpacity >= 0.25f && options.labelOpacity <= 1.0f
        && std::isfinite(options.markerSize)
        && options.markerSize >= 0.1f && options.markerSize <= 1.0f
        && std::isfinite(options.blockNumberOffsetX) && std::isfinite(options.blockNumberOffsetZ)
        && std::isfinite(options.skyNumberOffsetX) && std::isfinite(options.skyNumberOffsetZ)
        && std::abs(options.blockNumberOffsetX) <= 0.5f && std::abs(options.blockNumberOffsetZ) <= 0.5f
        && std::abs(options.skyNumberOffsetX) <= 0.5f && std::abs(options.skyNumberOffsetZ) <= 0.5f;
}
// The number printed on the surface. Kept separate from effectiveLight() so
// the filter can use the combined level while a label shows one component.
inline int labelLight(LightSample const& sample, LightOverlayOptions const& options) noexcept {
    if (options.numberMode == static_cast<int>(LightNumberMode::Sky)) return sample.sky;
    if (options.numberMode == static_cast<int>(LightNumberMode::Block)) return sample.block;
    if (options.numberMode == static_cast<int>(LightNumberMode::Both))
        return std::max<int>(sample.sky, sample.block);
    return effectiveLight(sample, options);
}
inline bool displayLight(LightSample const& sample, LightOverlayOptions const& options) noexcept {
    if (!validLightOverlayOptions(options)) return false;
    int const level = effectiveLight(sample, options);
    if (level < options.minLevel || level > options.maxLevel) return false;
    return options.showAllLevels || level <= options.spawnThreshold;
}
// ABGR, matching the Tessellator helper used by the world overlays.
inline std::uint32_t lightLevelColor(int level, bool thresholdColors) noexcept {
    if (!thresholdColors) return 0xFFF4FAFFu; // near-white, opaque
    if (level >= 8) return 0xFF409020u; // MiniHUD block-lit green
    return 0xFF3030C0u;                 // MiniHUD block-dark red
}
inline std::uint32_t lightNumberColor(LightSample const& sample, bool sky,
                                      LightOverlayOptions const& options) noexcept {
    if (!options.thresholdColors) return 0xFFF4FAFFu;
    int const level = sky ? static_cast<int>(sample.sky) : static_cast<int>(sample.block);
    if (sky) return level >= options.spawnThreshold ? options.skyNumberLit : options.skyNumberDark;
    return level >= options.spawnThreshold ? options.blockNumberLit : options.blockNumberDark;
}
// MiniHUD draws a marker only when block light is below the threshold, then
// picks its colour from the sky light (lit when sky >= threshold).
inline bool lightMarkerVisible(LightSample const& sample, LightOverlayOptions const& options) noexcept {
    return static_cast<int>(sample.block) < options.spawnThreshold;
}
inline std::uint32_t lightMarkerColor(LightSample const& sample,
                                      LightOverlayOptions const& options) noexcept {
    return static_cast<int>(sample.sky) >= options.spawnThreshold
        ? options.markerLit : options.markerDark;
}
inline bool lightDensityAccepts(int x, int y, int z, int step) noexcept {
    if (step <= 1) return true;
    auto const hash = static_cast<std::uint32_t>(x) * 73856093u
        ^ static_cast<std::uint32_t>(y) * 19349663u
        ^ static_cast<std::uint32_t>(z) * 83492791u;
    return hash % static_cast<std::uint32_t>(step) == 0;
}
inline bool lightSpawnable(LightSample const& sample, LightOverlayOptions const& options) noexcept {
    return lightMarkerVisible(sample, options);
}
inline bool acceptLightSurface(bool aboveAir, bool floorAir, bool floorSolid,
                               bool excludedFloor, LightOverlayOptions const& options) noexcept {
    return aboveAir && (!options.onlyTopSurface || (!floorAir && floorSolid && !excludedFloor));
}
inline bool lightInRange(LightSample const& sample, int x, int y, int z,
                         LightOverlayOptions const& options) noexcept {
    return std::abs(sample.x - x) <= options.range && std::abs(sample.y - y) <= 4
        && std::abs(sample.z - z) <= options.range;
}
inline constexpr std::array<int, 5> lightVerticalOffsets{-1, 0, -2, 1, -3};

// Preserve the legacy center-first ring order without generating an allocation
// for each refresh. The caller bounds its reads per frame.
inline bool lightColumnOffset(std::size_t column, int radius, int& dx, int& dz) noexcept {
    if (!column) { dx = dz = 0; return true; }
    std::size_t local = column - 1;
    for (int ring = 1; ring <= radius; ++ring) {
        auto const edge = static_cast<std::size_t>(ring * 2);
        if (local >= edge * 4) { local -= edge * 4; continue; }
        if (local < edge) { dx = -ring + static_cast<int>(local); dz = -ring; }
        else if ((local -= edge) < edge) { dx = ring; dz = -ring + static_cast<int>(local); }
        else if ((local -= edge) < edge) { dx = ring - static_cast<int>(local); dz = ring; }
        else { local -= edge; dx = -ring; dz = ring - static_cast<int>(local); }
        return true;
    }
    return false;
}
} // namespace praxis::companion
