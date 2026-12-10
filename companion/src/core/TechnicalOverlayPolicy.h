#pragma once
// Pure geometry and rules for the Bedrock-specific technical overlays:
// slime chunks, client heightmap colours, the 3D block grid, simulation
// distance ranges and structure bounds.
//
// No Minecraft SDK type is referenced here. Runtime code supplies a callback
// for loaded block occupancy; offline tests use the same code with a fake
// callback. Nothing in this file invents server-side values: every value is
// either a documented Bedrock rule (simulation distance) or an explicit
// user-configured manual bound.
#include "core/ChunkBorderGeometry.h"
#include "core/SlimeChunk.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <utility>
#include <vector>

namespace praxis::companion {

// MiniHUD OverlayRendererBlockGrid modes, same order and semantics.
enum class BlockGridMode : int { All = 0, NonAir = 1, Adjacent = 2 };

struct SlimeChunkOverlayOptions {
    bool enabled{};
    int radiusChunks{6};
    int minY{-64};
    int maxY{320};
    bool showVolume{};
    std::uint32_t color{0x4800FF30u};
    std::uint32_t edgeColor{0xC000FF30u};
    bool operator==(SlimeChunkOverlayOptions const&) const = default;
};

struct HeightmapOverlayOptions {
    bool enabled{};
    int radius{24};
    float opacity{0.32f};
    float surfaceOffset{0.02f};
    // 0 = height ramp, 1 = flat configured colour.
    int colorMode{0};
    std::uint32_t flatColor{0x4000FF80u};
    int scanBudget{512};
    bool fallbackColumnScan{true};
    bool operator==(HeightmapOverlayOptions const&) const = default;
};

// Values from the Bedrock simulation-distance table (Minecraft Wiki,
// "Simulation distance"): min spawn 24; n=4 uses 44 for spawn/despawn,
// n>4 uses 128 blocks capped by (n-1) chunks of taxicab distance.
struct BedrockSpawnRanges {
    double minSpawn{24.0};
    double maxSpawn{44.0};
    double minRandomDespawn{32.0};
    double maxRandomDespawn{44.0};
    double immediateDespawn{44.0};
    int taxicabChunkLimit{};
    bool taxicabLimited{};
    bool operator==(BedrockSpawnRanges const&) const = default;
};

inline BedrockSpawnRanges bedrockSpawnRanges(int simulationChunks) noexcept {
    int const n = std::clamp(simulationChunks, 4, 12);
    if (n <= 4) return BedrockSpawnRanges{24.0, 44.0, 32.0, 44.0, 44.0, 0, false};
    return BedrockSpawnRanges{24.0, 128.0, 32.0, 128.0, 128.0, n - 1, true};
}

struct SimulationOverlayOptions {
    bool enabled{};
    bool useClientTickRange{true};
    int manualSimulationChunks{4};
    bool showChunkTickGrid{true};
    bool showSpawnRange{true};
    bool showRandomDespawnRange{};
    bool showImmediateDespawnRange{true};
    std::uint32_t tickColor{0x8000FFFFu};
    std::uint32_t spawnColor{0x8000FF00u};
    std::uint32_t despawnColor{0x800000FFu};
    std::uint32_t immediateColor{0x80FF4000u};
    bool operator==(SimulationOverlayOptions const&) const = default;
};

struct StructureBoundsOptions {
    bool enabled{};
    bool showLoadedSpawningAreas{true};
    bool manualEnabled{};
    int manualMinX{}, manualMinY{}, manualMinZ{};
    int manualMaxX{16}, manualMaxY{16}, manualMaxZ{16};
    std::uint32_t loadedColor{0x80FF00FFu};
    std::uint32_t manualColor{0x8000FF80u};
    bool operator==(StructureBoundsOptions const&) const = default;
};

inline bool validSlimeChunkOptions(SlimeChunkOverlayOptions const& o) noexcept {
    return o.radiusChunks >= 1 && o.radiusChunks <= 32
        && o.minY >= -512 && o.maxY <= 512 && o.minY < o.maxY;
}
inline bool validHeightmapOverlayOptions(HeightmapOverlayOptions const& o) noexcept {
    return o.radius >= 4 && o.radius <= 64
        && std::isfinite(o.opacity) && o.opacity >= 0.05f && o.opacity <= 0.9f
        && std::isfinite(o.surfaceOffset) && o.surfaceOffset >= 0.0f && o.surfaceOffset <= 0.5f
        && o.scanBudget >= 64 && o.scanBudget <= 4096
        && (o.colorMode == 0 || o.colorMode == 1);
}
inline bool validSimulationOverlayOptions(SimulationOverlayOptions const& o) noexcept {
    return o.manualSimulationChunks >= 4 && o.manualSimulationChunks <= 12;
}
inline bool validStructureBoundsOptions(StructureBoundsOptions const& o) noexcept {
    if (!o.manualEnabled) return true;
    return o.manualMinX <= o.manualMaxX && o.manualMinY <= o.manualMaxY
        && o.manualMinZ <= o.manualMaxZ
        && o.manualMinX >= -30000000 && o.manualMaxX <= 30000000
        && o.manualMinY >= -512 && o.manualMaxY <= 512
        && o.manualMinZ >= -30000000 && o.manualMaxZ <= 30000000;
}

// Height ramp: low = blue, mid = green, high = yellow/white. Alpha comes from
// the overlay opacity at draw time, so it stays out of this pure helper.
inline std::uint32_t heightmapRampColor(int y, int minY, int maxY) noexcept {
    int const span = std::max(1, maxY - minY);
    double const t = std::clamp(static_cast<double>(y - minY) / static_cast<double>(span), 0.0, 1.0);
    double r{}, g{}, b{};
    if (t < 0.5) {
        double const u = t * 2.0;
        r = 0.1 + 0.2 * u;
        g = 0.35 + 0.6 * u;
        b = 1.0 - 0.65 * u;
    } else {
        double const u = (t - 0.5) * 2.0;
        r = 0.3 + 0.65 * u;
        g = 0.95 - 0.45 * u;
        b = 0.35 - 0.25 * u;
    }
    auto const byte = [](double v) {
        return static_cast<std::uint32_t>(std::clamp(v, 0.0, 1.0) * 255.0 + 0.5);
    };
    return (byte(r)) | (byte(g) << 8) | (byte(b) << 16);
}

inline std::uint32_t heightmapColor(int y, int minY, int maxY,
    HeightmapOverlayOptions const& options) noexcept {
    std::uint32_t rgb = options.flatColor & 0x00ffffffu;
    if (options.colorMode == 0) rgb = heightmapRampColor(y, minY, maxY);
    auto const alpha = static_cast<std::uint32_t>(
        std::clamp(options.opacity, 0.0f, 0.9f) * 255.0f + 0.5f);
    return (alpha << 24) | rgb;
}

// Circle of line segments in the XZ plane at a fixed Y (sampled shell).
inline void appendRangeCircle(std::vector<BorderLine>& lines, std::size_t budget,
    double centerX, double centerY, double centerZ, double radius,
    std::uint32_t color, int segments = 96) {
    if (!(radius > 0.0) || !std::isfinite(radius)) return;
    segments = std::clamp(segments, 16, 256);
    double const step = 6.283185307179586 / segments;
    double prevX = centerX + radius, prevZ = centerZ;
    for (int i = 1; i <= segments; ++i) {
        double const angle = step * i;
        double const x = centerX + radius * std::cos(angle);
        double const z = centerZ + radius * std::sin(angle);
        if (lines.size() < budget) {
            lines.push_back({static_cast<float>(prevX), static_cast<float>(centerY),
                static_cast<float>(prevZ), static_cast<float>(x),
                static_cast<float>(centerY), static_cast<float>(z), color});
        }
        prevX = x; prevZ = z;
    }
}

// Taxicab-distance boundary in blocks, drawn as a diamond on the XZ plane.
inline void appendTaxicabDiamond(std::vector<BorderLine>& lines, std::size_t budget,
    double centerX, double centerY, double centerZ, double distance,
    std::uint32_t color) {
    if (!(distance > 0.0)) return;
    std::array<std::array<double, 2>, 4> const corners{{
        {centerX + distance, centerZ}, {centerX, centerZ + distance},
        {centerX - distance, centerZ}, {centerX, centerZ - distance}}};
    for (std::size_t i = 0; i < corners.size() && lines.size() < budget; ++i) {
        auto const& a = corners[i];
        auto const& b = corners[(i + 1) % corners.size()];
        lines.push_back({static_cast<float>(a[0]), static_cast<float>(centerY),
            static_cast<float>(a[1]), static_cast<float>(b[0]),
            static_cast<float>(centerY), static_cast<float>(b[1]), color});
    }
}

// Chunk-boundary grid restricted to a taxicab chunk radius around the player's
// chunk. Used to display which chunks are inside the simulation/tick range.
inline void appendSimulationChunkGrid(std::vector<BorderLine>& lines, std::size_t budget,
    int centerChunkX, int centerChunkZ, int chunkRadius, float y,
    std::uint32_t color) {
    chunkRadius = std::clamp(chunkRadius, 0, 12);
    for (int dz = -chunkRadius; dz <= chunkRadius; ++dz) {
        int const span = chunkRadius - std::abs(dz);
        for (int dx = -span; dx <= span; ++dx) {
            float const x = static_cast<float>((centerChunkX + dx) * 16);
            float const z = static_cast<float>((centerChunkZ + dz) * 16);
            if (lines.size() < budget) lines.push_back({x, y, z, x + 16.0f, y, z, color});
            if (lines.size() < budget) lines.push_back({x, y, z + 16.0f, x + 16.0f, y, z + 16.0f, color});
            if (lines.size() < budget) lines.push_back({x, y, z, x, y, z + 16.0f, color});
            if (lines.size() < budget) lines.push_back({x + 16.0f, y, z, x + 16.0f, y, z + 16.0f, color});
        }
    }
}

// One block wireframe (12 edges), expanded slightly to avoid z-fighting.
inline void appendBlockWireframe(std::vector<BorderLine>& lines, std::size_t budget,
    int x, int y, int z, float expand, std::uint32_t color) {
    float const x0 = static_cast<float>(x) - expand, x1 = x + 1.0f + expand;
    float const y0 = static_cast<float>(y) - expand, y1 = y + 1.0f + expand;
    float const z0 = static_cast<float>(z) - expand, z1 = z + 1.0f + expand;
    auto add = [&](float ax, float ay, float az, float bx, float by, float bz) {
        if (lines.size() < budget) lines.push_back({ax, ay, az, bx, by, bz, color});
    };
    add(x0,y0,z0,x1,y0,z0); add(x1,y0,z0,x1,y0,z1); add(x1,y0,z1,x0,y0,z1); add(x0,y0,z1,x0,y0,z0);
    add(x0,y1,z0,x1,y1,z0); add(x1,y1,z0,x1,y1,z1); add(x1,y1,z1,x0,y1,z1); add(x0,y1,z1,x0,y1,z0);
    add(x0,y0,z0,x0,y1,z0); add(x1,y0,z0,x1,y1,z0); add(x1,y0,z1,x1,y1,z1); add(x0,y0,z1,x0,y1,z1);
}

// Slime chunk volume: wireframe box from minY to maxY plus optional top/bottom
// face grid lines so adjacent slime chunks read as one area.
inline void appendSlimeChunkBox(std::vector<BorderLine>& lines, std::size_t budget,
    int chunkX, int chunkZ, int minY, int maxY, bool showVolume,
    std::uint32_t edgeColor, std::uint32_t color) {
    float const x0 = static_cast<float>(chunkX * 16);
    float const z0 = static_cast<float>(chunkZ * 16);
    float const x1 = x0 + 16.0f, z1 = z0 + 16.0f;
    float const y0 = static_cast<float>(minY), y1 = static_cast<float>(maxY);
    auto add = [&](float ax, float ay, float az, float bx, float by, float bz, std::uint32_t c) {
        if (lines.size() < budget) lines.push_back({ax, ay, az, bx, by, bz, c});
    };
    // vertical corners
    add(x0,y0,z0,x0,y1,z0,edgeColor); add(x1,y0,z0,x1,y1,z0,edgeColor);
    add(x1,y0,z1,x1,y1,z1,edgeColor); add(x0,y0,z1,x0,y1,z1,edgeColor);
    // bottom and top rims
    add(x0,y0,z0,x1,y0,z0,color); add(x1,y0,z0,x1,y0,z1,color);
    add(x1,y0,z1,x0,y0,z1,color); add(x0,y0,z1,x0,y0,z0,color);
    add(x0,y1,z0,x1,y1,z0,color); add(x1,y1,z0,x1,y1,z1,color);
    add(x1,y1,z1,x0,y1,z1,color); add(x0,y1,z1,x0,y1,z0,color);
    if (showVolume) {
        float const yMid = static_cast<float>((minY + maxY) / 2);
        add(x0,yMid,z1,x0,yMid,z0,color); add(x1,yMid,z0,x1,yMid,z1,color);
    }
}

// Concave/box structure bounds.
inline void appendStructureBox(std::vector<BorderLine>& lines, std::size_t budget,
    int minX, int minY, int minZ, int maxX, int maxY, int maxZ,
    float expand, std::uint32_t color) {
    if (maxX < minX) std::swap(minX, maxX);
    if (maxY < minY) std::swap(minY, maxY);
    if (maxZ < minZ) std::swap(minZ, maxZ);
    float const x0 = minX - expand, x1 = maxX + 1.0f + expand;
    float const y0 = minY - expand, y1 = maxY + 1.0f + expand;
    float const z0 = minZ - expand, z1 = maxZ + 1.0f + expand;
    auto add = [&](float ax, float ay, float az, float bx, float by, float bz) {
        if (lines.size() < budget) lines.push_back({ax, ay, az, bx, by, bz, color});
    };
    add(x0,y0,z0,x1,y0,z0); add(x1,y0,z0,x1,y0,z1); add(x1,y0,z1,x0,y0,z1); add(x0,y0,z1,x0,y0,z0);
    add(x0,y1,z0,x1,y1,z0); add(x1,y1,z0,x1,y1,z1); add(x1,y1,z1,x0,y1,z1); add(x0,y1,z1,x0,y1,z0);
    add(x0,y0,z0,x0,y1,z0); add(x1,y0,z0,x1,y1,z0); add(x1,y0,z1,x1,y1,z1); add(x0,y0,z1,x0,y1,z1);
}

// ---------------------------------------------------------------------------
// 3D block grid. Mirrors MiniHUD OverlayRendererBlockGrid:
//   ALL      - lattice lines through the whole cube (all x/y, x/z, y/z pairs)
//   NON_AIR  - outline every non-air block inside the cube
//   ADJACENT - outline an air cell if any of its six neighbours is non-air
// The occupancy callback is evaluated only for loaded chunks (the runtime
// returns true for air outside loaded data and refuses to build that area).
struct BlockGridBuildStats {
    std::size_t cellsRead{};
    std::size_t blocks{};
    std::size_t lines{};
    bool truncated{};
};

template <typename IsAirFn>
inline BlockGridBuildStats appendBlockGrid3D(std::vector<BorderLine>& lines,
    std::size_t lineBudget, int centerX, int centerY, int centerZ,
    int radius, int verticalRadius, BlockGridMode mode,
    float expand, std::uint32_t color, IsAirFn&& isAir) {
    BlockGridBuildStats stats;
    radius = std::clamp(radius, 0, 64);
    verticalRadius = std::clamp(verticalRadius, 0, 64);
    if (lines.size() >= lineBudget) { stats.truncated = true; return stats; }
    if (mode == BlockGridMode::All) {
        // Same topology as renderLinesAll: one line along each axis for every
        // pair of the other two coordinates.
        float const x0 = static_cast<float>(centerX - radius), x1 = static_cast<float>(centerX + radius);
        float const y0 = static_cast<float>(centerY - verticalRadius), y1 = static_cast<float>(centerY + verticalRadius);
        float const z0 = static_cast<float>(centerZ - radius), z1 = static_cast<float>(centerZ + radius);
        for (int x = centerX - radius; x <= centerX + radius && !stats.truncated; ++x)
            for (int y = centerY - verticalRadius; y <= centerY + verticalRadius; ++y) {
                if (lines.size() >= lineBudget) { stats.truncated = true; break; }
                lines.push_back({static_cast<float>(x), static_cast<float>(y), z0,
                    static_cast<float>(x), static_cast<float>(y), z1, color});
            }
        for (int x = centerX - radius; x <= centerX + radius && !stats.truncated; ++x)
            for (int z = centerZ - radius; z <= centerZ + radius; ++z) {
                if (lines.size() >= lineBudget) { stats.truncated = true; break; }
                lines.push_back({static_cast<float>(x), y0, static_cast<float>(z),
                    static_cast<float>(x), y1, static_cast<float>(z), color});
            }
        for (int z = centerZ - radius; z <= centerZ + radius && !stats.truncated; ++z)
            for (int y = centerY - verticalRadius; y <= centerY + verticalRadius; ++y) {
                if (lines.size() >= lineBudget) { stats.truncated = true; break; }
                lines.push_back({x0, static_cast<float>(y), static_cast<float>(z),
                    x1, static_cast<float>(y), static_cast<float>(z), color});
            }
        stats.lines = lines.size();
        return stats;
    }
    for (int x = centerX - radius; x <= centerX + radius; ++x) {
        for (int z = centerZ - radius; z <= centerZ + radius; ++z) {
            for (int y = centerY - verticalRadius; y <= centerY + verticalRadius; ++y) {
                if (lines.size() >= lineBudget) { stats.truncated = true; return stats; }
                ++stats.cellsRead;
                bool const selfAir = isAir(x, y, z);
                bool emit = false;
                if (mode == BlockGridMode::NonAir) {
                    emit = !selfAir;
                } else if (selfAir) {
                    emit = !isAir(x, y + 1, z) || !isAir(x, y - 1, z)
                        || !isAir(x, y, z + 1) || !isAir(x, y, z - 1)
                        || !isAir(x + 1, y, z) || !isAir(x - 1, y, z);
                }
                if (!emit) continue;
                ++stats.blocks;
                appendBlockWireframe(lines, lineBudget, x, y, z, expand, color);
            }
        }
    }
    stats.lines = lines.size();
    return stats;
}

} // namespace praxis::companion
