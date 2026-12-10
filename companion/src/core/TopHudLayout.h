#pragma once
#include <algorithm>
#include <cmath>
namespace praxis::companion {
// Shared top-centre HUD stacking contract.
//
// Java Jade keeps its panel at the top centre. TabTPS's one-line boss bar must
// stay at the very top of the viewport while Jade is not actually visible, and
// move below Jade only for the frames in which the native Jade panel was really
// drawn. The previous contract reserved a constant 100*scale band whenever the
// feature *toggle* was on, so TabTPS sat low even while looking at air with no
// Jade panel on screen. The renderer now publishes the real panel rectangle for
// the current frame (see render/InformationHud.h); this policy only consumes
// that rectangle. There is deliberately no enabled-only reservation here.
inline constexpr float kTabBossBarTop = 6.0f;
inline constexpr float kTopHudGap = 4.0f;
struct TopHudStack {
    float tabBossY{};
    bool tabBossVisible{};
    bool stacked{};
};
// jadeTop/jadeBottom are physical viewport pixels from the panel that was
// actually rendered this frame. jadeVisible=false means "no Jade panel rect
// this frame" and restores the normal top position immediately. An invalid or
// taller-than-viewport Jade rect never causes the bar to be drawn over it.
inline TopHudStack topHudStack(
    float screenHeight, bool jadeVisible, float jadeTop, float jadeBottom,
    float tabBossHeight) noexcept {
    TopHudStack out;
    if (!std::isfinite(screenHeight) || screenHeight <= 0
        || !std::isfinite(tabBossHeight)) return out;
    float const wanted = (jadeVisible
        && std::isfinite(jadeTop) && std::isfinite(jadeBottom)
        && jadeBottom > jadeTop)
        ? std::max(kTabBossBarTop, jadeBottom + kTopHudGap)
        : kTabBossBarTop;
    out.stacked = wanted > kTabBossBarTop + 0.01f;
    if (tabBossHeight <= 0.0f) {
        out.tabBossY = wanted;
        out.tabBossVisible = false;
        return out;
    }
    if (wanted + tabBossHeight > screenHeight) {
        out.tabBossY = std::clamp(wanted, 0.0f,
            std::max(0.0f, screenHeight - tabBossHeight));
        out.tabBossVisible = false;
        return out;
    }
    out.tabBossY = wanted;
    out.tabBossVisible = true;
    return out;
}
} // namespace praxis::companion
