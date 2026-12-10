#pragma once
// Crosshair block information (JADE/WAILA-style) -- pure formatting policy.
//
// What this is: the *decision* layer that turns a block under the crosshair into a
// short text line. It deliberately owns no game objects, so it can be unit tested and
// so the runtime adapter stays a thin mapper to the SDK's block/state API.
//
// What it is not: a claim that every Bedrock block has a wiki-grade description.
// Unknown properties are simply omitted -- the line never invents a value.
#include "core/Utf8TextFit.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace praxis::companion {

inline constexpr std::size_t blockInfoMaxLine = 96;
inline constexpr std::size_t blockInfoMaxParts = 6;

struct BlockInfoInput {
    std::string name;            // SDK type name, e.g. "minecraft:stone"
    std::string displayName;     // localized/pretty name if the caller has one
    std::optional<int> hardness; // tenths, omitted when unknown
    bool air{};
    bool liquid{};
    std::vector<std::string> states;   // "facing=north", already validated by the caller
    bool operator==(BlockInfoInput const&) const = default;
};

struct BlockInfoOptions {
    bool showStates{true};
    bool showHardness{true};
    bool useDisplayName{true};
    std::size_t maxParts{4};
    bool operator==(BlockInfoOptions const&) const = default;
};

inline bool validBlockInfoOptions(BlockInfoOptions const& o) noexcept {
    return o.maxParts >= 1 && o.maxParts <= blockInfoMaxParts;
}

// The name shown to the player: never empty, never a raw empty string.
inline std::string blockInfoTitle(BlockInfoInput const& in, BlockInfoOptions const& o) {
    if (!o.useDisplayName || in.displayName.empty()) return in.name.empty() ? "?" : in.name;
    return in.displayName;
}

// One bounded line: "<title> <state> <state> (hardness N)".
// Unknown values are skipped; the result is truncated at blockInfoMaxLine.
inline std::string blockInfoLine(BlockInfoInput const& in, BlockInfoOptions const& o) {
    std::string line = blockInfoTitle(in, o);
    if (in.air) return line;
    std::size_t parts = 0;
    if (o.showStates) {
        for (auto const& s : in.states) {
            if (parts >= o.maxParts || s.empty()) break;
            if (s.find_first_of("\r\n\t") != std::string::npos) continue;   // never inject layout
            if (!line.empty()) line += ' ';
            line += s;
            ++parts;
        }
    }
    if (o.showHardness && in.hardness) {
        line += " (" + std::to_string(*in.hardness / 10) + "." +
                std::to_string(*in.hardness % 10) + ")";
    }
    if (line.size() > blockInfoMaxLine) {
        line.resize(utf8PrefixBytes(line, blockInfoMaxLine));
    }
    return line;
}
// The "<title> <states> (<hardness>)" body plus the " N.Nm" sightline suffix in one pass,
// so the caller never does a second, unclamped concatenation on a finished line.
inline std::string blockInfoLineWithDistance(BlockInfoInput const& in, BlockInfoOptions const& o,
                                             double distance, bool showDistance) {
    std::string line = blockInfoLine(in, o);
    if (!showDistance || in.air || line.empty() || !(distance >= 0.0) || distance > 1.0e6) {
        return line;
    }
    char suffix[32]{};
    std::snprintf(suffix, sizeof(suffix), " %.1fm", distance);
    std::size_t const suffixLength = std::char_traits<char>::length(suffix);
    std::size_t const room         = blockInfoMaxLine > line.size() ? blockInfoMaxLine - line.size() : 0;
    line.append(suffix, std::min(suffixLength, room));
    return line;
}

// Entity variant of the crosshair line: "<name> HP n/m d.dm". Health is only
// shown when the SDK reported a positive maximum; distance is appened only
// when the caller measured it. The same 96-character cap applies.
inline std::string blockInfoEntityLine(std::string_view name, bool alive, int health, int maxHealth,
                                       double distance, bool showHealth, bool showDistance) {
    std::string line(name.empty() ? "?" : name);
    if (!alive) line += " (dead)";
    if (showHealth && maxHealth > 0 && health >= 0) {
        line += " HP " + std::to_string(health) + "/" + std::to_string(maxHealth);
    }
    if (showDistance && distance >= 0.0 && distance <= 1.0e6) {
        char suffix[32]{};
        std::snprintf(suffix, sizeof(suffix), " %.1fm", distance);
        line += suffix;
    }
    if (line.size() > blockInfoMaxLine)
        line.resize(utf8PrefixBytes(line, blockInfoMaxLine));
    return line;
}
// A render frame may consume a client-thread snapshot only while it belongs to
// the current world and is recent. This is the invalidation contract that keeps
// a world transition from showing (or dereferencing) a retired level.
inline constexpr unsigned long long blockInfoSnapshotMaxAgeMs = 500;
inline bool blockInfoSnapshotFresh(
    std::uint64_t snapshotGeneration, std::uint64_t worldGeneration,
    unsigned long long observedMs, unsigned long long nowMs,
    unsigned long long maxAgeMs = blockInfoSnapshotMaxAgeMs) noexcept {
    if (snapshotGeneration == 0 || snapshotGeneration != worldGeneration) return false;
    if (nowMs < observedMs) return false;
    return nowMs - observedMs <= maxAgeMs;
}
// Should the overlay draw at all? Never over air, and never when the caller has no name.
inline bool blockInfoVisible(BlockInfoInput const& in, BlockInfoOptions const& o) noexcept {
    if (!validBlockInfoOptions(o)) return false;
    if (in.air) return false;
    return !in.name.empty() || !in.displayName.empty();
}
} // namespace praxis::companion
