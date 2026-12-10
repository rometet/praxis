#pragma once
#include "core/UiLayoutPolicy.h"
#include <cstdint>
namespace praxis::companion {
void publishDurabilityHudBounds(HudRect, std::uint64_t generation) noexcept;
HudRect durabilityHudBounds() noexcept;
HudRect informationHudBounds() noexcept;
// Actual Jade panel rectangle for the current frame, in physical viewport
// pixels. The native Jade renderer publishes an empty rect at the start of a
// HUD ScreenView callback and a valid rect only after it has drawn; non-HUD
// ScreenView events (for example the HUD beneath an open inventory) never clear
// it. The field pair uses a small sequence lock, and queries older than 40 ms
// fail closed (no stacking) rather than reserving stale space for a panel that
// is gone.
HudRect jadeHudBounds() noexcept;
bool informationHudNeeded() noexcept;
void drawInformationHud(void* context) noexcept;
// Crosshair block line (JADE/WAILA-style). The text itself comes from
// BlockInfoRuntime; this host only positions and draws it.
bool blockInfoHudNeeded() noexcept;
void drawBlockInfoHud(void* context) noexcept;
bool effectHudNeeded() noexcept;
void drawEffectHud(void* context) noexcept;
bool debugHudNeeded() noexcept;
void drawDebugHud(void* context) noexcept;
} // namespace praxis::companion
