#pragma once
// MiniHUD-style technical shapes: pure block-aligned geometry only.
//
// The rasterisation follows the upstream MiniHUD shape renderers
// (maruohon/minihud @ ornithe/1.12.2, ShapeCircleBase / ShapeCircle /
// ShapeSphereBlocky / ShapeRenderType) instead of approximating a circle with
// a smooth polyline:
//   * the shape is a set of whole block positions whose centres are on, or
//     closest to, the requested radius (isPositionOnOrInsideRing),
//   * a boundary walk enumerates the ring positions for every layer,
//   * only faces between a shape block and a non-shape neighbour are emitted,
//   * OUTER_EDGE / INNER_EDGE / FULL_BLOCK decide which of those faces are
//     visible, matching ShapeRenderType semantics.
// Java renders those faces twice (polygon fill and GL_LINE); we emit the same
// faces as triangles and their four boundary edges as lines.
//
// No game object is touched here and no server-only value is invented: the
// spawn/despawn circles and the block grid are explicit user-configured
// reference/data visualisations, never a claim about server rules.
#include "core/ChunkBorderGeometry.h"
#include "core/TechnicalOverlayPolicy.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <compare>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace praxis::companion {

enum class ShapeKind : int { Sphere = 0, Cylinder = 1, Box = 2, Circle = 3 };
// Mirrors MiniHUD's ShapeRenderType (outer_edge / inner_edge / full_block).
enum class ShapeRenderMode : int { OuterEdge = 0, InnerEdge = 1, FullBlock = 2 };
// Mirrors MaLiLib's BlockSnap: block centre, block corner, or the raw double.
enum class ShapeBlockSnap : int { Center = 0, Corner = 1, None = 2 };
// mainAxis values are absolute directions, not just an axis, so a circle can
// also extend towards -Y / -X / -Z like MiniHUD's Direction mainAxis.
enum class ShapeAxis : int { Up = 0, Down = 1, East = 2, West = 3, South = 4, North = 5 };

// Named shapes live in a dynamic list. 128 is a memory/serialization safety
// bound for a single world bucket, not the old arbitrary 32-entry array cap;
// empty entries are reused and the renderer enforces its own face budget.
inline constexpr std::size_t maxNamedShapes = 128;
inline constexpr std::size_t maxShapeBlocks = 65536;
inline constexpr int maxShapeRadius = 1024;
inline constexpr int maxShapeHeight = 260;
// Hard upper bound for the automatic budget. One face is 2 triangles and 4
// line vertices; 65,536 faces is already a very heavy mesh, so shapes above it
// are intentionally LOD-clipped nearest-first with an explicit UI warning.
inline constexpr std::size_t maxAutoShapeFaces = 65536;

struct ShapeDefinition {
    std::string name{};
    bool enabled{true};
    int kind{static_cast<int>(ShapeKind::Sphere)};
    bool followPlayer{true};
    float x{}, y{}, z{};
    float radius{16.0f};
    float height{16.0f};
    float width{16.0f};
    float depth{16.0f};
    // Retained for old configs only; block rasterisation does not use a
    // smooth-circle segment count. Validated but otherwise ignored.
    int segments{48};
    float offsetY{0.0f};
    // Packed ABGR. Default is MiniHUD's shapeSphereBlocky / shapeCircle
    // colour #6030B0B0.
    std::uint32_t color{0x60B0B030u};
    int mode{static_cast<int>(ShapeRenderMode::OuterEdge)};
    int axis{static_cast<int>(ShapeAxis::Up)};
    int snap{static_cast<int>(ShapeBlockSnap::Center)};
    bool operator==(ShapeDefinition const&) const = default;
};

struct ShapeOverlayOptions {
    bool enabled{};
    // Compatibility only: render the old flat single shape until it is
    // converted into a named entry. New configurations leave this false.
    bool legacySingleShape{};
    int selectedShape{};
    // Dynamic named list. One empty template entry is kept by default so older
    // config documents have a complete element schema to merge into.
    std::vector<ShapeDefinition> shapes{ShapeDefinition{}};
    // Legacy single-shape fields remain for config compatibility and are used
    // as a fallback only while no named shape is enabled.
    int kind{static_cast<int>(ShapeKind::Circle)};
    float radius{16.0f};
    float height{16.0f};
    float width{16.0f};
    float depth{16.0f};
    int segments{48};
    float offsetY{0.0f};
    std::uint32_t color{0x60B0B030u};
    bool showReferenceRanges{};
    float despawnRadius{128.0f};
    float spawnRadius{24.0f};
    std::uint32_t despawnColor{0x605040A0u};
    std::uint32_t spawnColor{0x605040A0u};
    // Maximum emitted block faces per overlay. Lines/triangles are derived
    // from this bound (4 edges / 2 triangles per face).
    int lineBudget{8192};
    // Recommended default: derive the per-shape face allowance from the shape
    // itself (capped by the hard safety bound) instead of silently clipping an
    // ordinary radius-16 sphere at the old 1024-face default. Manual budgets
    // remain available for users who explicitly want a lower draw bound.
    bool autoFaceBudget{true};
    // A real block grid on the surface around the player, a MiniHUD technical
    // overlay implemented from client data only.
    bool blockGridEnabled{};
    int blockGridRadius{8};
    float blockGridOffset{0.01f};
    std::uint32_t blockGridColor{0x60FFFFFFu};
    // MiniHUD BlockGridMode: 0 ALL, 1 NON_AIR, 2 ADJACENT. Vertical extent is
    // explicit so the old flat feet-plane grid can be converted safely.
    int blockGridMode{static_cast<int>(BlockGridMode::Adjacent)};
    int blockGridVerticalRadius{4};
    int blockGridLineBudget{4096};
    // Bedrock-specific technical overlays. These live inside the per-world /
    // dimension MiniHUD options so they are restored with the shape list.
    SlimeChunkOverlayOptions slimeChunks{};
    HeightmapOverlayOptions heightmap{};
    SimulationOverlayOptions simulation{};
    StructureBoundsOptions structures{};
    bool operator==(ShapeOverlayOptions const&) const = default;
};

inline bool validShapeName(std::string const& name) noexcept {
    if (name.empty() || name.size() > 32) return false;
    for (unsigned char c : name) if (c < 32 || c == 127) return false;
    return true;
}

inline bool validShapeDefinition(ShapeDefinition const& s) noexcept {
    auto bounded = [](float value, float low, float high) {
        return std::isfinite(value) && value >= low && value <= high;
    };
    if (!validShapeName(s.name)) return false;
    if (s.kind < 0 || s.kind > 3 || s.mode < 0 || s.mode > 2) return false;
    if (s.segments < 12 || s.segments > 128) return false;
    if (s.axis < 0 || s.axis > 5 || s.snap < 0 || s.snap > 2) return false;
    if (!bounded(s.radius, 1.0f, static_cast<float>(maxShapeRadius))
        || !bounded(s.height, 1.0f, static_cast<float>(maxShapeHeight))
        || !bounded(s.width, 1.0f, static_cast<float>(maxShapeRadius) * 2.0f)
        || !bounded(s.depth, 1.0f, static_cast<float>(maxShapeRadius) * 2.0f)
        || !bounded(s.offsetY, -128.0f, 256.0f)) return false;
    if (!s.followPlayer
        && (!bounded(s.x, -30000000.0f, 30000000.0f)
            || !bounded(s.y, -512.0f, 512.0f)
            || !bounded(s.z, -30000000.0f, 30000000.0f))) return false;
    return true;
}

inline bool validShapeOverlayOptions(ShapeOverlayOptions const& o) noexcept {
    auto bounded = [](float value, float low, float high) {
        return std::isfinite(value) && value >= low && value <= high;
    };
    if (o.kind < 0 || o.kind > 3) return false;
    if (o.segments < 12 || o.segments > 128) return false;
    if (o.lineBudget < 64 || o.lineBudget > 65536) return false;
    if (!bounded(o.radius, 1.0f, static_cast<float>(maxShapeRadius))
        || !bounded(o.height, 1.0f, static_cast<float>(maxShapeHeight))
        || !bounded(o.width, 1.0f, static_cast<float>(maxShapeRadius) * 2.0f)
        || !bounded(o.depth, 1.0f, static_cast<float>(maxShapeRadius) * 2.0f)
        || !bounded(o.offsetY, -128.0f, 256.0f)) return false;
    if (!bounded(o.despawnRadius, 1.0f, 1024.0f) || !bounded(o.spawnRadius, 1.0f, 1024.0f)) return false;
    if (o.blockGridRadius < 0 || o.blockGridRadius > 32) return false;
    if (!bounded(o.blockGridOffset, 0.0f, 0.5f)) return false;
    if (o.blockGridMode < 0 || o.blockGridMode > 2) return false;
    if (o.blockGridVerticalRadius < 0 || o.blockGridVerticalRadius > 32) return false;
    if (o.blockGridLineBudget < 256 || o.blockGridLineBudget > 65536) return false;
    if (!validSlimeChunkOptions(o.slimeChunks)) return false;
    if (!validHeightmapOverlayOptions(o.heightmap)) return false;
    if (!validSimulationOverlayOptions(o.simulation)) return false;
    if (!validStructureBoundsOptions(o.structures)) return false;
    if (o.selectedShape < 0 || o.shapes.size() > maxNamedShapes) return false;
    if (!o.shapes.empty() && o.selectedShape >= static_cast<int>(o.shapes.size())) return false;
    for (auto const& shape : o.shapes) {
        if (shape.name.empty()) continue;
        if (!validShapeDefinition(shape)) return false;
    }
    return true;
}

struct ShapeTriangle {
    float ax{}, ay{}, az{}, bx{}, by{}, bz{}, cx{}, cy{}, cz{};
    std::uint32_t color{};
};
struct ShapeBlock {
    int x{}, y{}, z{};
    bool operator==(ShapeBlock const&) const = default;
    auto operator<=>(ShapeBlock const&) const = default;
};
struct ShapeGeometry {
    std::vector<BorderLine> lines;
    std::vector<ShapeTriangle> triangles;
    // Deterministic (sorted) block positions, exposed for regression tests and
    // for the shape editor's "blocks" readout.
    std::vector<ShapeBlock> blocks;
    std::size_t faces{};
    // Explicit generator limits: a huge shape must never disappear partially
    // without reporting that fact to the UI.
    bool blockLimitReached{};
    bool faceLimitReached{};
    // Exact number of faces the configured shapes wanted to draw. `faces` is
    // what the effective budget allowed; the UI compares the two.
    std::size_t requestedFaces{};
    std::size_t requestedBlocks{};
};

// ---------------------------------------------------------------------------
// Direction helpers (Minecraft direction order: down, up, north, south, west,
// east). Kept local to the geometry module so no SDK header leaks into tests.

namespace shape_detail {
struct Offset { int x, y, z; };
inline constexpr std::array<Offset, 6> offsets{{
    {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}
}};
inline constexpr int kDown = 0, kUp = 1, kNorth = 2, kSouth = 3, kWest = 4, kEast = 5;

inline int horizontalNext(int dir) {
    switch (dir) {
    case kNorth: return kWest;
    case kWest: return kSouth;
    case kSouth: return kEast;
    case kEast:
    default: return kNorth;
    }
}
// Mirror of ShapeCircleBase.getNextDirRotatingVertical. The returned cycle is
// expressed only for the four directions that lie in the plane whose normal is
// mainAxis; the other two directions are never produced.
inline int verticalNext(int dir, int mainAxis) {
    int const axisKind = mainAxis == kUp || mainAxis == kDown ? 0
        : mainAxis == kEast || mainAxis == kWest ? 1 : 2;
    if (axisKind == 0) {
        switch (dir) {
        case kNorth: return kDown;
        case kDown: return kSouth;
        case kSouth: return kUp;
        case kUp:
        default: return kNorth;
        }
    }
    if (axisKind == 1) {
        switch (dir) {
        case kSouth: return kDown;
        case kDown: return kNorth;
        case kNorth: return kUp;
        case kUp:
        default: return kSouth;
        }
    }
    switch (dir) {
    case kEast: return kDown;
    case kDown: return kWest;
    case kWest: return kUp;
    case kUp:
    default: return kEast;
    }
}

inline Offset axisOffset(int axis) { return offsets[static_cast<std::size_t>(axis)]; }

// ShapeAxis is a display/config enum (Up, Down, East, ...), while the direction
// table follows Minecraft's down/up/north/south/west/east order. Convert once.
inline int axisDirection(int axis) {
    switch (static_cast<ShapeAxis>(std::clamp(axis, 0, 5))) {
    case ShapeAxis::Up: return kUp;
    case ShapeAxis::Down: return kDown;
    case ShapeAxis::East: return kEast;
    case ShapeAxis::West: return kWest;
    case ShapeAxis::South: return kSouth;
    case ShapeAxis::North: return kNorth;
    }
    return kUp;
}

inline bool isHorizontalAxis(int axis) { return axis == kUp || axis == kDown; }

inline std::array<double, 3> snappedCenter(ShapeDefinition const& shape,
                                           float playerX, float playerY, float playerZ) {
    double x = shape.followPlayer ? playerX : shape.x;
    double y = (shape.followPlayer ? playerY : shape.y) + shape.offsetY;
    double z = shape.followPlayer ? playerZ : shape.z;
    if (shape.snap == static_cast<int>(ShapeBlockSnap::Center)) {
        x = std::floor(x) + 0.5;
        y = std::floor(y);
        z = std::floor(z) + 0.5;
    } else if (shape.snap == static_cast<int>(ShapeBlockSnap::Corner)) {
        x = std::floor(x);
        y = std::floor(y);
        z = std::floor(z);
    }
    return {x, y, z};
}

inline bool pointOnOrInsideRing(int bx, int by, int bz, int outsideDir, int mainAxis,
                                std::array<double, 3> const& center, double radiusSq,
                                bool sphere) {
    auto const side = offsets[static_cast<std::size_t>(outsideDir)];
    double x = static_cast<double>(bx) + 0.5;
    double y = static_cast<double>(by) + 0.5;
    double z = static_cast<double>(bz) + 0.5;
    if (!sphere) {
        if (mainAxis == kUp || mainAxis == kDown) y = center[1];
        else if (mainAxis == kEast || mainAxis == kWest) x = center[0];
        else z = center[2];
    }
    double dx = x - center[0], dy = y - center[1], dz = z - center[2];
    double const diff = radiusSq - (dx * dx + dy * dy + dz * dz);
    if (diff > 0.0) return true;

    double ax = static_cast<double>(bx + side.x) + 0.5;
    double ay = static_cast<double>(by + side.y) + 0.5;
    double az = static_cast<double>(bz + side.z) + 0.5;
    if (!sphere) {
        if (mainAxis == kUp || mainAxis == kDown) ay = center[1];
        else if (mainAxis == kEast || mainAxis == kWest) ax = center[0];
        else az = center[2];
    }
    dx = ax - center[0]; dy = ay - center[1]; dz = az - center[2];
    double const diffAdj = radiusSq - (dx * dx + dy * dy + dz * dz);
    return diffAdj > 0.0 && std::abs(diff) < std::abs(diffAdj);
}

// A bounded, sorted block set with constant-time membership.
class BlockSet {
public:
    bool insert(int x, int y, int z) {
        if (items_.size() >= maxShapeBlocks) { overflowed_ = true; return false; }
        auto [it, inserted] = items_.insert(ShapeBlock{x, y, z});
        (void)it;
        return inserted;
    }
    bool contains(int x, int y, int z) const {
        return items_.find(ShapeBlock{x, y, z}) != items_.end();
    }
    std::size_t size() const { return items_.size(); }
    bool overflowed() const { return overflowed_; }
    auto const& items() const { return items_; }
private:
    std::set<ShapeBlock> items_;
    bool overflowed_{};
};

inline void addLine(std::vector<BorderLine>& lines, std::size_t budget,
                    float x0, float y0, float z0, float x1, float y1, float z1,
                    std::uint32_t color) {
    if (lines.size() < budget) lines.push_back({x0, y0, z0, x1, y1, z1, color});
}

// ShapeCircleBase.movePositionToRing: walk along `dir` while the current cell is
// on/inside the ring, then keep the last inside cell.
inline bool movePositionToRing(BlockSet& positions, int& x, int& y, int& z,
                               int dir, int mainAxis, std::array<double, 3> const& center,
                               double radiusSq, bool sphere, double radius) {
    auto const side = offsets[static_cast<std::size_t>(dir)];
    int const failsafeMax = static_cast<int>(radius) + 5;
    int failsafe = 0;
    int xNext = x, yNext = y, zNext = z;
    while (pointOnOrInsideRing(xNext, yNext, zNext, dir, mainAxis, center, radiusSq, sphere)
           && ++failsafe < failsafeMax) {
        x = xNext; y = yNext; z = zNext;
        xNext += side.x; yNext += side.y; zNext += side.z;
    }
    if (failsafe > 0) {
        positions.insert(x, y, z);
        return true;
    }
    return false;
}

inline int getNextPositionOnHorizontalRing(BlockSet& positions, int& x, int& y, int& z,
                                           int dir, std::array<double, 3> const& center,
                                           double radiusSq, bool sphere) {
    int dirOut = dir;
    int ccw90 = horizontalNext(dir);
    for (int i = 0; i < 4; ++i) {
        auto const side = offsets[static_cast<std::size_t>(dir)];
        int nx = x + side.x;
        int nz = z + side.z;
        if (pointOnOrInsideRing(nx, y, nz, dir, kUp, center, radiusSq, sphere)) {
            x = nx; z = nz;
            return dirOut;
        }
        auto const diagonal = offsets[static_cast<std::size_t>(ccw90)];
        nx += diagonal.x;
        nz += diagonal.z;
        if (pointOnOrInsideRing(nx, y, nz, dir, kUp, center, radiusSq, sphere)) {
            x = nx; z = nz;
            return dirOut;
        }
        dirOut = dir;
        dir = horizontalNext(dir);
        ccw90 = horizontalNext(dir);
    }
    return -1;
}

inline int getNextPositionOnVerticalRing(BlockSet& positions, int& x, int& y, int& z,
                                         int dir, int mainAxis,
                                         std::array<double, 3> const& center,
                                         double radiusSq, bool sphere) {
    int dirOut = dir;
    int ccw90 = verticalNext(dir, mainAxis);
    for (int i = 0; i < 4; ++i) {
        auto const side = offsets[static_cast<std::size_t>(dir)];
        int nx = x + side.x, ny = y + side.y, nz = z + side.z;
        if (pointOnOrInsideRing(nx, ny, nz, dir, mainAxis, center, radiusSq, sphere)) {
            x = nx; y = ny; z = nz;
            return dirOut;
        }
        auto const diagonal = offsets[static_cast<std::size_t>(ccw90)];
        nx += diagonal.x; ny += diagonal.y; nz += diagonal.z;
        if (pointOnOrInsideRing(nx, ny, nz, dir, mainAxis, center, radiusSq, sphere)) {
            x = nx; y = ny; z = nz;
            return dirOut;
        }
        dirOut = dir;
        dir = verticalNext(dir, mainAxis);
        ccw90 = verticalNext(dir, mainAxis);
    }
    return -1;
}

inline void addPositionsOnHorizontalRing(BlockSet& positions, int cx, int cy, int cz, int startDir,
                                         std::array<double, 3> const& center, double radiusSq,
                                         double radius, bool sphere) {
    int x = cx, y = cy, z = cz;
    if (!movePositionToRing(positions, x, y, z, startDir, kUp, center, radiusSq, sphere, radius))
        return;
    int const firstX = x, firstY = y, firstZ = z;
    int dir = startDir;
    int const failsafe = static_cast<int>(2.5 * 3.14159265358979323846 * radius) + 4;
    for (int i = 0; i < failsafe; ++i) {
        dir = getNextPositionOnHorizontalRing(positions, x, y, z, dir, center, radiusSq, sphere);
        if (dir < 0 || (x == firstX && y == firstY && z == firstZ)) break;
        (void)positions.insert(x, y, z);
    }
}

inline void addPositionsOnVerticalRing(BlockSet& positions, int cx, int cy, int cz, int startDir,
                                       int mainAxis, std::array<double, 3> const& center,
                                       double radiusSq, double radius, bool sphere) {
    int x = cx, y = cy, z = cz;
    if (!movePositionToRing(positions, x, y, z, startDir, mainAxis, center, radiusSq, sphere, radius))
        return;
    int const firstX = x, firstY = y, firstZ = z;
    int dir = startDir;
    int const failsafe = static_cast<int>(2.5 * 3.14159265358979323846 * radius) + 4;
    for (int i = 0; i < failsafe; ++i) {
        dir = getNextPositionOnVerticalRing(positions, x, y, z, dir, mainAxis, center, radiusSq, sphere);
        if (dir < 0 || (x == firstX && y == firstY && z == firstZ)) break;
        (void)positions.insert(x, y, z);
    }
}

inline void addTriangle(ShapeGeometry& geometry, std::size_t budget,
                        double ax, double ay, double az, double bx, double by, double bz,
                        double cx, double cy, double cz, std::uint32_t color) {
    if (geometry.triangles.size() < budget)
        geometry.triangles.push_back({static_cast<float>(ax), static_cast<float>(ay),
            static_cast<float>(az), static_cast<float>(bx), static_cast<float>(by),
            static_cast<float>(bz), static_cast<float>(cx), static_cast<float>(cy),
            static_cast<float>(cz), color});
}

// Emit the four edges and two triangles of one block face. Vertices follow
// MaLiLib ShapeRenderUtils.renderBlockPosSideQuad exactly (expand = 0).
inline void addBlockFace(ShapeGeometry& geometry, ShapeBlock const& pos, int side,
                         std::size_t lineBudget, std::size_t triangleBudget,
                         std::uint32_t color, bool lines, bool faces) {
    double const minX = pos.x, minY = pos.y, minZ = pos.z;
    double const maxX = pos.x + 1.0, maxY = pos.y + 1.0, maxZ = pos.z + 1.0;
    std::array<std::array<double, 3>, 4> quad{};
    switch (side) {
    case kDown:
        quad = {{{maxX, minY, maxZ}, {minX, minY, maxZ}, {minX, minY, minZ}, {maxX, minY, minZ}}};
        break;
    case kUp:
        quad = {{{minX, maxY, maxZ}, {maxX, maxY, maxZ}, {maxX, maxY, minZ}, {minX, maxY, minZ}}};
        break;
    case kNorth:
        quad = {{{maxX, minY, minZ}, {minX, minY, minZ}, {minX, maxY, minZ}, {maxX, maxY, minZ}}};
        break;
    case kSouth:
        quad = {{{minX, minY, maxZ}, {maxX, minY, maxZ}, {maxX, maxY, maxZ}, {minX, maxY, maxZ}}};
        break;
    case kWest:
        quad = {{{minX, minY, minZ}, {minX, minY, maxZ}, {minX, maxY, maxZ}, {minX, maxY, minZ}}};
        break;
    case kEast:
    default:
        quad = {{{maxX, minY, maxZ}, {maxX, minY, minZ}, {maxX, maxY, minZ}, {maxX, maxY, maxZ}}};
        break;
    }
    if (faces) {
        addTriangle(geometry, triangleBudget, quad[0][0], quad[0][1], quad[0][2],
            quad[1][0], quad[1][1], quad[1][2], quad[2][0], quad[2][1], quad[2][2], color);
        addTriangle(geometry, triangleBudget, quad[0][0], quad[0][1], quad[0][2],
            quad[2][0], quad[2][1], quad[2][2], quad[3][0], quad[3][1], quad[3][2], color);
    }
    if (lines) {
        for (int edge = 0; edge < 4; ++edge) {
            auto const& a = quad[static_cast<std::size_t>(edge)];
            auto const& b = quad[static_cast<std::size_t>((edge + 1) % 4)];
            addLine(geometry.lines, lineBudget, static_cast<float>(a[0]), static_cast<float>(a[1]),
                static_cast<float>(a[2]), static_cast<float>(b[0]), static_cast<float>(b[1]),
                static_cast<float>(b[2]), color);
        }
    }
}

// ShapeCircleBase.renderPositions: only faces touching a non-shape cell exist.
// OUTER_EDGE keeps faces whose neighbour is outside the ring; INNER_EDGE keeps
// faces whose neighbour is on/inside it; FULL_BLOCK keeps every exposed face.
inline void renderBlockPositions(ShapeGeometry& geometry, BlockSet const& positions,
                                 int mainAxis, std::array<double, 3> const& center,
                                 double radiusSq, bool sphere, int mode,
                                 std::size_t faceBudget, std::uint32_t color) {
    bool const full = mode == static_cast<int>(ShapeRenderMode::FullBlock);
    bool const outer = mode == static_cast<int>(ShapeRenderMode::OuterEdge);
    bool const inner = mode == static_cast<int>(ShapeRenderMode::InnerEdge);
    std::size_t const lineBudget = faceBudget * 4 + 64;
    std::size_t const triangleBudget = faceBudget * 2 + 64;
    std::size_t faces = 0;
    // When the face budget cannot cover the whole shape, emit the cells nearest
    // the anchor first so the visible/important part survives. This mirrors the
    // "prioritise nearby visible portions" requirement instead of dropping a
    // lexicographically arbitrary far tail.
    std::vector<ShapeBlock const*> ordered;
    ordered.reserve(positions.size());
    for (auto const& pos : positions.items()) ordered.push_back(&pos);
    if (positions.size() > faceBudget / 4) {
        std::stable_sort(ordered.begin(), ordered.end(), [&](ShapeBlock const* a, ShapeBlock const* b) {
            auto const dist = [&](ShapeBlock const* p) {
                double const dx = p->x + 0.5 - center[0];
                double const dy = p->y + 0.5 - center[1];
                double const dz = p->z + 0.5 - center[2];
                return dx * dx + dy * dy + dz * dz;
            };
            return dist(a) < dist(b);
        });
    }
    for (auto const* block : ordered) {
        auto const& pos = *block;
        if (faces >= faceBudget) { geometry.faceLimitReached = true; break; }
        geometry.blocks.push_back(pos);
        for (int side = 0; side < 6; ++side) {
            if (faces >= faceBudget) break;
            auto const offset = offsets[static_cast<std::size_t>(side)];
            if (positions.contains(pos.x + offset.x, pos.y + offset.y, pos.z + offset.z)) continue;
            bool render = full;
            if (!full) {
                bool const onOrIn = pointOnOrInsideRing(pos.x + offset.x, pos.y + offset.y,
                    pos.z + offset.z, side, mainAxis, center, radiusSq, sphere);
                render = (outer && !onOrIn) || (inner && onOrIn);
            }
            if (!render) continue;
            addBlockFace(geometry, pos, side, lineBudget, triangleBudget, color, true, true);
            ++faces;
            ++geometry.faces;
        }
    }
}

// Count the faces renderBlockPositions would emit for this block set and mode
// without building vertices. Only exposed faces are considered; the ring
// classification is identical to the renderer.
inline std::size_t countRenderableFaces(BlockSet const& positions, int mainAxis,
                                        std::array<double, 3> const& center,
                                        double radiusSq, bool sphere, int mode) {
    bool const full = mode == static_cast<int>(ShapeRenderMode::FullBlock);
    bool const outer = mode == static_cast<int>(ShapeRenderMode::OuterEdge);
    bool const inner = mode == static_cast<int>(ShapeRenderMode::InnerEdge);
    std::size_t faces = 0;
    for (auto const& pos : positions.items()) {
        for (int side = 0; side < 6; ++side) {
            auto const offset = offsets[static_cast<std::size_t>(side)];
            if (positions.contains(pos.x + offset.x, pos.y + offset.y, pos.z + offset.z)) continue;
            bool render = full;
            if (!full) {
                bool const onOrIn = pointOnOrInsideRing(pos.x + offset.x, pos.y + offset.y,
                    pos.z + offset.z, side, mainAxis, center, radiusSq, sphere);
                render = (outer && !onOrIn) || (inner && onOrIn);
            }
            if (render) ++faces;
        }
    }
    return faces;
}

inline void appendShapeBlocks(BlockSet& blocks, ShapeDefinition const& shape,
                              float playerX, float playerY, float playerZ,
                              std::array<double, 3>& centerOut) {
    auto const center = snappedCenter(shape, playerX, playerY, playerZ);
    centerOut = center;
    int const baseX = static_cast<int>(std::floor(center[0]));
    int const baseY = static_cast<int>(std::floor(center[1]));
    int const baseZ = static_cast<int>(std::floor(center[2]));
    double const radius = std::clamp(static_cast<double>(shape.radius), 1.0,
        static_cast<double>(maxShapeRadius));
    double const radiusSq = radius * radius;
    int const mainAxis = axisDirection(shape.axis);
    auto const axisStep = axisOffset(mainAxis);
    int const height = std::clamp(static_cast<int>(std::lround(shape.height)), 1, maxShapeHeight);

    switch (static_cast<ShapeKind>(shape.kind)) {
    case ShapeKind::Circle:
        // One block layer, exactly MiniHUD's ShapeCircle with height = 1.
        if (isHorizontalAxis(mainAxis))
            addPositionsOnHorizontalRing(blocks, baseX, baseY, baseZ, kNorth, center, radiusSq, radius, false);
        else
            addPositionsOnVerticalRing(blocks, baseX, baseY, baseZ, kUp, mainAxis, center, radiusSq, radius, false);
        break;

    case ShapeKind::Cylinder:
        // ShapeCircle with height: the same circle rasterised once per layer.
        for (int layer = 0; layer < height; ++layer) {
            int const cx = baseX + axisStep.x * layer;
            int const cy = baseY + axisStep.y * layer;
            int const cz = baseZ + axisStep.z * layer;
            if (isHorizontalAxis(mainAxis))
                addPositionsOnHorizontalRing(blocks, cx, cy, cz, kNorth, center, radiusSq, radius, false);
            else
                addPositionsOnVerticalRing(blocks, cx, cy, cz, kUp, mainAxis, center, radiusSq, radius, false);
        }
        break;

    case ShapeKind::Sphere: {
        // ShapeSphereBlocky: one horizontal and one vertical ring through the
        // centre, then the +-i rings for each offset, all at block resolution.
        addPositionsOnHorizontalRing(blocks, baseX, baseY, baseZ, kEast, center, radiusSq, radius, true);
        addPositionsOnVerticalRing(blocks, baseX, baseY, baseZ, kUp, kEast, center, radiusSq, radius, true);
        int const limit = static_cast<int>(radius) + 1;
        for (int i = 1; i <= limit; ++i) {
            addPositionsOnHorizontalRing(blocks, baseX, baseY - i, baseZ, kEast, center, radiusSq, radius, true);
            addPositionsOnHorizontalRing(blocks, baseX, baseY + i, baseZ, kEast, center, radiusSq, radius, true);
            addPositionsOnVerticalRing(blocks, baseX - i, baseY, baseZ, kUp, kEast, center, radiusSq, radius, true);
            addPositionsOnVerticalRing(blocks, baseX + i, baseY, baseZ, kUp, kEast, center, radiusSq, radius, true);
            if (blocks.size() >= maxShapeBlocks) break;
        }
        break;
    }

    case ShapeKind::Box: {
        // Praxis extension, still block-aligned: a one-block-thick hollow box
        // shell. Width/depth/height are block counts, centred on the anchor.
        int const width = std::clamp(static_cast<int>(std::lround(shape.width)), 1, maxShapeRadius * 2);
        int const depth = std::clamp(static_cast<int>(std::lround(shape.depth)), 1, maxShapeRadius * 2);
        int const heightBlocks = std::clamp(static_cast<int>(std::lround(shape.height)), 1, maxShapeHeight);
        int const x0 = baseX - width / 2;
        int const z0 = baseZ - depth / 2;
        int const y0 = baseY;
        for (int y = 0; y < heightBlocks; ++y) {
            for (int x = 0; x < width; ++x) {
                for (int z = 0; z < depth; ++z) {
                    bool const boundary = x == 0 || x == width - 1 || z == 0 || z == depth - 1
                        || y == 0 || y == heightBlocks - 1;
                    if (!boundary) continue;
                    blocks.insert(x0 + x, y0 + y, z0 + z);
                    if (blocks.size() >= maxShapeBlocks) break;
                }
                if (blocks.size() >= maxShapeBlocks) break;
            }
            if (blocks.size() >= maxShapeBlocks) break;
        }
        break;
    }
    }
}

} // namespace shape_detail

// Build one named shape at an explicit anchor. `playerX/Y/Z` is the player's
// block position for follow=true, otherwise the captured shape coordinates.
inline void appendShape(ShapeGeometry& geometry, ShapeDefinition const& shape,
                        float playerX, float playerY, float playerZ,
                        std::size_t faceBudget, bool autoBudget = false) {
    if (!shape.enabled || shape.name.empty() || !validShapeDefinition(shape)) return;
    shape_detail::BlockSet blocks;
    std::array<double, 3> center{};
    shape_detail::appendShapeBlocks(blocks, shape, playerX, playerY, playerZ, center);
    if (blocks.size() == 0) return;
    geometry.blockLimitReached |= blocks.overflowed();
    geometry.requestedBlocks += blocks.size();
    double const radius = std::clamp(static_cast<double>(shape.radius), 1.0,
        static_cast<double>(maxShapeRadius));
    // A box has no circular ring to classify: its shell is already one block
    // thick, so every exposed face is a real outer surface.
    int const mode = static_cast<ShapeKind>(shape.kind) == ShapeKind::Box
        ? static_cast<int>(ShapeRenderMode::FullBlock) : shape.mode;
    int const mainAxis = shape_detail::axisDirection(shape.axis);
    // Count the faces this shape actually needs. The automatic budget uses the
    // exact count (capped by the caller's remaining hard bound), so an ordinary
    // sphere is never clipped by an unrelated legacy default, while a manual
    // budget still truncates as the user requested.
    std::size_t const required = shape_detail::countRenderableFaces(
        blocks, mainAxis, center, radius * radius,
        static_cast<ShapeKind>(shape.kind) == ShapeKind::Sphere, mode);
    geometry.requestedFaces += required;
    std::size_t const allowance = autoBudget ? std::min(required, faceBudget) : faceBudget;
    shape_detail::renderBlockPositions(geometry, blocks, mainAxis,
        center, radius * radius, static_cast<ShapeKind>(shape.kind) == ShapeKind::Sphere,
        mode, allowance, shape.color);
    if (geometry.faces < geometry.requestedFaces) geometry.faceLimitReached = true;
    else geometry.faceLimitReached = false;
}

inline void appendBlockGrid(ShapeGeometry& geometry, float playerX, float playerY, float playerZ,
                            ShapeOverlayOptions const& options, std::size_t faceBudget) {
    if (!options.blockGridEnabled || options.blockGridRadius <= 0) return;
    int const x0 = static_cast<int>(std::floor(playerX));
    int const y = static_cast<int>(std::floor(playerY));
    int const z0 = static_cast<int>(std::floor(playerZ));
    int const radius = std::clamp(options.blockGridRadius, 1, 32);
    double const yLine = static_cast<double>(y) + options.blockGridOffset;
    std::size_t const lineBudget = geometry.lines.size() + static_cast<std::size_t>(faceBudget) * 4;
    for (int offset = -radius; offset <= radius; ++offset) {
        float const x = static_cast<float>(x0 + offset);
        float const z = static_cast<float>(z0 + offset);
        shape_detail::addLine(geometry.lines, lineBudget, x, static_cast<float>(yLine),
            static_cast<float>(z0 - radius), x, static_cast<float>(yLine),
            static_cast<float>(z0 + radius), options.blockGridColor);
        shape_detail::addLine(geometry.lines, lineBudget, static_cast<float>(x0 - radius),
            static_cast<float>(yLine), z, static_cast<float>(x0 + radius),
            static_cast<float>(yLine), z, options.blockGridColor);
    }
}

inline ShapeGeometry makeShapeGeometry(float playerX, float playerY, float playerZ,
                                       ShapeOverlayOptions const& o) {
    ShapeGeometry geometry;
    if (!validShapeOverlayOptions(o)) return geometry;
    // Auto mode derives the allowance from each shape's exact exposed-face
    // count, bounded by the hard safety cap. Manual mode keeps the user's face
    // budget exactly. Reference circles keep a proportional line allowance.
    bool const autoBudget = o.autoFaceBudget;
    std::size_t const totalBudget = autoBudget
        ? maxAutoShapeFaces : static_cast<std::size_t>(o.lineBudget);
    std::size_t const referenceLineBudget = totalBudget * 4 + 64;
    bool anyNamed{};
    if (o.enabled) {
        for (auto const& shape : o.shapes) {
            if (shape.name.empty() || !shape.enabled) continue;
            anyNamed = true;
            if (geometry.faces >= totalBudget) {
                geometry.faceLimitReached = true;
                break;
            }
            appendShape(geometry, shape, playerX, playerY, playerZ,
                totalBudget - geometry.faces, autoBudget);
        }
        if (!anyNamed && o.legacySingleShape) {
            // Legacy compatibility: one shape described by the old flat fields.
            ShapeDefinition legacy;
            legacy.name = "legacy";
            legacy.enabled = true;
            legacy.kind = o.kind;
            legacy.followPlayer = true;
            legacy.radius = o.radius;
            legacy.height = o.height;
            legacy.width = o.width;
            legacy.depth = o.depth;
            legacy.segments = o.segments;
            legacy.offsetY = o.offsetY;
            legacy.color = o.color;
            legacy.mode = static_cast<int>(ShapeRenderMode::OuterEdge);
            legacy.axis = static_cast<int>(ShapeAxis::Up);
            legacy.snap = static_cast<int>(ShapeBlockSnap::Center);
            appendShape(geometry, legacy, playerX, playerY, playerZ,
                totalBudget, autoBudget);
        }
        if (o.showReferenceRanges) {
        // Reference circles are visual aids configured by the user, not values
        // read from the server. A small vertical sample keeps them visible over
        // the block-aligned shapes.
        int const segments = std::clamp(o.segments, 12, 128);
        auto circle = [&](double radius, std::uint32_t color) {
            double const step = 6.283185307179586 / segments;
            double prevX = playerX + radius, prevZ = playerZ;
            std::size_t const budget = geometry.lines.size() + referenceLineBudget;
            for (int i = 1; i <= segments; ++i) {
                double const angle = step * i;
                double const x = playerX + radius * std::cos(angle);
                double const z = playerZ + radius * std::sin(angle);
                shape_detail::addLine(geometry.lines, budget, static_cast<float>(prevX),
                    playerY + o.offsetY, static_cast<float>(prevZ), static_cast<float>(x),
                    playerY + o.offsetY, static_cast<float>(z), color);
                prevX = x; prevZ = z;
            }
        };
        circle(o.despawnRadius, o.despawnColor);
        circle(o.spawnRadius, o.spawnColor);
        }
    }
    // The block grid is rendered by the dedicated 3D technical overlay
    // (TechnicalOverlays.cpp); keeping the old feet-plane geometry here would
    // double draw it and silently disagree with the selected mode.
    return geometry;
}

// Backwards-compatible line-only view used by policy tests.
inline std::vector<BorderLine> makeShapeLines(float playerX, float playerY, float playerZ,
                                              ShapeOverlayOptions const& o) {
    return makeShapeGeometry(playerX, playerY, playerZ, o).lines;
}
} // namespace praxis::companion
