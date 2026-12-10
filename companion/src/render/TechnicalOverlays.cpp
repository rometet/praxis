#include "render/TechnicalOverlays.h"
#include "core/Settings.h"
#include "core/TechnicalOverlayPolicy.h"
#include "gui/GuiBridge.h"

#include "mc/client/game/IClientInstance.h"
#include "mc/client/gui/screens/ScreenContext.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/client/renderer/RenderMaterialGroup.h"
#include "mc/client/renderer/SupplementaryFieldAutoGenerationMode.h"
#include "mc/client/renderer/Tessellator.h"
#include "mc/client/renderer/TextureGroup.h"
#include "mc/client/renderer/game/LevelRenderer.h"
#include "mc/deps/core/file/PathView.h"
#include "mc/deps/core/resource/ResourceLocation.h"
#include "mc/deps/core/string/HashedString.h"
#include "mc/deps/core_graphics/TextureSetLayerType.h"
#include "mc/deps/minecraft_renderer/framebuilder/dragon/RenderMetadata.h"
#include "mc/deps/minecraft_renderer/renderer/BedrockTextureData.h"
#include "mc/deps/minecraft_renderer/renderer/IsMissingTexture.h"
#include "mc/deps/minecraft_renderer/renderer/MaterialPtr.h"
#include "mc/deps/minecraft_renderer/renderer/Mesh.h"
#include "mc/deps/minecraft_renderer/renderer/TexturePtr.h"
#include "mc/deps/minecraft_renderer/resources/ClientTexture.h"
#include "mc/deps/minecraft_renderer/resources/ServerTexture.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/level/BlockPos.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/ChunkPos.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/chunk/LevelChunk.h"
#include "mc/world/level/dimension/Dimension.h"
#include "mc/world/level/levelgen/structure/BoundingBox.h"
#include "mc/world/level/levelgen/v1/HardcodedSpawnAreaType.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <variant>
#include <vector>

namespace praxis::companion {
namespace {
using TextureVariant = std::variant<std::monostate, mce::TexturePtr, mce::ClientTexture, mce::ServerTexture>;

std::mutex technicalMutex;
std::unique_ptr<mce::Mesh> staticMesh;
std::unique_ptr<mce::Mesh> gridMesh;
std::unique_ptr<mce::MaterialPtr> lineMaterial;
std::optional<mce::TexturePtr> cachedTexture;
bool cachedDepthTest{true};

ShapeOverlayOptions previousOptions{};
unsigned long long previousGeneration{};
int previousDimension{-1};
int previousStaticX{std::numeric_limits<int>::min()};
int previousStaticY{};
int previousStaticZ{};
int previousGridX{std::numeric_limits<int>::min()};
int previousGridY{};
int previousGridZ{};
int previousStructureChunkX{std::numeric_limits<int>::min()};
int previousStructureChunkZ{std::numeric_limits<int>::min()};

struct StructureBox {
    int minX{}, minY{}, minZ{}, maxX{}, maxY{}, maxZ{};
    int type{};
};
std::vector<StructureBox> structureBoxes;
std::size_t scannedStructureChunks{};
std::size_t loadedStructureChunks{};
bool structureScanValid{};
bool loggedStructureUnavailable{};

OffscreenCaptureDescription const& emptyCapture() {
    using Storage = decltype(dragon::RenderMetadata::mOffscreenCaptureDescription);
    static Storage empty{};
    return empty.get();
}

void setLineColor(Tessellator& tessellator, std::uint32_t color) {
    tessellator.color(
        static_cast<float>(color & 0xff) / 255.0f,
        static_cast<float>((color >> 8) & 0xff) / 255.0f,
        static_cast<float>((color >> 16) & 0xff) / 255.0f,
        static_cast<float>((color >> 24) & 0xff) / 255.0f
    );
}

TextureVariant whiteTexture(LevelRenderer& renderer) {
    if (cachedTexture && cachedTexture->mClientTexture
        && cachedTexture->mClientTexture->mIsMissingTexture != IsMissingTexture::Yes)
        return *cachedTexture;
    cachedTexture.reset();
    auto const& group = renderer.mTextureGroup.get();
    if (!group) return {};
    auto texture = group->getTexture(
        ResourceLocation{Core::PathView{"textures/ui/white_background"}}, false,
        std::nullopt, cg::TextureSetLayerType::Color
    );
    if (!texture.mClientTexture || texture.mClientTexture->mIsMissingTexture == IsMissingTexture::Yes)
        return {};
    cachedTexture = std::move(texture);
    return *cachedTexture;
}

bool chunkLoaded(BlockSource& source, int blockX, int blockZ) {
    return source.getChunk(ChunkPos{blockX >> 4, blockZ >> 4}) != nullptr;
}

std::unique_ptr<mce::Mesh> buildLineMesh(BaseActorRenderContext& context,
    std::vector<BorderLine> const& lines, char const* name) {
    if (lines.empty()) return {};
    auto& tessellator = context.mScreenContext.tessellator;
    tessellator.begin(Tessellator::DebugContextCallback{}, mce::PrimitiveMode::LineList,
        static_cast<int>(lines.size() * 2), false);
    for (auto const& line : lines) {
        setLineColor(tessellator, line.color);
        tessellator.vertex(line.x0, line.y0, line.z0);
        tessellator.vertex(line.x1, line.y1, line.z1);
    }
    auto mesh = std::make_unique<mce::Mesh>(tessellator.end(
        Tessellator::UploadMode::Buffered, name,
        SupplementaryFieldAutoGenerationMode{0}));
    if (!mesh || !mesh->isValid()) return {};
    return mesh;
}

void resetCaches() {
    staticMesh.reset();
    gridMesh.reset();
    structureBoxes.clear();
    structureScanValid = false;
    previousStaticX = std::numeric_limits<int>::min();
    previousGridX = std::numeric_limits<int>::min();
    previousStructureChunkX = std::numeric_limits<int>::min();
    previousStructureChunkZ = std::numeric_limits<int>::min();
    scannedStructureChunks = loadedStructureChunks = 0;
    technicalStructureAreas.store(0, std::memory_order_relaxed);
    technicalStructureChunks.store(0, std::memory_order_relaxed);
    technicalSlimeChunks.store(0, std::memory_order_relaxed);
    technicalBlockGridLines.store(0, std::memory_order_relaxed);
    technicalOverlayTruncated.store(false, std::memory_order_relaxed);
}

// Read the client LevelChunk hardcoded spawning areas (fortress, witch hut,
// monument, outpost, village). These are the only structure bounds a client
// chunk can expose; when the vector is empty we report "no data", never "no
// structure".
void refreshStructureCache(BlockSource& source, int playerX, int playerZ,
    StructureBoundsOptions const& options) {
    int const cx = playerX >> 4;
    int const cz = playerZ >> 4;
    if (structureScanValid && cx == previousStructureChunkX && cz == previousStructureChunkZ)
        return;
    previousStructureChunkX = cx;
    previousStructureChunkZ = cz;
    structureBoxes.clear();
    scannedStructureChunks = loadedStructureChunks = 0;
    structureScanValid = true;
    if (!options.showLoadedSpawningAreas) return;
    constexpr int radius = 4;
    for (int dz = -radius; dz <= radius; ++dz) {
        for (int dx = -radius; dx <= radius; ++dx) {
            ++scannedStructureChunks;
            auto* chunk = source.getChunk(ChunkPos{cx + dx, cz + dz});
            if (!chunk) continue;
            ++loadedStructureChunks;
            auto const& areas = chunk->mSpawningAreas.get();
            for (auto const& area : areas) {
                auto const& box = area.aabb.get();
                auto const type = static_cast<int>(area.type);
                if (type == static_cast<int>(HardcodedSpawnAreaType::None)) continue;
                structureBoxes.push_back({
                    box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z, type});
                if (structureBoxes.size() >= 64) break;
            }
            if (structureBoxes.size() >= 64) break;
        }
        if (structureBoxes.size() >= 64) break;
    }
    technicalStructureAreas.store(static_cast<int>(structureBoxes.size()), std::memory_order_relaxed);
    technicalStructureChunks.store(static_cast<int>(loadedStructureChunks), std::memory_order_relaxed);
    if (structureBoxes.empty() && !loggedStructureUnavailable) {
        loggedStructureUnavailable = true;
        logGuiInfo("TechnicalOverlay: loaded client chunks expose no hardcoded spawning areas; "
                   "structure bounds stay manual and are labelled as manual");
    }
}

std::vector<BorderLine> buildStaticLines(BlockSource& source, Vec3 const& position,
    ShapeOverlayOptions const& options, int simulationChunks, int simulationSource) {
    std::vector<BorderLine> lines;
    std::size_t const budget = 32768;
    int const px = blockFloor(position.x);
    int const py = blockFloor(position.y);
    int const pz = blockFloor(position.z);

    if (options.slimeChunks.enabled) {
        auto const& slime = options.slimeChunks;
        int const pcx = px >> 4, pcz = pz >> 4;
        int const radius = std::clamp(slime.radiusChunks, 1, 32);
        int count = 0;
        for (int dz = -radius; dz <= radius; ++dz) {
            for (int dx = -radius; dx <= radius; ++dx) {
                int const cx = pcx + dx, cz = pcz + dz;
                if (!isBedrockSlimeChunk(cx, cz)) continue;
                if (!chunkLoaded(source, cx * 16 + 8, cz * 16 + 8)) continue;
                appendSlimeChunkBox(lines, budget, cx, cz, slime.minY, slime.maxY,
                    slime.showVolume, slime.edgeColor, slime.color);
                ++count;
            }
        }
        technicalSlimeChunks.store(count, std::memory_order_relaxed);
    } else {
        technicalSlimeChunks.store(0, std::memory_order_relaxed);
    }

    if (options.simulation.enabled) {
        auto const& sim = options.simulation;
        technicalSimulationChunks.store(simulationChunks, std::memory_order_relaxed);
        technicalSimulationSource.store(simulationSource, std::memory_order_relaxed);
        auto const ranges = bedrockSpawnRanges(simulationChunks);
        float const y = static_cast<float>(py) + 0.05f;
        if (sim.showChunkTickGrid && ranges.taxicabLimited) {
            appendSimulationChunkGrid(lines, budget, px >> 4, pz >> 4,
                ranges.taxicabChunkLimit, y, sim.tickColor);
        }
        if (sim.showSpawnRange) {
            appendRangeCircle(lines, budget, position.x, y, position.z,
                ranges.minSpawn, sim.spawnColor);
            appendRangeCircle(lines, budget, position.x, y, position.z,
                ranges.maxSpawn, sim.spawnColor);
            if (ranges.taxicabLimited)
                appendTaxicabDiamond(lines, budget, position.x, y, position.z,
                    ranges.taxicabChunkLimit * 16.0, sim.spawnColor);
        }
        if (sim.showRandomDespawnRange) {
            appendRangeCircle(lines, budget, position.x, y, position.z,
                ranges.minRandomDespawn, sim.despawnColor);
            appendRangeCircle(lines, budget, position.x, y, position.z,
                ranges.maxRandomDespawn, sim.despawnColor);
        }
        if (sim.showImmediateDespawnRange) {
            appendRangeCircle(lines, budget, position.x, y, position.z,
                ranges.immediateDespawn, sim.immediateColor);
        }
    } else {
        technicalSimulationChunks.store(-1, std::memory_order_relaxed);
        technicalSimulationSource.store(0, std::memory_order_relaxed);
    }

    // Manual bounds are always explicitly separate from the loaded-chunk data.
    if (options.structures.manualEnabled) {
        auto const& s = options.structures;
        appendStructureBox(lines, budget, s.manualMinX, s.manualMinY, s.manualMinZ,
            s.manualMaxX, s.manualMaxY, s.manualMaxZ, 0.02f, s.manualColor);
    }
    if (options.structures.enabled && options.structures.showLoadedSpawningAreas) {
        for (auto const& box : structureBoxes) {
            appendStructureBox(lines, budget, box.minX, box.minY, box.minZ,
                box.maxX, box.maxY, box.maxZ, 0.02f, options.structures.loadedColor);
        }
    }
    return lines;
}

std::vector<BorderLine> buildGridLines(BlockSource& source, Vec3 const& position,
    ShapeOverlayOptions const& options) {
    std::vector<BorderLine> lines;
    if (!options.blockGridEnabled) {
        technicalBlockGridLines.store(0, std::memory_order_relaxed);
        technicalOverlayTruncated.store(false, std::memory_order_relaxed);
        return lines;
    }
    int const px = blockFloor(position.x);
    int const py = blockFloor(position.y);
    int const pz = blockFloor(position.z);
    int const radius = std::clamp(options.blockGridRadius, 1, 32);
    int const vertical = std::clamp(options.blockGridVerticalRadius, 0, 32);
    std::size_t const budget = static_cast<std::size_t>(
        std::clamp(options.blockGridLineBudget, 256, 65536));
    int lastChunkX = std::numeric_limits<int>::min();
    int lastChunkZ = std::numeric_limits<int>::min();
    LevelChunk* chunk{};
    auto isAir = [&](int x, int y, int z) {
        if (y < -64 || y > 319) return true; // outside the loaded build extent
        int const cx = x >> 4, cz = z >> 4;
        if (cx != lastChunkX || cz != lastChunkZ) {
            lastChunkX = cx; lastChunkZ = cz;
            chunk = source.getChunk(ChunkPos{cx, cz});
        }
        if (!chunk) return true;
        return source.getBlock(BlockPos{x, y, z}).isAir();
    };
    auto const stats = appendBlockGrid3D(lines, budget, px, py, pz, radius, vertical,
        static_cast<BlockGridMode>(std::clamp(options.blockGridMode, 0, 2)),
        0.001f, options.blockGridColor, isAir);
    technicalBlockGridLines.store(static_cast<int>(lines.size()), std::memory_order_relaxed);
    technicalOverlayTruncated.store(stats.truncated, std::memory_order_relaxed);
    return lines;
}

int resolveSimulationChunks(LocalPlayer& player, SimulationOverlayOptions const& options,
    int& sourceKind) {
    if (options.useClientTickRange) {
        try {
            auto const value = static_cast<int>(player.getLevel().getChunkTickRange());
            if (value >= 4 && value <= 12) { sourceKind = 1; return value; }
        } catch (...) {
        }
    }
    sourceKind = 2;
    return std::clamp(options.manualSimulationChunks, 4, 12);
}
} // namespace

void renderTechnicalOverlays(BaseActorRenderContext& context, bool alphaLayer) {
    std::lock_guard lock(technicalMutex);
    auto current = settings();
    auto const& shape = current->shapeOverlay;
    bool const active = shape.slimeChunks.enabled || shape.simulation.enabled
        || shape.structures.enabled || shape.blockGridEnabled;
    if (!active) {
        staticMesh.reset();
        gridMesh.reset();
        resetCaches();
        return;
    }
    auto* levelRenderer = context.mClientInstance.getLevelRenderer();
    auto* player = context.mClientInstance.getLocalPlayer();
    auto const& impl = context.mImpl.get();
    if (!levelRenderer || !player || !impl || !levelRenderer->mLevelRendererPlayer) return;

    bool const depthTest = true;
    if (!lineMaterial || !lineMaterial->mRenderMaterialInfoPtr.get() || cachedDepthTest != depthTest) {
        cachedDepthTest = depthTest;
        lineMaterial = std::make_unique<mce::MaterialPtr>(
            mce::RenderMaterialGroup::common(), HashedString{"selection_box"});
    }
    if (!lineMaterial || !lineMaterial->mRenderMaterialInfoPtr.get()) return;
    auto texture = whiteTexture(*levelRenderer);
    if (std::holds_alternative<std::monostate>(texture)) return;

    Vec3 const position = player->getPosition();
    auto const generation = worldGeneration.load(std::memory_order_acquire);
    int const dimension = static_cast<int>(player->getDimensionId());
    bool const configChanged = previousOptions != shape;
    bool const worldChanged = generation != previousGeneration || dimension != previousDimension;
    int const px = blockFloor(position.x);
    int const py = blockFloor(position.y);
    int const pz = blockFloor(position.z);

    if (!alphaLayer) {
        BlockSource& source = player->getDimensionBlockSource();
        int simulationSource = 0;
        int const simulationChunks = resolveSimulationChunks(*player, shape.simulation, simulationSource);

        // Structure data is re-read only when the player's chunk changes.
        if (configChanged) structureScanValid = false;
        refreshStructureCache(source, px, pz, shape.structures);

        if (configChanged || worldChanged || std::abs(px - previousStaticX) > 0
            || std::abs(py - previousStaticY) > 1 || std::abs(pz - previousStaticZ) > 0
            || previousStaticX == std::numeric_limits<int>::min()) {
            auto lines = buildStaticLines(source, position, shape, simulationChunks, simulationSource);
            staticMesh = buildLineMesh(context, lines, "PraxisTechnicalOverlaysStatic");
            previousStaticX = px; previousStaticY = py; previousStaticZ = pz;
        }
        // The 3D grid is only regenerated after the upstream-style 8 block
        // movement threshold; it is by far the most expensive overlay.
        if (configChanged || worldChanged || previousGridX == std::numeric_limits<int>::min()
            || std::abs(px - previousGridX) > 8 || std::abs(py - previousGridY) > 8
            || std::abs(pz - previousGridZ) > 8) {
            auto lines = buildGridLines(source, position, shape);
            gridMesh = buildLineMesh(context, lines, "PraxisTechnicalOverlaysBlockGrid");
            previousGridX = px; previousGridY = py; previousGridZ = pz;
        }
        previousOptions = shape;
        previousGeneration = generation;
        previousDimension = dimension;
        return;
    }

    Vec3 const camera = impl->mCameraPosition.get();
    auto matrix = context.mScreenContext.camera.worldMatrixStack.get().push(false);
    matrix.mat->translate(-camera.x, -camera.y, -camera.z);
    auto draw = [&](std::unique_ptr<mce::Mesh>& mesh) {
        if (!mesh || !mesh->isValid()) return;
        mesh->renderMesh(context.mScreenContext, *lineMaterial, texture, 0,
            mesh->mVertexCount.get().value_or(0u), emptyCapture(), nullptr);
    };
    draw(staticMesh);
    draw(gridMesh);
}

void clearTechnicalOverlays() noexcept {
    std::lock_guard lock(technicalMutex);
    resetCaches();
    lineMaterial.reset();
    cachedTexture.reset();
    previousOptions = {};
    previousGeneration = 0;
    previousDimension = -1;
    loggedStructureUnavailable = false;
}
} // namespace praxis::companion
