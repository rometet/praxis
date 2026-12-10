#pragma once
class BaseActorRenderContext;
namespace praxis::companion {
// Client-side heightmap overlay. Uses BlockSource::getHeightmapPos for loaded
// chunks, with a bounded loaded-column fallback, and never claims to show the
// server's authoritative heightmap.
void renderHeightmapOverlay(BaseActorRenderContext& context, bool alphaLayer);
void clearHeightmapOverlay() noexcept;
}
