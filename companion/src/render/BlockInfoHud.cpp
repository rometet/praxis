#include "render/BlockInfoHud.h"
#include "render/BlockInfoOverlay.h"
#include "platform/BlockInfoSnapshot.h"
#include "runtime/InformationRuntime.h"
#include "core/Settings.h"
#include "core/UiLayoutPolicy.h"
#include "core/BlockInfoPanelPolicy.h"
#include "core/JadeVisibilityPolicy.h"
#include "core/NativePreviewClipScope.h"
#include "core/Utf8TextFit.h"
#include "gui/GuiBridge.h"
#include "gui/LegacyUiFont.h"

#include "ll/api/event/render/UIRenderEvent.h"
#include "mc/client/game/IClientInstance.h"
#include "mc/client/gui/Font.h"
#include "mc/client/gui/FontHandle.h"
#include "mc/client/gui/GuiData.h"
#include "mc/client/gui/ScreenSizeData.h"
#include "mc/client/gui/screens/ScreenView.h"
#include "mc/client/gui/screens/ScreenContext.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/client/renderer/actor/ItemRenderer.h"
#include "mc/client/renderer/screen/MinecraftUIRenderContext.h"
#include "mc/deps/core/math/Color.h"
#include "mc/deps/input/RectangleArea.h"
#include "mc/client/player/LocalPlayer.h"

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <string>

namespace praxis::companion {
namespace {
// Same-frame Jade visibility contract shared with TabTPS.
//
// The native HUD is drawn from AfterUIRenderEvent, while TabTPS is drawn in the
// later ImGui/Present frame (LHolo/Standalone host). The published rectangle is
// therefore the only shared truth for "was the panel actually on screen?".
// A small sequence lock keeps x/y/width/height from tearing when the reader
// races the writer. The timestamp makes a stopped render path fail closed
// instead of reserving the old band forever.
std::atomic<unsigned long long> jadeSequence{};
std::atomic<float> jadeX{}, jadeY{}, jadeWidth{}, jadeHeight{};
std::atomic<ULONGLONG> jadePublishedAt{};
// Round-6 icon diagnostics. The previous rounds had no marker at all for the
// icon path, so a missing block image could only be guessed at. These are
// one-shot (not per-frame) and contain no player data: they say whether the
// snapshot carried a stack, whether it reached the native renderer, and the
// exact physical -> logical numbers used. Keep them concise and bounded.
std::atomic_bool iconRenderLogged{};
std::atomic_bool iconMissingLogged{};
std::atomic_bool iconFailedLogged{};
std::atomic_bool textPublishLogged{};
void publishJadeRect(float x, float y, float width, float height) noexcept {
    auto const sequence = jadeSequence.load(std::memory_order_relaxed);
    jadeSequence.store(sequence + 1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    jadeX.store(x, std::memory_order_relaxed);
    jadeY.store(y, std::memory_order_relaxed);
    jadeWidth.store(width, std::memory_order_relaxed);
    jadeHeight.store(height, std::memory_order_relaxed);
    jadePublishedAt.store(GetTickCount64(), std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    jadeSequence.store(sequence + 2, std::memory_order_relaxed);
}
bool readJadeRect(HudRect& rect, ULONGLONG& stamp) noexcept {
    for (int attempt = 0; attempt < 4; ++attempt) {
        auto const before = jadeSequence.load(std::memory_order_acquire);
        if (before & 1ull) continue;
        rect = HudRect{jadeX.load(std::memory_order_relaxed), jadeY.load(std::memory_order_relaxed),
            jadeWidth.load(std::memory_order_relaxed), jadeHeight.load(std::memory_order_relaxed)};
        stamp = jadePublishedAt.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (jadeSequence.load(std::memory_order_relaxed) == before) return true;
    }
    return false;
}
std::string trimUtf8(std::string value, std::size_t cap) {
    if (value.size() <= cap) return value;
    value.resize(utf8PrefixBytes(value, cap));
    return value;
}
} // namespace

void drawNativeBlockInfoHud(ll::event::AfterUIRenderEvent& event) noexcept {
    try {
        // UI events visit every active ScreenView, including the HUD beneath an
        // open inventory. Only the HUD view owns Jade visibility; a later
        // inventory event must not clear the rectangle the HUD drew this frame.
        auto const screen = event.screenView().getScreenName();
        if (screen != "hud_screen" && screen != "in_game_play_screen") return;
        // This is a HUD frame: never leave last frame's rectangle or text
        // overlay behind when any later guard bails out.
        publishJadeRect(0, 0, 0, 0);
        publishBlockInfoOverlay(nullptr);

        auto const info = informationOptions();
        if (!info || !info->blockInfoHud || !runtimeReady.load(std::memory_order_acquire)) return;
        auto snapshot = blockInfoSnapshotForHud();
        if (!snapshot || snapshot->title.empty()) return;
        auto& ui = event.uiRenderContext();
        auto& client = ui.mClient;
        if (!client.getLocalPlayer() || !client.getItemRenderer()) return;
        RECT rect{};
        HWND window = GetActiveWindow();
        DWORD process{};
        if (!window || !GetWindowThreadProcessId(window, &process) || process != GetCurrentProcessId()
            || !GetClientRect(window, &rect)) return;
        float const width = static_cast<float>(rect.right - rect.left);
        float const height = static_cast<float>(rect.bottom - rect.top);
        if (!std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0) return;
        auto gui = client.getGuiData();
        // Screen-size data is republished across screen transitions; reading
        // the sizes while the valid flag is down is the remaining statically
        // guardable failure mode on this path.
        if (!gui->mScreenSizeDataValid) return;
        auto const logical = gui->mScreenSizeData.get().clientUIScreenSize.get();
        if (!std::isfinite(logical.x) || !std::isfinite(logical.y) || logical.x <= 0 || logical.y <= 0)
            return;
        float const lx = logical.x / width, ly = logical.y / height;
        if (!std::isfinite(lx) || !std::isfinite(ly) || lx <= 0 || ly <= 0) return;
        auto const& fontPtr = ui.mDebugTextFontHandle->mDefaultFont.get();
        if (!fontPtr) return;
        auto& font = *fontPtr;
        float const logicalLineHeight = font.getWrapHeight();
        if (!std::isfinite(logicalLineHeight) || logicalLineHeight <= 0) return;

        float const scale = std::clamp(info->blockInfoScale, 0.5f, 2.5f);
        // Round 7: the panel metrics are physical pixels (see
        // core/BlockInfoPanelPolicy.h). The Minecraft GUI scale is applied
        // exactly once below, by lx/ly for rectangles and by
        // blockInfoIconPlacement() for the native item. It must not be
        // multiplied into the style a second time; round 5 did that and the
        // panel grew to GUI-scale times its intended size, while round 6's
        // item origin applied it twice and moved the icon off-screen.
        std::size_t const detailCount = std::min<std::size_t>(
            snapshot->details.size(), kBlockInfoMaxDetailLines);
        // hasIcon is the actual draw decision, not merely the saved checkbox:
        // a snapshot flag without a usable stack would otherwise reserve a
        // blank icon column forever.
        bool const hasIcon = info->blockInfoShowIcon && snapshot->hasIcon
            && !snapshot->icon.isNull();
        if (!hasIcon && !iconMissingLogged.exchange(true)) {
            char message[224]{};
            std::snprintf(message, sizeof(message),
                "BLOCKINFO_ICON_MISSING reason=%s id=%.96s",
                !info->blockInfoShowIcon ? "option-off"
                    : (!snapshot->hasIcon ? "snapshot-no-icon" : "empty-stack"),
                snapshot->identifier.c_str());
            logGuiInfo(message);
        }
        // Jade's mod-name footer is distinct from the opt-in debug registry
        // name. The latter is already emitted once in snapshot details.
        std::string attribution = snapshot->provider;
        // A zero-width pass gives the shared physical typography before the
        // real text width is measured with the draw font below.
        auto const baseStyle = blockInfoPanelStyle(scale, hasIcon, detailCount,
            !attribution.empty(), 0.0f);
        if (!baseStyle.valid) return;
        float const titlePixels = baseStyle.titlePixels;
        float const detailPixels = baseStyle.detailPixels;
        float const attributionPixels = baseStyle.attributionPixels;
        float const titleScale = nativeTextScale(titlePixels, ly, logicalLineHeight);
        float const detailScale = nativeTextScale(detailPixels, ly, logicalLineHeight);
        if (titleScale <= 0 || detailScale <= 0) return;

        // Measure with the same shared ImGui font (and pixel size) that
        // InformationHud.cpp uses to draw the published lines. The previous
        // implementation sized the panel with Minecraft's native font and then
        // fit the text with the ImGui font, so a slightly wider glyph run lost
        // its final character. The native measurement remains only as a
        // first-frame fallback before the host atlas is ready.
        bool measuredWithDrawFont = true;
        auto const measurePhysical = [&](std::string const& value, float pixels) {
            float drawWidth = 0.0f;
            if (measureLegacyUiText(value, pixels, drawWidth)) return drawWidth;
            measuredWithDrawFont = false;
            float const textScale = nativeTextScale(pixels, ly, logicalLineHeight);
            return textScale > 0 ? font.getLineLength(value, textScale, false) / lx : 0.0f;
        };
        float textWidth = measurePhysical(snapshot->title, titlePixels);
        for (std::size_t i = 0; i < detailCount; ++i)
            textWidth = std::max(textWidth, measurePhysical(snapshot->details[i], detailPixels));
        if (!attribution.empty())
            textWidth = std::max(textWidth, measurePhysical(attribution, attributionPixels));
        // A very long localized/add-on name must not stretch the panel across
        // the whole viewport. The text is truncated to this column and the
        // panel keeps a compact, Java-Jade-like maximum width.
        if (float const cap = blockInfoTextColumnLimit(width, scale); cap > 0)
            textWidth = std::min(textWidth, cap);
        auto const style = blockInfoPanelStyle(scale, hasIcon, detailCount,
            !attribution.empty(), textWidth);
        if (!style.valid) return;
        auto const layout = blockInfoPanelLayoutAt(width, height, style.contentWidth,
            style.contentHeight, style.topMargin, info->blockInfoOffsetX, info->blockInfoOffsetY);
        if (!layout.valid || layout.width < 40.0f || layout.height < 16.0f) return;
        float const x = layout.x, y = layout.y, panelWidth = layout.width, panelHeight = layout.height;
        float const unit = style.scale;

        auto area = [&](float ax, float ay, float aw, float ah) {
            return RectangleArea{ax * lx, (ax + aw) * lx, ay * ly, (ay + ah) * ly};
        };
        // Readable dark backing, a slim accent rail and a one-pixel outline.
        // Together they match the compact Java Jade tooltip without covering
        // the crosshair.
        ui.fillRectangle(area(x, y, panelWidth, panelHeight), mce::Color{0.048f, 0.058f, 0.072f}, 0.91f);
        float const border = std::max(1.0f, std::round(0.5f * unit));
        mce::Color const borderColor{0.52f, 0.55f, 0.62f};
        ui.fillRectangle(area(x, y, panelWidth, border), borderColor, 0.42f);
        ui.fillRectangle(area(x, y + panelHeight - border, panelWidth, border), borderColor, 0.42f);
        ui.fillRectangle(area(x, y, border, panelHeight), borderColor, 0.42f);
        ui.fillRectangle(area(x + panelWidth - border, y, border, panelHeight), borderColor, 0.42f);
        ui.fillRectangle(area(x, y, 2.0f * unit, panelHeight), mce::Color{0.33f, 0.60f, 0.96f}, 0.97f);

        auto const textLayout = blockInfoTextLayoutAt(x, y, panelWidth, panelHeight, style,
            detailCount, !attribution.empty());
        if (!textLayout.valid) return;
        if (hasIcon) {
            // The native item is a separate 3D submission inside the 2D HUD
            // pass. Give it its own failure scope so a renderer-side error
            // cannot erase the text panel, and use the same full-clip contract
            // as the verified Shulker preview: a stale HUD clip must not cut
            // the icon out of the reserved column.
            bool submitted = false;
            try {
                BaseActorRenderContext context{ui.mScreenContext, client,
                    client.getMinecraftGame_DEPRECATED()};
                NativePreviewClipScope clip(ui);
                // Round-7 fix: round the physical origin first and multiply by
                // lx/ly exactly once. Round 6 rounded the already-logical value
                // and divided by lx again, which moved the icon to five times
                // its logical position at GUI scale 5 (off-screen) while the
                // log still reported submitted=1.
                auto const icon = blockInfoIconPlacement(
                    x + style.pad, y + style.pad, style.iconPixels, lx, ly);
                if (icon.valid) {
                    client.getItemRenderer()->renderGuiItemNew(context, snapshot->icon, 0,
                        icon.x, icon.y, false, 1, 1, icon.scale, 17);
                    submitted = true;
                }
                submitted = clip.restore() && submitted;
            } catch (...) {
                submitted = false;
            }
            if (submitted) {
                if (!iconRenderLogged.exchange(true)) {
                    auto const icon = blockInfoIconPlacement(
                        x + style.pad, y + style.pad, style.iconPixels, lx, ly);
                    char message[384]{};
                    std::snprintf(message, sizeof(message),
                        "BLOCKINFO_ICON_DRAW path=AfterUIRenderEvent submitted=1 type=%.72s iconPx=%.1f guiScale=%.2f lx=%.4f ly=%.4f logicalOrigin=(%.3f,%.3f) logicalScale=%.4f panel=%.1fx%.1f z=17",
                        snapshot->icon.getTypeName().c_str(), style.iconPixels,
                        1.0f / ly, lx, ly, icon.x, icon.y, icon.scale, panelWidth, panelHeight);
                    logGuiInfo(message);
                }
            } else if (!iconFailedLogged.exchange(true)) {
                logGuiInfo("BLOCKINFO_ICON_DRAW_FAILED stage=native-render; text panel kept, icon column may be blank");
            }
        }

        // Round-7 text: publish physical-pixel lines for the ImGui shared
        // Japanese font. No native drawText call is made here, so the glyphs
        // are never rasterized at a 0.2-0.35 logical font scale and then
        // upscaled by the GUI scale.
        BlockInfoOverlayFrame frame{};
        frame.x = x;
        frame.y = y;
        frame.width = panelWidth;
        frame.height = panelHeight;
        // ImGui's shared font has PixelSnapH=false, so feed it whole physical
        // pixels instead of the fractional centred-panel origin. The panel and
        // icon use the same physical grid; the text stays within the 4 px
        // bottom padding even after rounding.
        frame.textX = std::round(textLayout.textX);
        frame.textWidth = textLayout.availableWidth;
        auto appendLine = [&](std::string const& value, float pixels, unsigned role, float lineY) {
            if (frame.lineCount >= frame.lines.size()) return;
            // The published frame owns a bounded copy. Final fitting/ellipsis
            // happens in InformationHud.cpp with the same draw font, against
            // the exact text column computed above.
            auto text = trimUtf8(value, 255);
            if (text.empty()) return;
            auto& line = frame.lines[frame.lineCount++];
            line.y = std::round(lineY);
            line.size = pixels;
            line.role = role;
            std::snprintf(line.text, sizeof(line.text), "%s", text.c_str());
        };
        appendLine(snapshot->title, titlePixels, 0, textLayout.titleY);
        for (std::size_t i = 0; i < detailCount; ++i)
            appendLine(snapshot->details[i], detailPixels, 1,
                textLayout.firstDetailY + static_cast<float>(i) * textLayout.detailStep);
        if (!attribution.empty())
            appendLine(attribution, attributionPixels, 2, textLayout.attributionY);
        frame.publishedAt = GetTickCount64();
        if (frame.valid()) {
            publishBlockInfoOverlay(&frame);
            if (!textPublishLogged.exchange(true)) {
                char message[224]{};
                std::snprintf(message, sizeof(message),
                    "BLOCKINFO_TEXT_PUBLISH path=ImGui-shared-font lines=%zu titlePx=%.1f detailPx=%.1f textW=%.1f drawFontMetric=%d panel=%.1fx%.1f",
                    frame.lineCount, style.titlePixels, style.detailPixels, style.textWidth,
                    measuredWithDrawFont ? 1 : 0, panelWidth, panelHeight);
                logGuiInfo(message);
            }
        }
        ui.flushText(0, std::nullopt);
        publishJadeRect(x, y, panelWidth, panelHeight);
    } catch (...) {
        publishJadeRect(0, 0, 0, 0);
        publishBlockInfoOverlay(nullptr);
        // The rendering callback must never throw into Minecraft's UI frame.
    }
}
HudRect jadeHudBounds() noexcept {
    HudRect rect{};
    ULONGLONG stamp{};
    if (!readJadeRect(rect, stamp)) return {};
    if (!jadeRectUsable(rect, stamp, GetTickCount64())) return {};
    return rect;
}
} // namespace praxis::companion
