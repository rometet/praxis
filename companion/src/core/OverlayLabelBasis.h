#pragma once
#include <cmath>

namespace praxis::companion {
// In-world light/redstone labels use a fixed world-space basis: east is the
// text's right axis and south is its down axis, i.e. north-up / east-right on
// the ground plane. The camera position is accepted only to document that the
// orientation is intentionally independent of it: no camera-relative basis may
// creep back in, because digits that spin with the view were unreadable on the
// real device (USER-QA-20261126).
struct OverlayLabelVec3 {
    float x{}, y{}, z{};
    bool operator==(OverlayLabelVec3 const&) const = default;
};
inline void fixedOverlayLabelBasis(
    OverlayLabelVec3 const& /*cameraPosition*/,
    OverlayLabelVec3& right,
    OverlayLabelVec3& down
) noexcept {
    right = {1.0f, 0.0f, 0.0f};
    down = {0.0f, 0.0f, 1.0f};
}
// Clamp the user-visible glyph scale so a corrupt profile cannot produce a
// zero-height label or an unreadable multi-block wall of text.
inline float overlayLabelGlyphHeight(float scale) noexcept {
    if (!std::isfinite(scale)) return 0.56f;
    if (scale < 0.6f) scale = 0.6f;
    if (scale > 2.0f) scale = 2.0f;
    return 0.46f * scale;
}
} // namespace praxis::companion
