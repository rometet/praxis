#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cmath>
#include <string_view>

namespace praxis::companion {
struct RedstoneOverlayOptions {
    int range{16};
    int scanBudget{64};
    int drawBudget{768};
    bool showValues{true};
    int minPower{};
    int maxPower{15};
    // Real-device readability (USER-QA-20261126). The measured power value is
    // unchanged; only the in-world label presentation is adjustable.
    float labelScale{1.2f};
    float labelOpacity{0.95f};
    // Source-faithful power colouring and the same fixed-orientation density
    // controls as the light overlay. Values are never rescaled or guessed.
    bool thresholdColors{true};
    int densityStep{1};
    // Flat label above the dust/repeater surface (dust is ~1/16 block tall).
    float surfaceOffset{0.08f};
    bool depthTest{true};
    bool operator==(RedstoneOverlayOptions const&) const = default;
};
struct RedstoneSample {
    int x{}, y{}, z{}, power{};
    bool operator==(RedstoneSample const&) const = default;
};
inline bool isRedstoneDust(std::string_view name) noexcept {
    return name == "minecraft:redstone_wire" || name == "redstone_wire"
        || name == "minecraft:redstone_dust" || name == "redstone_dust"
        || name == "minecraft:redstone" || name == "redstone"
        || name.find("redstone_wire") != std::string_view::npos
        || name.find("redstone_dust") != std::string_view::npos;
}
inline bool isRedstoneComparator(std::string_view name) noexcept {
    if (name.starts_with("minecraft:")) name.remove_prefix(10);
    else if (name.find(':') != std::string_view::npos) return false;
    return name == "comparator" || name.find("comparator") != std::string_view::npos;
}
inline bool isRedstoneRepeater(std::string_view name) noexcept {
    if (name.starts_with("minecraft:")) name.remove_prefix(10);
    else if (name.find(':') != std::string_view::npos) return false;
    return name == "repeater" || name.find("repeater") != std::string_view::npos;
}
inline bool isRedstoneTorch(std::string_view name) noexcept {
    if (name.starts_with("minecraft:")) name.remove_prefix(10);
    return name == "redstone_torch" || name == "unlit_redstone_torch";
}
inline bool validRedstonePower(int power) noexcept { return power >= 0 && power <= 15; }
inline bool validRedstoneOverlayOptions(RedstoneOverlayOptions const& options) noexcept {
    return options.range >= 1 && options.range <= 16
        && options.scanBudget >= 1 && options.scanBudget <= 64
        && options.drawBudget >= 16 && options.drawBudget <= 2048
        && options.minPower >= 0 && options.minPower <= 15
        && options.maxPower >= options.minPower && options.maxPower <= 15
        && options.densityStep >= 1 && options.densityStep <= 8
        && std::isfinite(options.surfaceOffset)
        && options.surfaceOffset >= 0.0f && options.surfaceOffset <= 1.0f
        && std::isfinite(options.labelScale)
        && options.labelScale >= 0.6f && options.labelScale <= 2.0f
        && std::isfinite(options.labelOpacity)
        && options.labelOpacity >= 0.25f && options.labelOpacity <= 1.0f;
}
inline bool displayRedstonePower(int power, RedstoneOverlayOptions const& options) noexcept {
    return validRedstonePower(power) && power >= options.minPower && power <= options.maxPower;
}
// ABGR. Mirrors the signal ramp used by Java RedstonePowerDisplay: dark at 0,
// blue for weak signals, warm for strong, red at 15.
inline std::uint32_t redstonePowerColor(int power, bool thresholdColors) noexcept {
    if (!thresholdColors) return 0xFFF4FAFFu;
    if (power <= 0) return 0xFF4A4A70u;
    if (power <= 4) return 0xFFE0A040u;
    if (power <= 9) return 0xFF3CC8FFu;
    if (power <= 14) return 0xFF52A0FFu;
    return 0xFF4A4AFFu;
}
inline bool redstoneDensityAccepts(int x, int y, int z, int step) noexcept {
    if (step <= 1) return true;
    auto const hash = static_cast<std::uint32_t>(x) * 73856093u
        ^ static_cast<std::uint32_t>(y) * 19349663u
        ^ static_cast<std::uint32_t>(z) * 83492791u;
    return hash % static_cast<std::uint32_t>(step) == 0;
}
inline bool redstoneInRange(RedstoneSample const& sample, int x, int y, int z,
                           RedstoneOverlayOptions const& options) noexcept {
    return std::abs(sample.x - x) <= options.range && std::abs(sample.y - y) <= 4
        && std::abs(sample.z - z) <= options.range;
}
} // namespace praxis::companion
