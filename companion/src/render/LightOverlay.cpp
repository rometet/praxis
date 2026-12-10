#include "render/LightOverlay.h"
#include "core/OverlayLabelBasis.h"
#include "core/Settings.h"
#include "gui/GuiBridge.h"
#include "font/CorporateLogoFont.h"

#include "mc/client/game/IClientInstance.h"
#include "mc/client/gui/screens/ScreenContext.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/client/renderer/RenderMaterialGroup.h"
#include "mc/client/renderer/SupplementaryFieldAutoGenerationMode.h"
#include "mc/client/renderer/Tessellator.h"
#include "mc/client/renderer/TextureGroup.h"
#include "mc/client/renderer/game/LevelRenderer.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/deps/core/file/PathView.h"
#include "mc/deps/core/resource/ResourceLocation.h"
#include "mc/deps/core/string/HashedString.h"
#include "mc/deps/core_graphics/TextureSetLayerType.h"
#include "mc/deps/shared_types/v1_26_20/block/MaterialType.h"
#include "mc/deps/minecraft_renderer/framebuilder/dragon/RenderMetadata.h"
#include "mc/deps/minecraft_renderer/renderer/Mesh.h"
#include "mc/deps/minecraft_renderer/renderer/MaterialPtr.h"
#include "mc/deps/minecraft_renderer/renderer/BedrockTextureData.h"
#include "mc/deps/minecraft_renderer/renderer/TexturePtr.h"
#include "mc/deps/minecraft_renderer/renderer/IsMissingTexture.h"
#include "mc/deps/minecraft_renderer/resources/ClientTexture.h"
#include "mc/deps/minecraft_renderer/resources/ServerTexture.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/level/BlockPos.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/BrightnessPair.h"
#include "mc/world/level/dimension/Dimension.h"
#include "mc/world/level/material/Material.h"
#include "mc/common/client/renderer/helpers/MeshHelpers.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <variant>
#include <vector>

namespace praxis::companion {
namespace {
struct Key {
    int x{}, y{}, z{};
    bool operator==(Key const&) const = default;
};
struct KeyHash {
    std::size_t operator()(Key const& key) const noexcept {
        auto h = std::hash<int>{}(key.x);
        h ^= std::hash<int>{}(key.y) + 0x9e3779b9u + (h << 6) + (h >> 2);
        h ^= std::hash<int>{}(key.z) + 0x9e3779b9u + (h << 6) + (h >> 2);
        return h;
    }
};
using TextureVariant = std::variant<std::monostate, mce::TexturePtr, mce::ClientTexture, mce::ServerTexture>;
std::mutex lightMutex;
std::unordered_map<Key, LightSample, KeyHash> samples;
std::unique_ptr<mce::Mesh> lightMesh;
std::unique_ptr<mce::Mesh> lightOutlineMesh;
std::unique_ptr<mce::MaterialPtr> lightMaterial;
std::optional<mce::TexturePtr> lightTexture;
LightOverlayOptions previousOptions{};
Vec3 anchorPosition{};
int anchorX{}, anchorY{}, anchorZ{};
std::size_t cursor{};
bool anchorValid{}, scanning{true}, meshDirty{};
unsigned long long previousGeneration{};
std::chrono::steady_clock::time_point nextRefresh{};
std::size_t scannedCells{};
std::size_t surfaceCells{};
std::size_t brightnessReads{};
std::size_t brightnessFailures{};
bool scanSummaryLogged{};
bool meshSummaryLogged{};
bool lightDepthTest{true};

void resetScan() {
    samples.clear(); lightMesh.reset(); lightOutlineMesh.reset(); cursor = 0;
    anchorValid = false; scanning = true; meshDirty = true; nextRefresh = {};
    scannedCells = surfaceCells = brightnessReads = brightnessFailures = 0;
    scanSummaryLogged = false; meshSummaryLogged = false;
}

TextureVariant whiteTexture(LevelRenderer& renderer) {
    if (lightTexture && lightTexture->mClientTexture
        && lightTexture->mClientTexture->mIsMissingTexture != IsMissingTexture::Yes)
        return *lightTexture;
    lightTexture.reset();
    auto const& group = renderer.mTextureGroup.get();
    if (!group) return {};
    auto texture = group->getTexture(ResourceLocation{Core::PathView{"textures/ui/white_background"}},
                                     false, std::nullopt, cg::TextureSetLayerType::Color);
    if (!texture.mClientTexture || texture.mClientTexture->mIsMissingTexture == IsMissingTexture::Yes)
        return {};
    lightTexture = std::move(texture);
    return *lightTexture;
}

OffscreenCaptureDescription const& emptyCapture() {
    using Storage = decltype(dragon::RenderMetadata::mOffscreenCaptureDescription);
    static Storage empty{};
    return empty.get();
}

// Bedrock spawn-surface classification from the loaded block state instead of
// a Java block-name list. A hostile mob needs two air cells and a solid,
// non-liquid floor that provides full top support. Block::_isSolid and
// Block::canProvideFullSupport are typed 26.60 SDK calls; material Water/Lava
// (and plants/fire/portal) can never be a floor even when their collision is
// non-empty.
bool usableFloor(BlockSource& source, BlockPos const& feet, LightOverlayOptions const& options) {
    BlockPos const floorPos{feet.x, feet.y - 1, feet.z};
    BlockPos const headPos{feet.x, feet.y + 1, feet.z};
    Block const& above = source.getBlock(feet);
    if (!above.isAir()) return false;
    if (!source.getBlock(headPos).isAir()) return false;
    if (!options.onlyTopSurface) return true;
    Block const& floor = source.getBlock(floorPos);
    if (floor.isAir()) return false;
    auto const material = floor.getMaterial().mType;
    using SharedTypes::v1_26_20::MaterialType;
    if (material == MaterialType::Water || material == MaterialType::Lava
        || material == MaterialType::Fire || material == MaterialType::Portal
        || material == MaterialType::Bubble || material == MaterialType::Plant
        || material == MaterialType::StructureVoid)
        return false;
    if (!floor._isSolid()) return false;
    return floor.canProvideFullSupport(1);
}

void prune(int x, int y, int z, LightOverlayOptions const& options) {
    for (auto it = samples.begin(); it != samples.end();) {
        if (!lightInRange(it->second, x, y, z, options)) it = samples.erase(it);
        else ++it;
    }
    meshDirty = true;
}

void scan(BlockSource& source, LightOverlayOptions const& options) {
    auto const side = static_cast<std::size_t>(options.range * 2 + 1);
    auto const total = side * side * lightVerticalOffsets.size();
    auto const deadline = std::chrono::steady_clock::now() + std::chrono::microseconds(1500);
    for (int read = 0; read < options.scanBudget && cursor < total; ++read) {
        if (read && std::chrono::steady_clock::now() >= deadline) break;
        auto const index = cursor++;
        int dx{}, dz{};
        if (!lightColumnOffset(index / lightVerticalOffsets.size(), options.range, dx, dz)) continue;
        int const x = anchorX + dx;
        int const y = anchorY + lightVerticalOffsets[index % lightVerticalOffsets.size()] + 1;
        int const z = anchorZ + dz;
        Key const key{x, y, z};
        BlockPos const lightPos{x, y, z};
        ++scannedCells;
        if (!source.hasChunksAt(lightPos, 0, false)) {
            meshDirty |= samples.erase(key) != 0; continue;
        }
        BlockPos const floorPos{x, y - 1, z};
        if (!source.hasChunksAt(floorPos, 0, false)
            || !source.hasChunksAt(lightPos, 1, false)
            || !usableFloor(source, lightPos, options)) {
            meshDirty |= samples.erase(key) != 0; continue;
        }
        ++surfaceCells;
        std::optional<LightSample> readSample;
        try {
            auto const brightness = source.getBrightnessPair(lightPos);
            int const sky = brightness.sky.get().mValue;
            int const block = brightness.block.get().mValue;
            if (sky >= 0 && sky <= 15 && block >= 0 && block <= 15)
                readSample = LightSample{x, y, z, static_cast<std::uint8_t>(sky), static_cast<std::uint8_t>(block)};
        } catch (...) {
            ++brightnessFailures;
        }
        if (!readSample) {
            meshDirty |= samples.erase(key) != 0; continue;
        }
        ++brightnessReads;
        LightSample const sample = *readSample;
        if (displayLight(sample, options)) {
            if (auto it = samples.find(key); it == samples.end() || it->second != sample) {
                samples.insert_or_assign(key, sample); meshDirty = true;
            }
        } else meshDirty |= samples.erase(key) != 0;
    }
    if (cursor >= total) {
        scanning = false;
        nextRefresh = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
        if (!scanSummaryLogged) {
            scanSummaryLogged = true;
            char message[256]{};
            sprintf_s(message,
                "LightOverlay scan complete: cells=%zu surfaces=%zu brightness=%zu failures=%zu samples=%zu",
                scannedCells, surfaceCells, brightnessReads, brightnessFailures, samples.size());
            logGuiInfo(message);
        }
    }
}

struct LabelQuad {
    Vec3 a{}, b{}, c{}, d{};
    std::uint32_t color{0xFFF4FAFFu};
};

void setQuadColor(Tessellator& tessellator, std::uint32_t color, float opacity = 1.0f) {
    tessellator.color(static_cast<float>(color & 0xff) / 255.0f,
        static_cast<float>((color >> 8) & 0xff) / 255.0f,
        static_cast<float>((color >> 16) & 0xff) / 255.0f,
        static_cast<float>((color >> 24) & 0xff) / 255.0f * std::clamp(opacity, 0.0f, 1.0f));
}

Vec3 labelPoint(Vec3 const& origin, Vec3 const& right, Vec3 const& down, float x, float y) {
    return {
        origin.x + right.x * x + down.x * y,
        origin.y + right.y * x + down.y * y,
        origin.z + right.z * x + down.z * y
    };
}

// MiniHUD's light-level numbers are a texture quad lying flat on the block top
// (see OverlayRendererLightLevel.renderLightLevelTextureColor: constant y, the
// quad spans x/z). Praxis keeps the same topology and fixes the orientation to
// north-up so the digits never spin with the camera, per the user override.
bool appendFlatLabel(
    std::vector<LabelQuad>& outlineQuads,
    std::vector<LabelQuad>& quads,
    unsigned level,
    Vec3 const& center,
    float glyphHeight,
    std::uint32_t color
) {
    char label[16]{};
    std::snprintf(label, sizeof(label), "%u", level);
    constexpr float glyphGap = 0.012f;
    constexpr float outlinePad = 0.08f;

    // Fixed world-space orientation: +X right, +Z down (north is up).
    Vec3 const right{1.0f, 0.0f, 0.0f};
    Vec3 const down{0.0f, 0.0f, 1.0f};
    glyphHeight = std::clamp(glyphHeight, 0.46f * 0.6f, 0.46f * 2.0f);

    std::size_t const count = std::strlen(label);
    if (!count) return false;
    float totalWidth = glyphGap * static_cast<float>(count - 1);
    for (std::size_t i = 0; i < count; ++i) {
        auto const* glyph = CorporateLogoFont::digitGlyph(label[i]);
        if (!glyph) return false;
        totalWidth += glyph->advance * glyphHeight;
    }

    Vec3 glyphOrigin{
        center.x - totalWidth * 0.5f,
        center.y,
        center.z - glyphHeight * 0.5f
    };
    auto pushQuad = [&](std::vector<LabelQuad>& target, float x0, float y0, float x1, float y1,
                        float lift, std::uint32_t quadColor) {
        auto point = [&](float x, float y) {
            auto p = labelPoint(glyphOrigin, right, down, x, y);
            p.y += lift;
            return p;
        };
        // Winding gives +Y so the flat quad faces up under ordinary culling.
        target.push_back({
            point(x0 * glyphHeight, y0 * glyphHeight),
            point(x0 * glyphHeight, y1 * glyphHeight),
            point(x1 * glyphHeight, y1 * glyphHeight),
            point(x1 * glyphHeight, y0 * glyphHeight),
            quadColor
        });
    };
    for (std::size_t i = 0; i < count; ++i) {
        auto const* glyph = CorporateLogoFont::digitGlyph(label[i]);
        if (!glyph) return false;
        for (auto const& rect : glyph->rects) {
            pushQuad(outlineQuads, rect.x0 - outlinePad, rect.y0 - outlinePad,
                     rect.x1 + outlinePad, rect.y1 + outlinePad, -0.0015f, 0);
            pushQuad(quads, rect.x0, rect.y0, rect.x1, rect.y1, 0.0f, color);
        }
        float const advance = glyph->advance * glyphHeight + glyphGap;
        glyphOrigin.x += advance;
    }
    return true;
}

// MiniHUD markers are line geometry on the block top: a square outline or a
// cross (renderLightLevelSquare / renderLightLevelCross). Both use the same
// fixed north-up basis and a configurable inset.
void appendFlatMarker(std::vector<LabelQuad>& quads, Vec3 const& center,
                      int markerMode, float markerSize, std::uint32_t color) {
    float const size = std::clamp(markerSize, 0.1f, 1.0f);
    float const offset1 = (1.0f - size) * 0.5f;
    float const offset2 = 1.0f - offset1;
    Vec3 const right{1.0f, 0.0f, 0.0f};
    Vec3 const down{0.0f, 0.0f, 1.0f};
    auto point = [&](float x, float y) {
        auto p = labelPoint(center, right, down, x, y);
        p.y += 0.002f;
        return p;
    };
    auto segment = [&](float x0, float y0, float x1, float y1) {
        // A thin flat quad along the segment; markers are world-aligned lines.
        float const dx = x1 - x0, dz = y1 - y0;
        float const length = std::sqrt(dx * dx + dz * dz);
        if (!(length > 0.0f)) return;
        float const thickness = 0.035f;
        float const px = -dz / length * thickness * 0.5f;
        float const pz = dx / length * thickness * 0.5f;
        quads.push_back({
            point(x0 + px, y0 + pz),
            point(x0 - px, y0 - pz),
            point(x1 - px, y1 - pz),
            point(x1 + px, y1 + pz),
            color
        });
    };
    if (markerMode == static_cast<int>(LightMarkerMode::Cross)) {
        segment(offset1, offset1, offset2, offset2);
        segment(offset1, offset2, offset2, offset1);
    } else if (markerMode == static_cast<int>(LightMarkerMode::Square)) {
        segment(offset1, offset1, offset1, offset2);
        segment(offset1, offset2, offset2, offset2);
        segment(offset2, offset2, offset2, offset1);
        segment(offset2, offset1, offset1, offset1);
    }
}

void emitLightLabels(std::vector<LabelQuad>& outlineQuads, std::vector<LabelQuad>& quads,
                     LightSample const& sample, LightOverlayOptions const& options,
                     float glyphHeight) {
    bool const numbers = options.numericDisplay
        && options.numberMode != static_cast<int>(LightNumberMode::None);
    bool const markers = options.markerMode == static_cast<int>(LightMarkerMode::Square)
        || options.markerMode == static_cast<int>(LightMarkerMode::Cross);
    Vec3 const base{
        static_cast<float>(sample.x) + 0.5f,
        static_cast<float>(sample.y) + options.surfaceOffset,
        static_cast<float>(sample.z) + 0.5f
    };
    int const numberMode = options.numberMode;
    bool const both = numberMode == static_cast<int>(LightNumberMode::Both);
    if (numbers && (numberMode == static_cast<int>(LightNumberMode::Block) || both)) {
        Vec3 center = base;
        if (both) {
            center.x += options.blockNumberOffsetX;
            center.z += options.blockNumberOffsetZ;
        }
        appendFlatLabel(outlineQuads, quads, sample.block, center, glyphHeight,
            lightNumberColor(sample, false, options));
    }
    if (numbers && (numberMode == static_cast<int>(LightNumberMode::Sky) || both)) {
        Vec3 center = base;
        if (both) {
            center.x += options.skyNumberOffsetX;
            center.z += options.skyNumberOffsetZ;
        }
        appendFlatLabel(outlineQuads, quads, sample.sky, center, glyphHeight,
            lightNumberColor(sample, true, options));
    }
    if (markers && lightMarkerVisible(sample, options)) {
        appendFlatMarker(quads, base, options.markerMode, options.markerSize,
            lightMarkerColor(sample, options));
    }
}

bool buildBufferedMesh(BaseActorRenderContext& context, LightOverlayOptions const& options) {
    lightMesh.reset();
    lightOutlineMesh.reset();
    meshDirty = false;
    bool const numbers = options.numericDisplay
        && options.numberMode != static_cast<int>(LightNumberMode::None);
    bool const markers = options.markerMode == static_cast<int>(LightMarkerMode::Square)
        || options.markerMode == static_cast<int>(LightMarkerMode::Cross);
    if (samples.empty() || (!numbers && !markers)) return false;

    int const limit = std::min<int>(options.drawBudget, static_cast<int>(samples.size()));
    if (limit <= 0) return false;

    auto const& impl = context.mImpl.get();
    if (!impl) return false;
    Vec3 const facingCamera = impl->mCameraPosition.get();
    (void)facingCamera;
    float const glyphHeight = overlayLabelGlyphHeight(options.labelScale);

    std::vector<LabelQuad> quads;
    std::vector<LabelQuad> outlineQuads;
    quads.reserve(static_cast<std::size_t>(limit) * 64u);
    outlineQuads.reserve(static_cast<std::size_t>(limit) * 64u);

    int emitted{};
    // Nearest-first selection instead of the old arbitrary density hash. The
    // density filter silently dropped valid surfaces at fixed stride; this
    // keeps the closest drawBudget samples and never invents a sample.
    std::vector<LightSample const*> ordered;
    ordered.reserve(samples.size());
    for (auto const& [key, sample] : samples) ordered.push_back(&sample);
    std::stable_sort(ordered.begin(), ordered.end(), [&](LightSample const* a, LightSample const* b) {
        auto const d = [&](LightSample const* s) {
            double const dx = s->x + 0.5 - anchorPosition.x;
            double const dy = s->y + 0.5 - anchorPosition.y;
            double const dz = s->z + 0.5 - anchorPosition.z;
            return dx * dx + dy * dy + dz * dz;
        };
        return d(a) < d(b);
    });
    for (auto const* samplePtr : ordered) {
        if (emitted++ >= limit) break;
        auto const& sample = *samplePtr;
        emitLightLabels(outlineQuads, quads, sample, options, glyphHeight);
    }
    if (quads.empty()) return false;

    auto buildMesh = [&](std::vector<LabelQuad> const& source, float red, float green, float blue,
                         float alpha, char const* name) -> std::unique_ptr<mce::Mesh> {
        if (source.empty()) return {};
        auto& t = context.mScreenContext.tessellator;
        t.begin(
            Tessellator::DebugContextCallback{},
            mce::PrimitiveMode::QuadList,
            static_cast<int>(source.size() * 4u),
            false
        );
        for (auto const& quad : source) {
            // Digits carry their threshold colour; outline quads use the dark
            // halo colour passed by the caller.
            if (quad.color) setQuadColor(t, quad.color);
            else t.color(red, green, blue, alpha);
            t.vertex(quad.a.x, quad.a.y, quad.a.z);
            t.vertex(quad.b.x, quad.b.y, quad.b.z);
            t.vertex(quad.c.x, quad.c.y, quad.c.z);
            t.vertex(quad.d.x, quad.d.y, quad.d.z);
        }
        auto mesh = std::make_unique<mce::Mesh>(t.end(
            Tessellator::UploadMode::Buffered,
            name,
            SupplementaryFieldAutoGenerationMode{0}
        ));
        auto const vertices = mesh ? mesh->mVertexCount.get().value_or(0u) : 0u;
        if (!mesh || !mesh->isValid() || vertices == 0u) return {};
        return mesh;
    };

    auto outline = buildMesh(outlineQuads, 0.0f, 0.0f, 0.0f,
                             std::clamp(options.labelOpacity * 0.85f, 0.2f, 1.0f),
                             "PraxisLightOverlayLabelHalo");
    auto text = buildMesh(quads, 1.0f, 0.98f, 0.94f, options.labelOpacity,
                          "PraxisLightOverlayLegacyGlyphCache");
    if (!text) {
        if (!meshSummaryLogged) {
            meshSummaryLogged = true;
            logGuiInfo("LightOverlay buffered mesh unavailable; using immediate fallback.");
        }
        return false;
    }

    lightOutlineMesh = std::move(outline);
    lightMesh = std::move(text);
    if (!meshSummaryLogged) {
        meshSummaryLogged = true;
        char message[256]{};
        sprintf_s(
            message,
            "LightOverlay buffered mesh: samples=%zu quads=%zu haloQuads=%zu vertices=%u scale=%.2f",
            samples.size(),
            quads.size(),
            outlineQuads.size(),
            lightMesh->mVertexCount.get().value_or(0u),
            options.labelScale
        );
        logGuiInfo(message);
    }
    return true;
}

void renderImmediate(BaseActorRenderContext& context, LightOverlayOptions const& options) {
    bool const numbers = options.numericDisplay
        && options.numberMode != static_cast<int>(LightNumberMode::None);
    bool const markers = options.markerMode == static_cast<int>(LightMarkerMode::Square)
        || options.markerMode == static_cast<int>(LightMarkerMode::Cross);
    if (samples.empty() || (!numbers && !markers)
        || !lightMaterial || !lightMaterial->mRenderMaterialInfoPtr.get()) return;

    auto const& impl = context.mImpl.get();
    if (!impl) return;

    int const limit = std::min<int>(options.drawBudget, static_cast<int>(samples.size()));
    if (limit <= 0) return;

    Vec3 const camera = impl->mCameraPosition.get();
    float const glyphHeight = overlayLabelGlyphHeight(options.labelScale);
    std::vector<LabelQuad> quads;
    std::vector<LabelQuad> outlineQuads;
    quads.reserve(static_cast<std::size_t>(limit) * 64u);
    outlineQuads.reserve(static_cast<std::size_t>(limit) * 64u);

    int emitted{};
    // Nearest-first selection instead of the old arbitrary density hash. The
    // density filter silently dropped valid surfaces at fixed stride; this
    // keeps the closest drawBudget samples and never invents a sample.
    std::vector<LightSample const*> ordered;
    ordered.reserve(samples.size());
    for (auto const& [key, sample] : samples) ordered.push_back(&sample);
    std::stable_sort(ordered.begin(), ordered.end(), [&](LightSample const* a, LightSample const* b) {
        auto const d = [&](LightSample const* s) {
            double const dx = s->x + 0.5 - anchorPosition.x;
            double const dy = s->y + 0.5 - anchorPosition.y;
            double const dz = s->z + 0.5 - anchorPosition.z;
            return dx * dx + dy * dy + dz * dz;
        };
        return d(a) < d(b);
    });
    for (auto const* samplePtr : ordered) {
        if (emitted++ >= limit) break;
        auto const& sample = *samplePtr;
        emitLightLabels(outlineQuads, quads, sample, options, glyphHeight);
    }
    if (quads.empty()) return;

    auto matrix = context.mScreenContext.camera.worldMatrixStack.get().push(false);
    matrix.mat->translate(-camera.x, -camera.y, -camera.z);

    auto& t = context.mScreenContext.tessellator;
    auto drawQuads = [&](std::vector<LabelQuad> const& source, float red, float green, float blue, float alpha) {
        if (source.empty()) return;
        t.begin(
            Tessellator::DebugContextCallback{},
            mce::PrimitiveMode::QuadList,
            static_cast<int>(source.size() * 4u),
            false
        );
        t.color(red, green, blue, alpha);
        for (auto const& quad : source) {
            if (quad.color) setQuadColor(t, quad.color);
            t.vertex(quad.a.x, quad.a.y, quad.a.z);
            t.vertex(quad.b.x, quad.b.y, quad.b.z);
            t.vertex(quad.c.x, quad.c.y, quad.c.z);
            t.vertex(quad.d.x, quad.d.y, quad.d.z);
        }
        MeshHelpers::renderMeshImmediately(
            context.mScreenContext,
            t,
            *lightMaterial,
            emptyCapture()
        );
    };
    drawQuads(outlineQuads, 0.0f, 0.0f, 0.0f,
              std::clamp(options.labelOpacity * 0.85f, 0.2f, 1.0f));
    drawQuads(quads, 1.0f, 0.98f, 0.94f, options.labelOpacity);

    if (!meshSummaryLogged) {
        meshSummaryLogged = true;
        char message[224]{};
        sprintf_s(message,
                  "LightOverlay legacy glyph draw: samples=%zu quads=%zu haloQuads=%zu camera=(%.2f,%.2f,%.2f) scale=%.2f",
                  samples.size(), quads.size(), outlineQuads.size(),
                  camera.x, camera.y, camera.z, options.labelScale);
        logGuiInfo(message);
    }
}
} // namespace

void renderLightOverlay(BaseActorRenderContext& context, bool alphaLayer) {
    std::lock_guard lock(lightMutex);
    auto* player = context.mClientInstance.getLocalPlayer();
    auto* renderer = context.mClientInstance.getLevelRenderer();
    auto const& impl = context.mImpl.get();
    bool const backendReady = player && renderer && impl && renderer->mLevelRendererPlayer;
    if (backendReady) availableFeatures.fetch_or(1u << static_cast<unsigned>(Feature::LightOverlay));
    else availableFeatures.fetch_and(~(1u << static_cast<unsigned>(Feature::LightOverlay)));
    auto current = settings();
    if (!backendReady || !current->on(Feature::LightOverlay)) { resetScan(); return; }
    if (!lightMaterial || !lightMaterial->mRenderMaterialInfoPtr.get()
        || lightDepthTest != current->lightOptions.depthTest)
        lightMaterial = std::make_unique<mce::MaterialPtr>(mce::RenderMaterialGroup::common(),
            HashedString{current->lightOptions.depthTest ? "selection_box" : "selection_overlay"});
    lightDepthTest = current->lightOptions.depthTest;
    if (!lightMaterial || !lightMaterial->mRenderMaterialInfoPtr.get()) {
        availableFeatures.fetch_and(~(1u << static_cast<unsigned>(Feature::LightOverlay)));
        resetScan(); return;
    }
    auto const generation = worldGeneration.load(std::memory_order_acquire);
    if (generation != previousGeneration || previousOptions != current->lightOptions) {
        resetScan(); previousGeneration = generation; previousOptions = current->lightOptions;
    }
    if (!alphaLayer) {
        Vec3 const position = player->getPosition();
        int const x = blockFloor(position.x), y = blockFloor(position.y), z = blockFloor(position.z);
        if (!anchorValid || std::abs(x-anchorX)>1 || std::abs(y-anchorY)>2 || std::abs(z-anchorZ)>1) {
            if (anchorValid) prune(x,y,z,current->lightOptions);
            anchorX=x; anchorY=y; anchorZ=z; anchorPosition=position;
            anchorValid=true; cursor=0; scanning=true; meshDirty=true;
        }
        if (!scanning && std::chrono::steady_clock::now() >= nextRefresh) {
            cursor=0;
            scannedCells = surfaceCells = brightnessReads = brightnessFailures = 0;
            scanning=true;
        }
        if (scanning) {
            auto& source = player->getDimension().getBlockSourceFromMainChunkSource();
            scan(source, current->lightOptions);
        }
        // Rebuild only after a complete scan. While the next scan is in
        // progress, keep rendering the previous buffered mesh.
        if (meshDirty && !scanning) {
            buildBufferedMesh(context, current->lightOptions);
        }
        return;
    }

    if (lightMesh && lightMesh->isValid()) {
        auto texture = whiteTexture(*renderer);
        if (!std::holds_alternative<std::monostate>(texture)) {
            Vec3 const camera = impl->mCameraPosition.get();
            auto matrix = context.mScreenContext.camera.worldMatrixStack.get().push(false);
            matrix.mat->translate(-camera.x, -camera.y, -camera.z);
            if (lightOutlineMesh && lightOutlineMesh->isValid()) {
                lightOutlineMesh->renderMesh(
                    context.mScreenContext,
                    *lightMaterial,
                    texture,
                    0,
                    lightOutlineMesh->mVertexCount.get().value_or(0u),
                    emptyCapture(),
                    nullptr
                );
            }
            lightMesh->renderMesh(
                context.mScreenContext,
                *lightMaterial,
                texture,
                0,
                lightMesh->mVertexCount.get().value_or(0u),
                emptyCapture(),
                nullptr
            );
            return;
        }
    }

    // Correctness fallback: if a buffered mesh cannot be produced on this
    // runtime, preserve the verified immediate path rather than hiding labels.
    renderImmediate(context, current->lightOptions);
}

void clearLightOverlay() noexcept {
    std::lock_guard lock(lightMutex);
    resetScan(); lightMaterial.reset(); lightTexture.reset(); previousGeneration = 0;
    lightDepthTest = true;
    availableFeatures.fetch_and(~(1u << static_cast<unsigned>(Feature::LightOverlay)));
}
} // namespace praxis::companion
