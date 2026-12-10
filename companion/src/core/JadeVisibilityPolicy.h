#pragma once
#include "core/UiLayoutPolicy.h"
#include <cmath>

namespace praxis::companion {
// Jade publishes its actual drawn rectangle from the native HUD callback and
// TabTPS consumes it from the later ImGui/Present frame. A stopped render path
// (screen transition, pack lease, HUD hide) must not reserve the old band, so
// the query fails closed after this short window. The window is intentionally
// shorter than three 60 Hz frames but still tolerates one slower frame.
inline constexpr unsigned long long kJadeRectMaxAgeMs = 40;
inline bool jadeRectUsable(HudRect const& rect, unsigned long long publishedAt,
                           unsigned long long now,
                           unsigned long long maxAgeMs = kJadeRectMaxAgeMs) noexcept {
    if (!publishedAt || now < publishedAt || now - publishedAt > maxAgeMs) return false;
    return std::isfinite(rect.x) && std::isfinite(rect.y)
        && std::isfinite(rect.width) && std::isfinite(rect.height)
        && rect.width > 0 && rect.height > 0;
}
} // namespace praxis::companion
