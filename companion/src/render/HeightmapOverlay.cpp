#include "render/HeightmapOverlay.h"
#include "core/Settings.h"
#include "core/LightOverlayPolicy.h"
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
#include "mc/world/level/block/Block.h"
#include "mc/world/level/chunk/LevelChunk.h"
#include "mc/world/level/dimension/Dimension.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <variant>
#include <vector>

namespace praxis::companion {
namespace {
using TextureVariant = std::variant<std::monostate, mce::TexturePtr, mce::ClientTexture, mce::ServerTexture>;
struct Key {
    int x{}, z{};
    bool operator==(Key const&) const = default;
};
struct KeyHash {
    std::size_t operator()(Key const& key) const noexcept {
        auto h = std::hash<int>{}(key.x);
        h ^= std::hash<int>{}(key.z) + 0x9e3779b9u + (h << 6) + (h >> 2);
        return h;
    }
};

std::mutex heightmapMutex;
std::unordered_map<Key, int, KeyHash> heights;
std::unique_ptr<mce::Mesh> heightmapMesh;
std::unique_ptr<mce::MaterialPtr> heightmapMaterial;
std::optional<mce::TexturePtr> cachedTexture;
HeightmapOverlayOptions previousOptions{};
unsigned long long previousGeneration{};
int previousDimension{-1};
int anchorX{std::numeric_limits<int>::min()};
int anchorY{};
int anchorZ{};
std::size_t cursor{};
bool scanning{true};
bool meshDirty{true};
std::size_t scannedColumns{};
std::size_t clientHeightmapColumns{};
std::size_t fallbackColumns{};
bool loggedScan{};

OffscreenCaptureDescription const& emptyCapture() {
    using Storage = decltype(dragon::RenderMetadata::mOffscreenCaptureDescription);
    static Storage empty{};
    return empty.get();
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

void resetScan() {
    heights.clear();
    heightmapMesh.reset();
    cursor = 0;
    scanning = true;
    meshDirty = true;
    anchorX = std::numeric_limits<int>::min();
    scannedColumns = clientHeightmapColumns = fallbackColumns = 0;
    loggedScan = false;
    heightmapColumns.store(0, std::memory_order_relaxed);
    heightmapSource.store(0, std::memory_order_relaxed);
}

// Resolve the client heightmap column. BlockSource::getHeightmapPos is the
// SDK's typed client heightmap query; the returned Y is validated against the
// build extent and the block at that position decides whether the quad belongs
// at the first air cell or one block above a solid top. A bounded downward
// loaded-column scan is only used when the heightmap query returns an invalid
// value, and the UI labels that fallback separately.
bool resolveColumn(BlockSource& source, int x, int z, int playerY,
    HeightmapOverlayOptions const& options, int& top, bool& usedFallback) {
    auto* chunk = source.getChunk(ChunkPos{x >> 4, z >> 4});
    if (!chunk) return false;
    usedFallback = false;
    int y = 0;
    try {
        auto const pos = source.getHeightmapPos(BlockPos{x, 0, z});
        y = pos.y;
    } catch (...) {
        y = std::numeric_limits<int>::min();
    }
    if (y < -64 || y > 320) {
        if (!options.fallbackColumnScan) return false;
        usedFallback = true;
        y = std::numeric_limits<int>::min();
        int const start = std::min(320, playerY + 32);
        for (int candidate = start; candidate >= -64; --candidate) {
            if (!source.getBlock(BlockPos{x, candidate, z}).isAir()) {
                y = candidate + 1;
                break;
            }
        }
        if (y == std::numeric_limits<int>::min()) return false;
        top = std::clamp(y, -63, 320);
        return true;
    }
    if (y >= 320) {
        // The heightmap can point one past the highest build cell; never read
        // a block outside the build extent.
        top = 320;
        return true;
    }
    bool const atIsAir = source.getBlock(BlockPos{x, y, z}).isAir();
    top = std::clamp(atIsAir ? y : y + 1, -63, 320);
    return true;
}

void scan(BlockSource& source, HeightmapOverlayOptions const& options, int playerY) {
    std::size_t const side = static_cast<std::size_t>(options.radius * 2 + 1);
    std::size_t const total = side * side;
    auto const deadline = std::chrono::steady_clock::now() + std::chrono::microseconds(2000);
    for (int read = 0; read < options.scanBudget && cursor < total; ++read) {
        if (read && std::chrono::steady_clock::now() >= deadline) break;
        auto const index = cursor++;
        int dx{}, dz{};
        if (!lightColumnOffset(index, options.radius, dx, dz)) continue;
        if (dx * dx + dz * dz > options.radius * options.radius) continue;
        int const x = anchorX + dx;
        int const z = anchorZ + dz;
        ++scannedColumns;
        int top{};
        bool fallback{};
        if (!resolveColumn(source, x, z, playerY, options, top, fallback)) {
            meshDirty |= heights.erase(Key{x, z}) != 0;
            continue;
        }
        if (fallback) ++fallbackColumns; else ++clientHeightmapColumns;
        auto const key = Key{x, z};
        if (auto it = heights.find(key); it == heights.end() || it->second != top) {
            heights.insert_or_assign(key, top);
            meshDirty = true;
        }
    }
    if (cursor >= total) {
        scanning = false;
        heightmapColumns.store(static_cast<int>(heights.size()), std::memory_order_relaxed);
        heightmapSource.store(fallbackColumns ? 2 : clientHeightmapColumns ? 1 : 0,
            std::memory_order_relaxed);
        if (!loggedScan) {
            loggedScan = true;
            char message[224]{};
            std::snprintf(message, sizeof(message),
                "HeightmapOverlay scan: columns=%zu clientHeightmap=%zu fallback=%zu source=%s",
                heights.size(), clientHeightmapColumns, fallbackColumns,
                fallbackColumns ? "loaded-column-scan" : "client-heightmap");
            logGuiInfo(message);
        }
    }
}

void buildMesh(BaseActorRenderContext& context, HeightmapOverlayOptions const& options) {
    heightmapMesh.reset();
    meshDirty = false;
    if (heights.empty()) return;
    auto& tessellator = context.mScreenContext.tessellator;
    tessellator.begin(Tessellator::DebugContextCallback{}, mce::PrimitiveMode::QuadList,
        static_cast<int>(heights.size() * 4), false);
    int const minY = -64, maxY = 320;
    for (auto const& [key, top] : heights) {
        std::uint32_t const color = heightmapColor(top, minY, maxY, options);
        tessellator.color(
            static_cast<float>(color & 0xff) / 255.0f,
            static_cast<float>((color >> 8) & 0xff) / 255.0f,
            static_cast<float>((color >> 16) & 0xff) / 255.0f,
            static_cast<float>((color >> 24) & 0xff) / 255.0f);
        float const y = static_cast<float>(top) + options.surfaceOffset;
        float const x0 = static_cast<float>(key.x);
        float const z0 = static_cast<float>(key.z);
        float const x1 = x0 + 1.0f, z1 = z0 + 1.0f;
        // Same +Y winding as the verified block-face builder in
        // ShapeOverlayGeometry::addBlockFace (kUp).
        tessellator.vertex(x0, y, z1);
        tessellator.vertex(x1, y, z1);
        tessellator.vertex(x1, y, z0);
        tessellator.vertex(x0, y, z0);
    }
    auto mesh = std::make_unique<mce::Mesh>(tessellator.end(
        Tessellator::UploadMode::Buffered, "PraxisClientHeightmapSurface",
        SupplementaryFieldAutoGenerationMode{0}));
    if (mesh && mesh->isValid()) heightmapMesh = std::move(mesh);
}
} // namespace

void renderHeightmapOverlay(BaseActorRenderContext& context, bool alphaLayer) {
    std::lock_guard lock(heightmapMutex);
    auto current = settings();
    auto const& options = current->shapeOverlay.heightmap;
    if (!options.enabled) {
        heightmapMesh.reset();
        heights.clear();
        heightmapColumns.store(0, std::memory_order_relaxed);
        heightmapSource.store(0, std::memory_order_relaxed);
        return;
    }
    auto* player = context.mClientInstance.getLocalPlayer();
    auto* renderer = context.mClientInstance.getLevelRenderer();
    auto const& impl = context.mImpl.get();
    if (!player || !renderer || !impl || !renderer->mLevelRendererPlayer) return;

    if (!heightmapMaterial || !heightmapMaterial->mRenderMaterialInfoPtr.get())
        heightmapMaterial = std::make_unique<mce::MaterialPtr>(
            mce::RenderMaterialGroup::common(), HashedString{"selection_overlay"});
    if (!heightmapMaterial || !heightmapMaterial->mRenderMaterialInfoPtr.get()) return;

    auto const generation = worldGeneration.load(std::memory_order_acquire);
    int const dimension = static_cast<int>(player->getDimensionId());
    Vec3 const position = player->getPosition();
    int const px = blockFloor(position.x);
    int const py = blockFloor(position.y);
    int const pz = blockFloor(position.z);

    if (!alphaLayer) {
        if (previousOptions != options || previousGeneration != generation
            || previousDimension != dimension
            || std::abs(px - anchorX) > 4 || std::abs(pz - anchorZ) > 4
            || std::abs(py - anchorY) > 8 || anchorX == std::numeric_limits<int>::min()) {
            resetScan();
            previousOptions = options;
            previousGeneration = generation;
            previousDimension = dimension;
            anchorX = px; anchorY = py; anchorZ = pz;
        }
        if (scanning) {
            auto& source = player->getDimensionBlockSource();
            scan(source, options, py);
        }
        if (meshDirty && !scanning) buildMesh(context, options);
        return;
    }

    if (!heightmapMesh || !heightmapMesh->isValid()) return;
    auto texture = whiteTexture(*renderer);
    if (std::holds_alternative<std::monostate>(texture)) return;
    Vec3 const camera = impl->mCameraPosition.get();
    auto matrix = context.mScreenContext.camera.worldMatrixStack.get().push(false);
    matrix.mat->translate(-camera.x, -camera.y, -camera.z);
    heightmapMesh->renderMesh(context.mScreenContext, *heightmapMaterial, texture, 0,
        heightmapMesh->mVertexCount.get().value_or(0u), emptyCapture(), nullptr);
}

void clearHeightmapOverlay() noexcept {
    std::lock_guard lock(heightmapMutex);
    resetScan();
    heightmapMaterial.reset();
    cachedTexture.reset();
    previousOptions = {};
    previousGeneration = 0;
    previousDimension = -1;
}
} // namespace praxis::companion
