#pragma once
class BaseActorRenderContext;
namespace praxis::companion {
// Slime chunks, 3D block grid, simulation ranges and structure bounds.
// Reads only loaded client data; structure boxes come from the client
// LevelChunk hardcoded spawning areas and are labelled accordingly.
void renderTechnicalOverlays(BaseActorRenderContext& context, bool alphaLayer);
void clearTechnicalOverlays() noexcept;
}
