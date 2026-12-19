#include "gui/GuiBridge.h"
#include "gui/ResourcePackPage.h"
#include "gui/CommandKeysPage.h"
#include "gui/KeyText.h"
#include "core/InventoryActionPolicy.h"
#include "runtime/Runtime.h"
#include "core/WeatherChangerDiagnostics.h"
#include "runtime/InformationRuntime.h"
#include "runtime/DeathLog.h"
#include "runtime/ConfigStorage.h"
#include "render/Renderer.h"
#include "render/ShulkerPreview.h"
#include "render/InformationHud.h"
#include "platform/TabTpsClient.h"
#include "render/PlayerHud.h"
#include "gui/HudTools.h"
#include "gui/JapaneseText.h"
#include "platform/HandRestock.h"
#include "platform/InventoryActions.h"
#include "gui/PresentationHints.h"
#include "map/MapRuntime.h"
#include "map/MapGraphics.h"
#include "core/Settings.h"
#include "core/ExperimentalFeaturePolicy.h"
#include "core/CoexistencePolicy.h"
#include "core/BlockStateComparePolicy.h"
#include "gui/LegacyUiFont.h"
#include "platform/CameraCandidate.h"
#include "platform/FastBlockPlacement.h"

#ifndef PRAXIS_GUI_HEADLESS_TEST
#include "ll/api/mod/ModManagerRegistry.h"
#include "ll/api/mod/NativeMod.h"
#endif

#include <Windows.h>
#include "runtime/LegacyOreUiService.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <map>
#include <mutex>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>


namespace praxis::companion {
namespace {
using DrawFn = void (*)(void*) noexcept;
using StateFn = void (*)(bool) noexcept;
using HudNeededFn = bool (*)() noexcept;
using RegisterV2Fn = bool (__cdecl *)(void*, unsigned, DrawFn, DrawFn, HudNeededFn, StateFn,
                                     unsigned, std::size_t, std::size_t, std::size_t) noexcept;
using UnregisterFn = bool (__cdecl *)(void*) noexcept;
using RegisteredFn = bool (__cdecl *)(void*) noexcept;
using CloseFn = void (__cdecl *)() noexcept;
using InputCapturedFn = bool (__cdecl *)() noexcept;
using FontInitializerFn = void (*)(void*) noexcept;
using SetFontInitializerFn = bool (__cdecl *)(void*, FontInitializerFn) noexcept;
using SharedGraphicsFn = void (*)(void*, void*) noexcept;
using GraphicsResetFn = void (*)() noexcept;
using SetGraphicsCallbacksFn = bool (__cdecl *)(void*, SharedGraphicsFn, GraphicsResetFn) noexcept;


std::mutex bridgeMutex;
std::atomic<HMODULE> bridgeModule{};
std::atomic<HMODULE> bridgeOwner{};
UnregisterFn unregisterFn{};
std::atomic<CloseFn> closeFn{};
std::atomic<InputCapturedFn> inputCapturedFn{};
std::atomic<RegisteredFn> registeredFn{};
std::atomic<unsigned> bridgeReaders{};
std::atomic<ULONGLONG> nextBridgeAttempt{};
bool registered{};
std::atomic_bool sharedFontRequired{};
std::atomic_bool sharedInitializerAccepted{};
struct LegacyGuiState {
    int selected = -1;
    int categoryFilter = -1;
    bool favoritesOnly{};
    int moduleStateFilter{};
    bool moduleDescriptions{true};
    int renderedPage{-999};
    bool pageScrollRestorePending{};
    std::array<float,128> pageScroll{};
    int hudDetail = 0;
    char search[128]{};
    std::optional<BlockStateSample> pinnedBlock;
};
LegacyGuiState legacyGuiState;
#ifdef PRAXIS_GUI_HEADLESS_TEST
struct ModuleRowTestProbe {std::size_t card{}; unsigned detail{},toggle{},favorite{}; ImVec2 detailMin{},detailMax{},toggleMin{},toggleMax{};};
std::vector<ModuleRowTestProbe> moduleRowTestProbes;
#endif
// Owned snapshot captured exactly when F10 opens. Read-only until next opening.
std::atomic<std::shared_ptr<BlockStateSample const>> blockOnMenuOpen;
std::atomic_bool praxisMenuVisible{};
std::atomic_bool openModuleListPending{};

void prepareSharedMapGraphics(void* device, void* deviceContext) noexcept {
    map::setMapGraphics(static_cast<ID3D11Device*>(device), static_cast<ID3D11DeviceContext*>(deviceContext));
}
void resetSharedMapGraphics() noexcept { map::clearMapGraphics(); }

class GuiContextScope {
public:
    explicit GuiContextScope(void* context) : previous_(ImGui::GetCurrentContext()) {
        ImGui::SetCurrentContext(static_cast<ImGuiContext*>(context));
    }
    ~GuiContextScope() { ImGui::SetCurrentContext(previous_); }
private:
    ImGuiContext* previous_{};
};

struct ModuleCard {
    Feature feature;
    char const* name;
    char const* description;
    bool misc;
};
constexpr std::array cards{
    ModuleCard{Feature::NoRender, "NoRender", "描画要素を個別に非表示", false},
    ModuleCard{Feature::ChunkBorder, "ChunkBorders", "チャンク・リージョン境界", false},
    ModuleCard{Feature::Fullbright, "Fullbright", "ゲームプレイ中の明るさ", false},
    ModuleCard{Feature::RedstoneOverlay, "RedstoneOverlay", "信号強度を表示", false},
    ModuleCard{Feature::LightOverlay, "LightOverlay", "明るさを表示", false},
    ModuleCard{Feature::Zoom, "Zoom", "FOVとカメラ操作", false},
    ModuleCard{Feature::ShulkerPreview, "ShulkerPreview", "中身のプレビュー", true},
    ModuleCard{Feature::TimeChanger, "TimeChanger", "昼の表示に固定", false},
    ModuleCard{Feature::WeatherChanger, "WeatherChanger", "天気の表示を切り替え", false},
    ModuleCard{Feature::Hitbox, "Hitbox", "エンティティの枠を表示", false},
    ModuleCard{Feature::ToolProtection, "ToolProtection", "道具が壊れる前に採掘を停止", true},
    ModuleCard{Feature::WeaponSwitch, "WeaponSwitch", "攻撃時にホットバーの武器を選択", true},
    ModuleCard{Feature::HandRestock, "HandRestock", "使用後にメインハンドを補充", true},
    ModuleCard{Feature::InventorySort, "InventorySort", "カーソルを合わせた領域を整理", true},
    ModuleCard{Feature::InventoryTransfer, "InventoryTransfer", "収納と手持ちの間で移動", true},
    ModuleCard{Feature::AutoTool, "AutoTool", "対象ブロックに最適な道具を選ぶ", true},
    ModuleCard{Feature::EffectTimer, "EffectTimer", "状態効果の残り時間を表示", true},
    ModuleCard{Feature::AngleSnap, "AngleSnap", "視点の角度固定とスナップ", true},
    ModuleCard{Feature::ToggleSneakSprint, "ToggleSneakSprint", "スニークとダッシュを切り替え", true},
    ModuleCard{Feature::DebugScreen, "DebugScreen", "クライアント・ワールド診断", true},
    ModuleCard{Feature::Freelook, "Freelook", "体の向きを保って周囲を見回す", false},
    ModuleCard{Feature::FreeCamera, "FreeCamera", "WASD・Space・Shiftでカメラを移動", false},
    ModuleCard{Feature::AntiEffect, "AntiEffect", "炎・ポータルの画面効果を抑制", false},
    ModuleCard{Feature::OffhandSwap, "OffhandSwap", "キー操作でメインとオフハンドを持ち替え", true},
    ModuleCard{Feature::FastRightClick, "FastRightClick", "Hold right click: repeat item use (not block placement)", true},
    ModuleCard{Feature::FastLeftClick, "FastLeftClick", "Hold left click: extra block-break attempts per tick", true},
    ModuleCard{Feature::AccurateBlockPlacement, "AccurateBlockPlacement", "Into / Reverse facing controls", true},
    ModuleCard{Feature::FlexibleBlockPlacement, "FlexibleBlockPlacement", "R/G/Hを押して5領域の配置・回転・隣接を選択", true},
};
static_assert(cards.size() <= featureCount);
constexpr unsigned favoriteSlot(unsigned card) noexcept {
 return favoriteSlotForCard(card,cards[card].feature);
}

// UI-only categories organized by the player's task. Never renumber feature
// slots, favorite bits, hotkeys or configuration fields.
int moduleCategory(ModuleCard const& card) noexcept {
    switch(card.feature){
    case Feature::NoRender:case Feature::Fullbright:case Feature::TimeChanger:
    case Feature::WeatherChanger:case Feature::Hitbox:case Feature::AntiEffect:return 0;
    case Feature::ShulkerPreview:case Feature::EffectTimer:case Feature::DebugScreen:return 1;
    case Feature::Zoom:case Feature::Freelook:case Feature::FreeCamera:
    case Feature::AngleSnap:case Feature::ToggleSneakSprint:return 2;
    case Feature::ChunkBorder:case Feature::LightOverlay:case Feature::RedstoneOverlay:
    case Feature::AccurateBlockPlacement:case Feature::FlexibleBlockPlacement:return 3;
    default:return 4;
    }
}
// Keep the card filtering hook for future unsupported features.
 // Keep their enum slots and saved configuration intact for future updates.
 constexpr bool hiddenPlacementCard(Feature feature) noexcept {
     return false; // both placement backends are now advertised
 }
 bool* enabledField(RuntimeConfig& config, Feature feature) noexcept {
    switch (feature) {
    case Feature::OffhandSwap: return &config.offhandSwap;
    case Feature::NoRender: return &config.noRender.enabled;
    case Feature::ChunkBorder: return &config.chunkBorder.enabled;
    case Feature::Fullbright: return &config.fullbright;
    case Feature::ShulkerPreview: return &config.shulkerPreview;
    case Feature::RedstoneOverlay: return &config.redstoneOverlay;
    case Feature::LightOverlay: return &config.lightOverlay;
    case Feature::Zoom: return &config.zoom;
    case Feature::TimeChanger: return &config.timeChanger;
    case Feature::WeatherChanger: return &config.weatherChanger;
    case Feature::ToolProtection: return &config.toolProtection;
    case Feature::WeaponSwitch: return &config.weaponSwitch;
    case Feature::HandRestock: return &config.handRestock;
    case Feature::InventorySort: return &config.inventorySort;
    case Feature::InventoryTransfer: return &config.inventoryTransfer;
    case Feature::Hitbox: return &config.hitboxOptions.enabled;
    case Feature::Freelook: return &config.freelook;
    case Feature::FreeCamera: return &config.freeCamera;
    case Feature::AntiEffect: return &config.antiEffect;
    case Feature::FlexibleBlockPlacement: return &config.flexibleBlockPlacement;
    case Feature::AccurateBlockPlacement: return &config.accurateBlockPlacement;
    case Feature::FastRightClick: return &config.fastRightClick;
    case Feature::FastLeftClick: return &config.fastLeftClick;
    case Feature::AutoTool: return &config.autoTool;
    case Feature::EffectTimer: return &config.effectTimer;
    case Feature::AngleSnap: return &config.angleSnap;
    case Feature::ToggleSneakSprint: return &config.toggleSneakSprint;
    case Feature::DebugScreen: return &config.debugScreen;
    default: return nullptr;
    }
}

// FastBlockPlacement and MiniHUD already exist as settings + runtime paths but
// have no persisted Feature slot of their own. Surface them as first-class
// entries in the Features list without changing the saved slot ABI: the card
// binds to the existing config field and keeps its existing safety gates.
constexpr std::size_t kMiniHudCard = cards.size();
constexpr std::size_t kFastBlockPlacementCard = cards.size() + 1;
constexpr std::size_t kFeatureCardCount = cards.size() + 2;
inline bool isStandaloneCard(std::size_t index) noexcept {
    return index >= cards.size() && index < kFeatureCardCount;
}
inline char const* standaloneCardName(std::size_t index) noexcept {
    return index == kMiniHudCard ? "MiniHUD" : "FastBlockPlacement";
}
inline char const* standaloneCardDescription(std::size_t index) noexcept {
    return index == kMiniHudCard
        ? "球・円柱・箱・円を3D表示（ミニHUD / MiniHUD）"
        : "通常の設置を最大2回/tickまで加速（高速ブロック設置 / FastBlockPlacement）";
}
inline bool* standaloneCardField(RuntimeConfig& config, std::size_t index) noexcept {
    return index == kMiniHudCard ? &config.shapeOverlay.enabled : &config.fastBlockPlacement;
}
inline char const* cardNameFor(std::size_t index) noexcept {
    return isStandaloneCard(index) ? standaloneCardName(index) : cards[index].name;
}
inline char const* cardDescriptionFor(std::size_t index) noexcept {
    return isStandaloneCard(index) ? standaloneCardDescription(index) : cards[index].description;
}
inline bool* cardEnabledField(RuntimeConfig& config, std::size_t index) noexcept {
    return isStandaloneCard(index)
        ? standaloneCardField(config, index) : enabledField(config, cards[index].feature);
}
inline int cardCategoryFor(std::size_t index) noexcept {
    if (isStandaloneCard(index)) return 3; // 描画
    return moduleCategory(cards[index]);
}
// Existing favorites keep their historical slots. The two new entries use the
// only unowned persisted bits (25 = retired Inspector reservation, 31 = spare)
// so every card can be favorited and the favorites-only filter stays coherent.
inline unsigned favoriteBitForCard(std::size_t index) noexcept {
    if (index == kMiniHudCard) return 25u;
    if (index == kFastBlockPlacementCard) return 31u;
    return favoriteSlotForCard(static_cast<unsigned>(index), cards[index].feature);
}

// Round-5 amendment: unfinished modules are quarantined into an explicitly
// labelled Japanese experimental page. They keep their persisted values and
// key bindings; this predicate only controls normal-list/search routing and the
// explicit opt-in gate. Jade/MiniHUD and every other stable module stay normal.
inline bool experimentalCard(std::size_t index) noexcept {
    if (index == kFastBlockPlacementCard) return true;
    if (index >= cards.size()) return false;
    return isQuarantinedFeature(cards[index].feature);
}
inline std::size_t experimentalCardCount() noexcept {
    std::size_t count{};
    for (std::size_t i = 0; i < kFeatureCardCount; ++i)
        if (experimentalCard(i)) ++count;
    return count;
}

bool backendSelectable(Feature feature) noexcept {
    // Persist requests on the title screen; RuntimePolicy gates their effect
    // until each native backend becomes available in a world.
    return (ownedFeatureSlotMask & featureRegistryBit(static_cast<unsigned>(feature))) != 0;
}

// One shared human-readable formatter for every key control. Raw VK numbers
// and modifier bitmasks are never the primary UI text.
std::string keyName(int vk) {
    return keyDisplayName(static_cast<unsigned>(std::clamp(vk, 0, 255)));
}

bool matches(char const* name, char const* description, char const* search) {
    if (!search || !*search) return true;
    auto contains = [search](std::string_view text) {
        for (std::size_t start = 0; start < text.size(); ++start) {
            std::size_t i = 0;
            while (search[i] && start + i < text.size()
                   && std::tolower(static_cast<unsigned char>(text[start + i]))
                       == std::tolower(static_cast<unsigned char>(search[i]))) ++i;
            if (!search[i]) return true;
        }
        return false;
    };
    return contains(name) || contains(description);
}

std::array<float, 4> colorFloats(std::uint32_t abgr) {
    return {static_cast<float>(abgr & 255) / 255.0f,
            static_cast<float>((abgr >> 8) & 255) / 255.0f,
            static_cast<float>((abgr >> 16) & 255) / 255.0f,
            static_cast<float>((abgr >> 24) & 255) / 255.0f};
}
std::uint32_t packedAbgr(std::array<float, 4> const& c) {
    std::uint32_t result{};
    for (unsigned i = 0; i < 4; ++i)
        result |= static_cast<std::uint32_t>(std::lround(std::clamp(c[i], 0.0f, 1.0f) * 255.0f)) << (i * 8);
    return result;
}

ImVec4 styleColor(std::uint32_t abgr, float opacity = 1.0f) {
    auto const value = colorFloats(abgr);
    return {value[0], value[1], value[2], value[3] * opacity};
}

void applyPraxisStyle(GuiStyleOptions const& options) {
    auto& style = ImGui::GetStyle();
    style.WindowRounding = options.roundingRadius;
    style.ChildRounding = std::max(0.0f, options.roundingRadius - 2.0f);
    style.FrameRounding = options.roundingSmoothness;
    style.PopupRounding = std::min(options.roundingRadius, 12.0f);
    style.ScrollbarRounding = options.roundingSmoothness;
    style.GrabRounding = options.roundingSmoothness;
    style.WindowBorderSize = options.outlineSize;
    style.PopupBorderSize = options.outlineSize;
    style.FrameBorderSize = std::min(options.outlineSize, 2.0f);
    // Quiet surfaces by default. Reserve the accent for selected pages
    // and intentional interactions instead of tinting every neutral button.
    style.Colors[ImGuiCol_WindowBg] = styleColor(options.background, options.backgroundOpacity);
    style.Colors[ImGuiCol_ChildBg] = styleColor(options.background, options.backgroundOpacity * 0.74f);
    style.Colors[ImGuiCol_Border] = styleColor(options.accentOutline, options.backgroundOpacity * 0.52f);
    style.Colors[ImGuiCol_Button] = styleColor(options.accentOutline, 0.40f);
    style.Colors[ImGuiCol_ButtonHovered] = styleColor(options.accentOutline, 0.80f);
    style.Colors[ImGuiCol_ButtonActive] = styleColor(options.accent, 0.85f);
    style.Colors[ImGuiCol_Header] = styleColor(options.accentOutline, 0.48f);
    style.Colors[ImGuiCol_HeaderHovered] = styleColor(options.accentOutline, 0.77f);
    style.Colors[ImGuiCol_HeaderActive] = styleColor(options.accent, 0.80f);
    style.Colors[ImGuiCol_Separator] = styleColor(options.accentOutline, 0.48f);
    style.Colors[ImGuiCol_FrameBg] = styleColor(options.background, options.backgroundOpacity * 0.82f);
    style.Colors[ImGuiCol_FrameBgHovered] = styleColor(options.accentOutline, 0.55f);
    style.Colors[ImGuiCol_CheckMark] = styleColor(options.accent);
    style.Colors[ImGuiCol_SliderGrab] = styleColor(options.accent);
    style.Colors[ImGuiCol_SliderGrabActive] = styleColor(options.accent, 0.85f);
}

void drawStyleDetails(GuiStyleOptions& options, bool& changed) {
    changed |= ImGui::SliderFloat("横幅", &options.widthRatio, 0.35f, 1.0f);
    changed |= ImGui::SliderFloat("高さ", &options.heightRatio, 0.35f, 1.0f);
    changed |= ImGui::SliderFloat("背景の不透明度", &options.backgroundOpacity, 0.0f, 1.0f);
    changed |= ImGui::SliderFloat("角の丸み", &options.roundingRadius, 0.0f, 32.0f);
    changed |= ImGui::SliderFloat("操作部の丸み", &options.roundingSmoothness, 0.0f, 16.0f);
    changed |= ImGui::SliderFloat("枠線の太さ", &options.outlineSize, 0.0f, 6.0f);
    auto accent = colorFloats(options.accent);
    if (ImGui::ColorEdit4("アクセント色", accent.data())) {
        options.accent = packedAbgr(accent); changed = true;
    }
    auto outline = colorFloats(options.accentOutline);
    if (ImGui::ColorEdit4("枠線色", outline.data())) {
        options.accentOutline = packedAbgr(outline); changed = true;
    }
    auto background = colorFloats(options.background);
    if (ImGui::ColorEdit4("背景色", background.data())) {
        options.background = packedAbgr(background); changed = true;
    }
}

#ifdef PRAXIS_GUI_HEADLESS_TEST
struct ToolPercentLabelProbe {
    ImGuiWindow* window{};
    ImGuiID widgetId{};
    float visibleWidth{}, legacyWidth{}, availableWidth{}, labelRight{}, clipRight{};
} toolPercentLabelProbe;
#endif
void drawPreviewSettings(RuntimeConfig& config, bool& changed);

void drawDetails(RuntimeConfig& config, Feature feature, bool& changed) {
    switch (feature) {
    case Feature::AntiEffect: {
        auto& o=config.antiEffectOptions;auto available=availableRenderPasses.load();
        ImGui::TextWrapped("初期はOFFです。炎・ポータルの表示だけを抑制します。ゲームの効果状態は維持します。");
        auto effect=[&](char const* label,RenderPass pass,bool& value) {
            bool supported=(available&passBit(pass))!=0;
            ImGui::BeginDisabled(!supported);changed |= ImGui::Checkbox(label,&value);ImGui::EndDisabled();
            if(!supported)ImGui::TextDisabled("現在の描画経路では未対応");
        };
        effect("炎の表示を抑制",RenderPass::FireOverlay,o.fire);
        effect("ポータルの表示を抑制",RenderPass::PortalOverlay,o.portal);
        ImGui::TextDisabled("暗闇 (Darkness): 未対応");
        ImGui::TextDisabled("盲目 (Blindness): 未対応");
        ImGui::TextDisabled("吐き気 (Nausea): 未対応");
        ImGui::TextWrapped("3効果を個別に抑制する安全な描画契約を確認できていません。NoRenderでも同じ表示を隠している場合は、その設定をOFFにするまで抑制が続きます。");
        break;
    }
    case Feature::NoRender: {
        ImGui::TextUnformatted("描画パス");
        RenderMask const available = availableRenderPasses.load(std::memory_order_acquire);
        for (std::size_t i = 0; i < kRenderPassCount; ++i) {
            ImGui::PushID(static_cast<int>(i));
            auto const pass = static_cast<RenderPass>(i);
            bool const supported = (available & passBit(pass)) != 0;
            if (!supported) ImGui::BeginDisabled();
            changed |= ImGui::Checkbox(renderPassDisplayNames[i], &config.noRender.passes[i]);
            if (!supported) ImGui::EndDisabled();
            if (!supported) {
                ImGui::SameLine();
                ImGui::TextDisabled("未対応");
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("26.51.5で安全な抑止経路を確認できていないため無効です。");
            }
            ImGui::PopID();
        }
        break;
    }
    case Feature::ChunkBorder: {
        auto& c = config.chunkBorder;
        changed |= ImGui::SliderInt("表示距離 (チャンク)", &c.renderDistance, 1, 12);
        changed |= ImGui::SliderInt("上の高さ", &c.heightAbove, 4, 128);
        changed |= ImGui::SliderInt("下の高さ", &c.heightBelow, 2, 96);
        changed |= ImGui::SliderFloat("線の太さ", &c.lineWidth, 0.5f, 5.0f);
        changed |= ImGui::SliderInt("最大線数", &c.lineBudget, 256, 8192);
        changed |= ImGui::Checkbox("リージョン境界", &c.showRegions);
        changed |= ImGui::Checkbox("高さを表示", &c.showYCoordinates);
        ImGui::TextWrapped("チャンク情報HUDは左の「HUD」で設定できます。");
        auto chunk = colorFloats(c.chunkColor);
        if (ImGui::ColorEdit4("チャンク境界の色", chunk.data())) {
            c.chunkColor = packedAbgr(chunk); changed = true;
        }
        auto region = colorFloats(c.regionColor);
        if (ImGui::ColorEdit4("リージョン境界の色", region.data())) {
            c.regionColor = packedAbgr(region); changed = true;
        }
        ImGui::SeparatorText("技術系3D形状 (MiniHUD相当)");
        ImGui::TextWrapped("球・円柱・箱・円の設定は「機能」の独立した MiniHUD 項目へ移動しました。");
        ImGui::TextDisabled("検索欄で MiniHUD または ミニHUD と入力すると、この機能だけを表示できます。");
        break;
    }
    case Feature::Hitbox: {
        auto& o=config.hitboxOptions;
        changed |= ImGui::Checkbox("半透明",&o.transparent);
        changed |= ImGui::Checkbox("未分類も表示",&o.showUnclassified);
        changed |= ImGui::SliderFloat("表示距離",&o.range,8,192,"%.0f");
        changed |= ImGui::SliderInt("最大表示数",&o.maxActors,8,256);
        auto color=colorFloats(o.color);
        if(ImGui::ColorEdit4("枠の色",color.data())) {o.color=packedAbgr(color);changed=true;}
        break;
    }
    case Feature::Fullbright:
        changed |= ImGui::SliderFloat("明るさ", &config.brightness, 1.0f, 25.0f, "%.1f");
        ImGui::TextDisabled("ワールドの読み込み完了後に適用");
        break;
    case Feature::LightOverlay: {
        auto& l = config.lightOptions;
        changed |= ImGui::SliderInt("表示範囲", &l.range, 1, 64);
        changed |= ImGui::SliderInt("明暗しきい値", &l.spawnThreshold, 0, 15);
        changed |= ImGui::SliderInt("1回の検査数", &l.scanBudget, 1, 2048);
        changed |= ImGui::SliderInt("最大表示数", &l.drawBudget, 16, 4096);
        changed |= ImGui::Checkbox("すべての光レベルを表示", &l.showAllLevels);
        changed |= ImGui::Checkbox("一番上の面だけ表示", &l.onlyTopSurface);
        changed |= ImGui::Checkbox("数値を表示", &l.numericDisplay);
        ImGui::BeginDisabled(!l.numericDisplay);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::Combo("数値の種類", &l.numberMode, "なし\0ブロック光\0空光\0ブロック光＋空光\0");
        ImGui::EndDisabled();
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::Combo("スポーンマーカー", &l.markerMode, "なし\0四角\0斜め十字\0");
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderFloat("マーカー大きさ", &l.markerSize, 0.1f, 1.0f, "%.2f");
        changed |= ImGui::Checkbox("光レベルで色分け（Java既定色）", &l.thresholdColors);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("描画する最大サンプル数", &l.drawBudget, 128, 4096);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderFloat("表面からの高さ", &l.surfaceOffset, 0.0f, 0.2f, "%.3f");
        changed |= ImGui::Checkbox("深度テスト（遮蔽物の後ろを隠す）", &l.depthTest);
        if (l.numberMode == static_cast<int>(LightNumberMode::Both)) {
            ImGui::SeparatorText("両方表示の位置（ブロック上面）");
            ImGui::SetNextItemWidth(180.f);
            changed |= ImGui::SliderFloat("ブロック光 X", &l.blockNumberOffsetX, -0.5f, 0.5f, "%.2f");
            ImGui::SetNextItemWidth(180.f);
            changed |= ImGui::SliderFloat("ブロック光 Z", &l.blockNumberOffsetZ, -0.5f, 0.5f, "%.2f");
            ImGui::SetNextItemWidth(180.f);
            changed |= ImGui::SliderFloat("空光 X", &l.skyNumberOffsetX, -0.5f, 0.5f, "%.2f");
            ImGui::SetNextItemWidth(180.f);
            changed |= ImGui::SliderFloat("空光 Z", &l.skyNumberOffsetZ, -0.5f, 0.5f, "%.2f");
        }
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("表示する最小レベル", &l.minLevel, 0, 15);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("表示する最大レベル", &l.maxLevel, 0, 15);
        if (l.maxLevel < l.minLevel) l.maxLevel = l.minLevel;
        ImGui::SeparatorText("ラベルの見やすさ");
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderFloat("数字の大きさ", &l.labelScale, 0.6f, 2.0f, "%.2fx");
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderFloat("数字の不透明度", &l.labelOpacity, 0.25f, 1.0f, "%.2f");
        ImGui::TextDisabled("数字はブロック上面に寝かせ、北を上に固定します。カメラ回転には追従しません。");
        ImGui::TextDisabled("マーカーはJava版と同じくブロック光 < しきい値の面だけ。"
            "色は空光がしきい値以上なら明色、未満なら暗色です。");
        ImGui::TextDisabled("光はクライアントが取得した実際の sky/block 値のみ。範囲外は描画しません。");
        break;
    }
    case Feature::RedstoneOverlay: {
        auto& r = config.redstoneOptions;
        changed |= ImGui::SliderInt("表示範囲", &r.range, 1, 16);
        changed |= ImGui::SliderInt("1回の検査数", &r.scanBudget, 1, 64);
        changed |= ImGui::SliderInt("最大表示数", &r.drawBudget, 16, 2048);
        changed |= ImGui::Checkbox("信号強度を表示", &r.showValues);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("表示する最小強度", &r.minPower, 0, 15);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("表示する最大強度", &r.maxPower, 0, 15);
        if (r.maxPower < r.minPower) r.maxPower = r.minPower;
        changed |= ImGui::Checkbox("信号強度で色分け", &r.thresholdColors);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("描画する最大サンプル数", &r.drawBudget, 64, 2048);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderFloat("表面からの高さ", &r.surfaceOffset, 0.0f, 0.2f, "%.3f");
        changed |= ImGui::Checkbox("深度テスト（遮蔽物の後ろを隠す）", &r.depthTest);
        ImGui::SeparatorText("ラベルの見やすさ");
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderFloat("数字の大きさ", &r.labelScale, 0.6f, 2.0f, "%.2fx");
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderFloat("数字の不透明度", &r.labelOpacity, 0.25f, 1.0f, "%.2f");
        ImGui::TextDisabled("数字は東西南北に固定し、カメラを回しても回転しません。");
        disabledTextWrapped("粉・コンパレーター: 0〜15 / リピーター・トーチ: 切・入。取得できない値は描画しません。");
        break;
    }
    case Feature::ShulkerPreview: {
        auto& p = config.shulkerOptions;
        changed |= ImGui::Checkbox("ホットバーのツールチップに表示", &p.showInHotbar);
        changed |= ImGui::Checkbox("スロット番号を表示", &p.showSlotNumbers);
        changed |= ImGui::Checkbox("アイテム数を表示", &p.showItemCount);
        changed |= ImGui::SliderFloat("プレビュー倍率", &p.previewScale, 0.75f, 2.0f, "%.2f");
        auto color = colorFloats(p.backgroundColor);
        if (ImGui::ColorEdit4("背景色", color.data())) {
            p.backgroundColor = packedAbgr(color); changed = true;
        }
        disabledTextWrapped("インベントリのシュルカーボックスにカーソルを合わせると表示");
        ImGui::SeparatorText("バンドル・ツールチップ");
        drawPreviewSettings(config, changed);
        break;
    }
    case Feature::TimeChanger:
        ImGui::TextUnformatted("表示時刻: 昼 (6000)");
        ImGui::TextWrapped("無効にするとサーバーの実際の時刻表示に戻ります。");
        break;
    case Feature::WeatherChanger: {
        int selected=static_cast<int>(config.weatherOptions.mode);
        if (ImGui::Combo("表示天気", &selected, "晴れ\0雨\0雪\0")) {
            config.weatherOptions.mode=static_cast<unsigned>(std::clamp(selected,0,2)); changed=true;
        }
        if (config.weatherOptions.mode!=static_cast<unsigned>(WeatherMode::Clear))
            changed |= ImGui::SliderFloat("雨・雪の密度", &config.weatherOptions.intensity, 1.f, 30.f, "%.1f");
        ImGui::TextWrapped("無効にすると現在の天気表示に戻ります。「NoRender」の「Weather」が有効な間は非表示が続きます。");
        if (ImGui::TreeNode("実機確認用の診断")) {
            auto d = weatherChangerDiagnosticSnapshot();
            ImGui::Text("描画の範囲: 対象 %llu / 対象外 %llu",
                static_cast<unsigned long long>(d.acceptedRenderScopes),
                static_cast<unsigned long long>(d.rejectedRenderScopes));
            ImGui::Text("表示の生成: 呼出 %llu / 対象内 %llu / 適用 %llu",
                static_cast<unsigned long long>(d.viewCalls),
                static_cast<unsigned long long>(d.viewsInScope),
                static_cast<unsigned long long>(d.viewApplications));
            ImGui::Text("天気の更新: 呼出 %llu / 対象内 %llu",
                static_cast<unsigned long long>(d.weatherMoveCalls),
                static_cast<unsigned long long>(d.weatherMovesInScope));
            ImGui::Text("空の更新: 呼出 %llu / 対象内 %llu",
                static_cast<unsigned long long>(d.skyMoveCalls),
                static_cast<unsigned long long>(d.skyMovesInScope));
            ImGui::Text("雨しぶき: 呼出 %llu / 対象 %llu / 非表示 %llu",
                static_cast<unsigned long long>(d.rainUpdateCalls),
                static_cast<unsigned long long>(d.rainUpdatesInScope),
                static_cast<unsigned long long>(d.rainSplashPositionsRemoved));
            auto trial=weatherResultTrial->snapshot();
            ImGui::BeginDisabled(trial.pending);
            if (ImGui::Button("30秒の診断を開始")) resetWeatherChangerDiagnostics();
            ImGui::EndDisabled();
            if(trial.pending && trial.end==WeatherTrialEnd::None && ImGui::Button("診断を停止"))
                weatherResultTrial->stop(WeatherTrialEnd::UserStopped);
            ImGui::Text("診断 #%llu: %s / 保存 %u/%u / flush %s",
                static_cast<unsigned long long>(trial.session),trial.session?weatherTrialEndName(trial.end):"OFF",
                trial.flushedReports,weatherTrialReportLimit,trial.lastFlushSucceeded?"OK":"未確認");
            ImGui::Text("最新の記録: 生成 %llu / Sky入力 %llu / 競合drop %llu",
                static_cast<unsigned long long>(trial.producerCalls),static_cast<unsigned long long>(trial.skyInputCalls),
                static_cast<unsigned long long>(trial.dropped));
            if(trial.producerSeen) {
                auto const& p=trial.producer;
                ImGui::Text("モード %u / 有効 %d / 天候適用 %d / 空適用 %d",
                    p.key.requested.mode,p.key.effectiveOn,p.applied,p.skyApplied);
                ImGui::Text("バニラ雨 %.3f 雪 %.3f -> Praxis雨 %.3f 雪 %.3f / 描画 %d",
                    p.native.rain,p.native.snow,p.owned.rain,p.owned.snow,p.owned.draw);
                ImGui::Text("資源の有無: mesh %d texture %d RainMat %d SnowMat %d / count %d",
                    p.resources.mesh,p.resources.textureClient,p.resources.rainMaterial,p.resources.snowMaterial,p.resources.particleCount);
            }
            ImGui::TextWrapped("開始した時だけ config フォルダの親の weather-trial.log に毎秒記録します。終了理由・保存状態はここにも残ります。skyApplied=0 は native の空を保持します。資源の有無・Sky入力は Weather の最終描画成功を示しません。");
            ImGui::TreePop();
        }
        break;
    }
    case Feature::Zoom: {
        auto& z = config.zoomOptions;
        changed |= ImGui::Checkbox("押している間だけ", &z.hold);
        ImGui::TextWrapped("ズーム実行キー: %s", hotkeyDisplayName(
            static_cast<unsigned>(std::clamp(config.zoomKey, 0, 255)),
            config.zoomModifiers).c_str());
        ImGui::TextDisabled("キーと修飾キーは「キー割当」で変更できます。");
        if (ImGui::SliderFloat("視野角", &z.targetFov, 5.0f, 60.0f, "%.0f")) {
            config.zoomMultiplier = z.targetFov / 70.0f; changed = true;
        }
        changed |= ImGui::Checkbox("なめらかに切替", &z.animation);
        if (z.animation) changed |= ImGui::SliderFloat("切替速度", &z.animationSpeed, 1.0f, 30.0f);
        changed |= ImGui::Checkbox("ホイールで倍率調整", &z.scrollAdjust);
        if (z.scrollAdjust) changed |= ImGui::SliderFloat("ホイール感度", &z.scrollSensitivity, 0.5f, 10.0f);
        changed |= ImGui::Checkbox("感度補正", &z.adjustCameraSensitivity);
        changed |= ImGui::Checkbox("視点をなめらかに", &z.smoothCamera);
        if (z.smoothCamera)
            changed |= ImGui::SliderFloat("視点の補正倍率", &z.cameraSmoothingMultiplier, 0.1f, 5.0f);
        break;
    }
    case Feature::Freelook:
    case Feature::FreeCamera: {
        bool const free=feature==Feature::FreeCamera;
        ImGui::TextWrapped("状態: %s", cameraStatusJa(cameraCandidateStatus()).c_str());
        auto& o=free?config.freeCameraOptions:config.freelookOptions;
        auto const cameraSlot=static_cast<unsigned>(feature);
        auto const& flexible=config.flexiblePlacementOptions;
        if(config.flexibleBlockPlacement
            && cameraSlot<config.keybinds.size()
            && cameraFlexiblePlacementHotkeyConflict(
                {static_cast<unsigned>(config.keybinds[cameraSlot]),
                 cameraHotkeyModifiers(config.keybindModifiers[cameraSlot]),1},
                true,
                {static_cast<unsigned>(flexible.rotationKey),flexible.rotationModifiers,1},
                {static_cast<unsigned>(flexible.offsetKey),flexible.offsetModifiers,1},
                {static_cast<unsigned>(flexible.adjacentKey),flexible.adjacentModifiers,1})) {
            ImGui::TextWrapped("キーの重複: 柔軟ブロック設置が優先されます。"
                "このカメラモードを使うには別のキーを割り当ててください。");
        }
        if(free)
            ImGui::TextWrapped("起動キーを押すたびに開始・終了します。長押しは不要です。");
        else {
            changed |= ImGui::Checkbox("押す間だけ", &o.hold);
            ImGui::TextWrapped("OFFにすると起動キーを押すたびに開始・終了します。");
        }
        ImGui::TextWrapped("視点の感度");
        ImGui::SetNextItemWidth(-1.f);
        changed |= ImGui::SliderFloat("##cameraSensitivity", &o.degreesPerPixel, .01f, 1.f, "%.2f");
        if(free) {
            ImGui::TextWrapped("移動速度");
            ImGui::SetNextItemWidth(-1.f);
            changed |= ImGui::SliderFloat("##cameraFlightSpeed", &o.flightSpeed, .25f, 16.f, "%.2f ブロック/秒");
            ImGui::TextWrapped("ホイール移動距離");
            ImGui::SetNextItemWidth(-1.f);
            changed |= ImGui::SliderFloat("##cameraWheelDistance", &o.wheelDistance, .1f, 4.f, "%.2f ブロック");
            ImGui::TextWrapped("WASDで前後左右、Spaceで上、Shiftで下へ移動します。開始前に移動キーを離してください。移動距離に上限はありません。地形は読み込み済みの範囲だけ表示されます。");
        }
        ImGui::TextWrapped("起動キーと修飾キーは「キー割当」で設定します。移動キー・F5・F10・F11や他の操作と競合する起動キーは使用できません。二つのカメラモードは同時には動作しません。");
        ImGui::TextWrapped("チャット・GUI・フォーカス喪失・ワールド変更で終了します。保存されるのは設定で、カメラの稼働状態は保存されません。");
        break;
    }
    case Feature::InventoryTransfer: {
        auto& o=config.inventoryTransferOptions;
        disabledTextWrapped("レシピ本操作・まとめクラフト・まとめ交易・レシピと交易のお気に入りは未対応です。通常の収納移動は使用できます。");
        changed |= ImGui::Checkbox("ホイール: 1個",&o.wheelOne);
        changed |= ImGui::Checkbox("Shift+ホイール: スタック",&o.wheelStack);
        changed |= ImGui::Checkbox("Ctrl+左ドラッグ: 1個",&o.dragOne);
        changed |= ImGui::Checkbox("Shift+左ドラッグ: スタック",&o.dragStack);
        changed |= ImGui::Checkbox("ホットバーを保持",&o.preserveHotbar);
        changed |= ImGui::Checkbox("整理の除外スロットを保持",&o.respectSortExclusions);
        changed |= ImGui::Checkbox("ホイール方向を反転",&o.reverseWheel);
        changed |= ImGui::Checkbox("まとめ移動で1個残す",&o.leaveOne);
        ImGui::TextWrapped("1操作の移動上限");ImGui::SetNextItemWidth(-1.f);
        changed |= ImGui::SliderInt("##transferMaxSteps",&o.maxSteps,1,256);
        changed |= ImGui::Checkbox("所持品画面を除外",&o.excludeInventoryGui);
        changed |= ImGui::Checkbox("収納画面を除外",&o.excludeStorageGui);
        ImGui::TextWrapped("同種まとめ移動・全体移動・取消の実行キーは「キー割当」で設定します。カーソル側の領域から反対側へ移動します。同種は識別名が同じ物を対象にし、アイテムデータの異なるスタックは混ぜません。上限で終了し、残りを再開するにはもう一度キーを押します。送信済みの要求は取消後も応答を待ちます。");
        ImGui::TextWrapped("試験機能・初期は無効。通常の収納画面でアイテムにカーソルを合わせます。ホイール上で収納へ、下で手持ちへ同じアイテムを移動。Shiftでスタック単位。Ctrl+左ドラッグは各スロットから1個、Shift+左ドラッグはスタックを反対側へ移動します。Ctrlを優先し、同じスロットは1回だけ処理。左ボタンを離すとドラッグ終了。文字入力・手に持ったスタック・画面終了・移動失敗時は停止します。");
        break;
    }
    case Feature::InventorySort: {
        auto& o=config.inventorySortOptions;
        changed |= ImGui::Checkbox("ホットバーを保持", &o.preserveHotbar);
        changed |= ImGui::Checkbox("同じスタックをまとめる", &o.mergeStacks);
        constexpr char const* orders[]{"識別名","個数の多い順","SDKのアイテムID","SDKのカテゴリ","SDKのレア度の高い順"};
        ImGui::TextWrapped("並べる順番");ImGui::SetNextItemWidth(-1.f);
        changed |= ImGui::Combo("##sortMethod",&o.sortMethod,orders,5);
        changed |= ImGui::Checkbox("シュルカーを末尾に並べる",&o.shulkerLast);
        changed |= ImGui::Checkbox("バンドルを末尾に並べる",&o.bundleLast);
        ImGui::TextWrapped("1操作の整理上限");ImGui::SetNextItemWidth(-1.f);
        changed |= ImGui::SliderInt("##sortMaxSteps",&o.maxSteps,1,256);
        changed |= ImGui::Checkbox("所持品画面を除外",&o.excludeInventoryGui);
        changed |= ImGui::Checkbox("収納画面を除外",&o.excludeStorageGui);
        ImGui::Text("整理実行キー: %s",hotkeyDisplayName(
            static_cast<unsigned>(std::clamp(o.actionKey,0,255)),
            inventoryActionBinding(runtimeSettings(config,0),InventoryAction::Sort).modifiers).c_str());
        ImGui::TextDisabled("実行キーは「キー割当」で変更できます。");
        auto exclusions=[&](char const* label,auto& slots) {
            if(!ImGui::CollapsingHeader(label))return;
            disabledTextWrapped("チェックしたスロットは動かしません。番号は1からで、手持ちの1〜9はホットバーです。");
            int const columns=std::clamp(static_cast<int>(ImGui::GetContentRegionAvail().x/56.f),1,9);
            for(int i=0;i<static_cast<int>(slots.size());++i){
                ImGui::PushID(label);ImGui::PushID(i);
                auto text=std::to_string(i+1);changed|=ImGui::Checkbox(text.c_str(),&slots[i]);
                ImGui::PopID();ImGui::PopID();if(i%columns!=columns-1&&i+1<static_cast<int>(slots.size()))ImGui::SameLine();
            }
        };
        exclusions("手持ちの除外",o.excludedInventory);
        exclusions("収納の除外",o.excludedStorage);
        ImGui::TextWrapped("試験機能・初期は無効。「キー割当」で整理の実行キーを設定します。ON/OFF用キーとは別です。所持品や収納の整理したい領域にカーソルを合わせて押します。SDKの識別名・個数・ID・カテゴリ・レア度順に並べます。固定・装備・作業・出力スロットは対象外。計画が上限を超える場合は実行しません。途中の内容変更・失敗・画面終了で停止します。");
        break;
    }
    case Feature::OffhandSwap: {
        ImGui::TextWrapped("直近の操作: %s",handRestockStatus());
        ImGui::TextWrapped("初期は無効。「キー割当」のオフハンド持ち替えキーはON/OFFではなく1回の実行です。ゲーム操作中に押すと、選択中の手持ちとオフハンドをnative controllerで交換します。空の片手も対象です。");
        ImGui::TextWrapped("WASD・Space・Shiftはカメラの移動キーのため持ち替えには使えません。F10・F11と他の操作キーとの重複も実行を止めます。");
        ImGui::TextWrapped("サーバーが許可するアイテムと操作だけが対象です。nativeのオフハンド用スロットを確認できない場合は未対応として停止します。応答前の再送はしません。GUI・カーソル保持・フォーカス喪失・内容変更・world変更で取消します。自動補充の除外設定は明示的な持ち替えには適用しません。");
        break;
    }
    case Feature::HandRestock: {
        ImGui::TextWrapped("直近の操作: %s",handRestockStatus());
        auto& o = config.handRestockOptions;
        changed |= ImGui::SliderInt("補充する残数", &o.threshold, 0, 16);
        changed |= ImGui::SliderInt("使用後の待ち時間", &o.quietMs, 150, 1000, "%d ms");
        changed |= ImGui::Checkbox("他のホットバーからも補充", &o.fromHotbar);
        changed |= ImGui::Checkbox("空のバケツ・瓶・ボウルを交換", &o.replaceRemainders);
        changed |= ImGui::Checkbox("オフハンドの使用後も補充",&o.offhand);
        if(ImGui::CollapsingHeader("補充の除外スロット")){
            disabledTextWrapped("番号1〜9はホットバー。補充先と予備の両方から除外します。");
            int const columns=std::clamp(int(ImGui::GetContentRegionAvail().x/56.f),1,9);
            for(int i=0;i<36;++i){ImGui::PushID(i);auto label=std::to_string(i+1);changed|=ImGui::Checkbox(label.c_str(),&o.excludedInventory[i]);ImGui::PopID();if(i%columns!=columns-1&&i<35)ImGui::SameLine();}
        }
        if(ImGui::CollapsingHeader("補充の除外アイテム")){
            disabledTextWrapped("SDKの識別名を指定します。例: minecraft:golden_carrot。空欄は未使用です。");
            for(int i=0;i<8;++i){char value[129]{};sprintf_s(value,"%s",o.excludedItems[i].c_str());ImGui::PushID(i);ImGui::SetNextItemWidth(-1.f);
                if(ImGui::InputText("##restockExcludedItem",value,sizeof(value))){o.excludedItems[i]=value;changed=true;}ImGui::PopID();}
            if(!validHandRestockOptions(o))disabledTextWrapped("識別名を確認してください。無効な設定は保存できません。");
        }
        ImGui::TextWrapped("試験機能・初期は無効。成功した使用と単一消費を確認した後に、メインハンドと有効にしたオフハンドを補充します。所持品の同じ物から個数が多い予備を優先。手動の移動・持ち替え・ドロップ・選択変更・GUIで観測を破棄します。原因不明の減少だけでは補充しません。トーテム発動など使用callbackのない消費は未対応です。");
        break;
    }
    case Feature::WeaponSwitch: {
        auto& o = config.weaponSwitchOptions;
        constexpr char const* priorities[]{"基礎攻撃力順", "剣を優先", "斧を優先", "メイスを優先"};
        changed |= ImGui::Combo("武器の優先順", &o.priority, priorities, 4);
        changed |= ImGui::Checkbox("攻撃後に戻す (処理順は未確認)", &o.switchBack);
        changed |= ImGui::Checkbox("斧も候補にする", &o.includeAxes);
        changed |= ImGui::Checkbox("トライデントも候補にする", &o.includeTridents);
        changed |= ImGui::Checkbox("耐久値の低い武器を除外", &o.skipLowDurability);
        ImGui::TextWrapped("初期は無効。ONにして攻撃すると、ホットバーの武器から選択します。同じ優先度なら現在の武器、耐久値、若いスロット番号の順。道具の破損防止が有効なら、選んだ武器も攻撃前に確認します。");
        break;
    }
    case Feature::ToolProtection: {
        auto& o = config.toolProtectionOptions;
        changed |= ImGui::SliderInt("耐久値の下限", &o.remaining, 1, 100);
        // An empty label hashes to its current seed: retain the exact previous
        // slider ID while drawing a shorter visible label at the same spacing.
        ImGui::PushOverrideID(ImGui::GetID("耐久率の下限 (%)"));
        changed |= ImGui::SliderInt("", &o.percent, 0, 25, "%d%%");
#ifdef PRAXIS_GUI_HEADLESS_TEST
        toolPercentLabelProbe.widgetId=ImGui::GetCurrentContext()->LastItemData.ID;
#endif
        ImGui::PopID();
        ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::TextUnformatted("耐久率下限(%)");
#ifdef PRAXIS_GUI_HEADLESS_TEST
        toolPercentLabelProbe.window=ImGui::GetCurrentWindow();
        toolPercentLabelProbe.visibleWidth=ImGui::GetItemRectSize().x;
        toolPercentLabelProbe.legacyWidth=ImGui::CalcTextSize("耐久率の下限 (%)").x;
        toolPercentLabelProbe.labelRight=ImGui::GetItemRectMax().x;
        toolPercentLabelProbe.clipRight=ImGui::GetCurrentWindow()->InnerClipRect.Max.x;
        toolPercentLabelProbe.availableWidth=toolPercentLabelProbe.clipRight-ImGui::GetItemRectMin().x;
#endif
        ImGui::TextDisabled("下限で停止 (強制解除なし)");
        changed |= ImGui::Checkbox("攻撃も保護", &o.protectAttacks);
        ImGui::TextWrapped("初期は無効。ONにすると、設定した残り耐久値・耐久率の下限で採掘を止めます。攻撃の保護は上の設定で選択。押し直しても下限は解除されません。再開は道具を交換するか、この機能をOFFにします。道具の使用操作や一度に複数の耐久値を使う操作は対象外です。");
        break;
    }
    case Feature::FastRightClick:
    case Feature::FastLeftClick: {
        bool const right=feature==Feature::FastRightClick;
        auto& o=right?config.fastRightClickOptions:config.fastLeftClickOptions;
        ImGui::SeparatorText(right?"高速右クリック":"高速左クリック");
        ImGui::TextWrapped("通常のマウスボタンを押している間だけ、クライアント側で追加操作を試します。");
        ImGui::TextWrapped(right
            ? "高速右クリック: ネイティブ入力パケットと同じタイミングで、1tickにつき1回だけ使用を試します。"
            : "高速左クリック: 1ゲームtickあたり最大8回の追加破壊試行。");
        ImGui::SetNextItemWidth(220.f);
        changed |= ImGui::SliderInt(right?"1tickあたりの試行回数（右は1件に制限）"
            :"1tickあたりの追加回数",&o.clicksPerTick,1,right?64:8);
        ImGui::SetNextItemWidth(220.f);
        changed |= ImGui::SliderInt("間隔 (ゲームtick)", &o.tickInterval,1,10);
        if(right) ImGui::TextWrapped("1tickに送信できる使用トランザクションは1件のため、右クリックの追加使用は"
            "設定値にかかわらず1回です（経験値瓶・卵・雪玉などを含む）。頻度は「間隔」で調整します。"
            "ブロックの高速設置は FastBlockPlacement が担当し、この機能とは排他です。"
            "サーバーとアイテムのクールダウンはそのまま適用されます。");
        if(right) {
            changed |= ImGui::Checkbox("空中でも手持ちアイテムを使用",&o.allowAirUse);
            changed |= ImGui::Checkbox("操作可能なブロックへの使用を許可",&o.allowInteractiveBlocks);
            ImGui::SeparatorText("高速ブロック設置（独立機能）");
            ImGui::TextWrapped("高速ブロック設置は「機能」の FastBlockPlacement で設定します。");
            ImGui::TextDisabled("このページの連打設定とは別の機能です。検索欄で FastBlockPlacement / 高速ブロック設置 と入力してください。");
            ImGui::TextWrapped("食料・弓・チャージが必要なアイテムは、バニラの使用処理を壊さないため対象外です。");
        } else {
            changed |= ImGui::Checkbox("サバイバルでの破壊試行を許可（上級）",&o.allowSurvivalBreaking);
            ImGui::TextWrapped("既定はクリエイティブのブロック破壊のみです。"
                "サバイバルでは通常の押し続け破壊を維持し、追加の破壊開始試行は"
                "採掘を速めない場合があり、サーバー側の制限も受けます。");
        }
        ImGui::TextWrapped("GUI表示中・非フォーカス時・柔軟配置キー押下中は追加クリックしません。"
            "サーバーやバニラのクールダウンはそのまま適用されます。");
        break;
    }
    case Feature::AccurateBlockPlacement: {
        auto& o = config.accuratePlacementOptions;
        ImGui::SeparatorText("正確なブロック設置");
        ImGui::TextWrapped("アクションキーを押しながらブロックを設置すると、向きを制御します。");
        ImGui::BulletText("内側へ (Into) (%c): クリックした支持面の方向へ向けます",o.intoKey);
        ImGui::BulletText("反転 (Reverse) (%c): 通常の向きを反転します",o.reverseKey);
        ImGui::TextWrapped("両方のキーを押すと Into を反転します。Observerはセンサー/出力の向きが反転します。");
        ImGui::TextWrapped("対応: ピストン、Observer、ドロッパー、ディスペンサー、かまど、チェスト、樽。");
        ImGui::TextWrapped("Praxisの検証済みネイティブ設置入力経由で送ります（LHolo導入時も同じ）。サーバーが受理する向きは実機で未確認です。");
        ImGui::TextDisabled("アクションキーの変更は「キー割当」で行います。このページでは変更できません。");
        break;
    }
    case Feature::FlexibleBlockPlacement: {
        auto& o = config.flexiblePlacementOptions;
        ImGui::SeparatorText("柔軟ブロック設置 - 3モード");
        ImGui::BulletText("回転 (キー %c を押しながら): 5方向オーバーレイで向きを選択",
            o.rotationKey >= 'A' && o.rotationKey <= 'Z' ? o.rotationKey : '?');
        ImGui::BulletText("オフセット (キー %c を押しながら): 斜めまたは1ブロック離して設置",
            o.offsetKey >= 'A' && o.offsetKey <= 'Z' ? o.offsetKey : '?');
        ImGui::BulletText("隣接 (キー %c を押しながら): クリックしたブロックの隣へ設置",
            o.adjacentKey >= 'A' && o.adjacentKey <= 'Z' ? o.adjacentKey : '?');
        ImGui::TextWrapped("2つまたは3つのキーを同時に押すとモードを組み合わせます。"
            "緑の枠は実際の設置先を示します。");
        ImGui::TextWrapped("有効中に、指定した3つのキーを押しながらブロック面を狙います。中央と上下左右の5領域を選び、通常のサーバー権威配置を一度だけ呼び出します。");
        ImGui::TextDisabled("回転・オフセット・隣接のHOLDキーと修飾キーは「キー割当」で変更します。");
        ImGui::TextDisabled("既定: P=機能ON/OFF、R=回転、G=オフセット、H=隣接。UI・空手・食べ物・破壊中は介入しません。");
        ImGui::TextDisabled("ログ/ホッパー/ピストン等の状態はバニラの配置判定に委ね、支持面・到達距離・空きセルが確認できない場合は変換しません。");
        break;
    }
    case Feature::AutoTool: {
        auto& o=config.autoToolOptions;
        changed |= ImGui::Checkbox("採掘後に元のスロットへ戻す",&o.switchBack);
        changed |= ImGui::Checkbox("より速い道具のときだけ切り替え",&o.requireImprovement);
        changed |= ImGui::Checkbox("破損間近の道具を除外",&o.skipLowDurability);
        ImGui::SetNextItemWidth(220.f);
        changed |= ImGui::SliderInt("切替の最短間隔",&o.cooldownMs,0,2000,"%d ms");
        ImGui::TextWrapped("初期は無効。左ボタンでブロックを狙っている間、ホットバーの道具から耐久値を考慮して最速の物を選びます。攻撃対象・GUI・フォーカス外・未読込チャンクでは動作しません。");
        ImGui::TextDisabled("LLのItemStack::getDestroySpeedと公開イベントのみ使用");
        break;
    }
    case Feature::EffectTimer: {
        auto& o=config.informationOptions.effectTimer;
        ImGui::TextDisabled("アクティブな効果はSDKのgetAllEffects()から取得");
        changed |= ImGui::Checkbox("効果レベルを表示",&o.showAmplifier);
        changed |= ImGui::Checkbox("残り時間を表示",&o.showRemaining);
        changed |= ImGui::Checkbox("環境効果も表示",&o.showAmbient);
        changed |= ImGui::Checkbox("残り時間順に並べる",&o.sortByRemaining);
        changed |= ImGui::Checkbox("コンパクト表示",&o.compact);
        changed |= ImGui::SliderFloat("HUD X",&o.x,0,4096);
        changed |= ImGui::SliderFloat("HUD Y",&o.y,0,2160);
        changed |= ImGui::SliderFloat("HUD倍率",&o.scale,.5f,3);
        auto color=colorFloats(o.textColor);
        if(ImGui::ColorEdit4("文字色",color.data())){o.textColor=packedAbgr(color);changed=true;}
        ImGui::TextWrapped("効果時間はゲームが公開するEffectDuration(ティック)を実時間に換算します。取得できない値は表示しません。");
        break;
    }
    case Feature::AngleSnap: {
        auto& o=config.angleSnapOptions;
        ImGui::TextWrapped("「スナップ」と「固定」は別の動作です。スナップはマウス移動を刻みに丸め、"
            "固定は指定した角度（未指定なら有効化した瞬間の角度）で視線を保持します。"
            "同じ軸で両方がONの場合は固定角度を先に適用し、その値を刻みに丸めます。"
            "小さなマウス移動は内部で蓄積されるため、少しずつ動かしても次の刻みへ越えられます。"
            "機能をOFFにすると通常の視点操作へ戻ります。");
        ImGui::SeparatorText("スナップ（マウス移動を刻みに丸める）");
        changed |= ImGui::Checkbox("左右をスナップ",&o.snapYaw);
        ImGui::BeginDisabled(!o.snapYaw);
        ImGui::SetNextItemWidth(160.f);
        changed |= ImGui::SliderFloat("左右の刻み(度)",&o.yawStep,1,90,"%.1f");
        ImGui::EndDisabled();
        changed |= ImGui::Checkbox("上下をスナップ",&o.snapPitch);
        ImGui::BeginDisabled(!o.snapPitch);
        ImGui::SetNextItemWidth(160.f);
        changed |= ImGui::SliderFloat("上下の刻み(度)",&o.pitchStep,1,90,"%.1f");
        ImGui::EndDisabled();
        ImGui::SeparatorText("固定（角度を保持）");
        changed |= ImGui::Checkbox("左右の角度を固定",&o.lockYaw);
        ImGui::BeginDisabled(!o.lockYaw);
        if (ImGui::Checkbox("左右の固定角度を指定",&o.yawTargetSet) && o.yawTargetSet) {
            o.yawTarget = playerWorldYaw.load(std::memory_order_relaxed);
            changed = true;
        }
        ImGui::BeginDisabled(!o.yawTargetSet);
        ImGui::SetNextItemWidth(200.f);
        changed |= ImGui::SliderFloat("固定する左右角度(度)",&o.yawTarget,-180.f,180.f,"%.1f");
        ImGui::EndDisabled();
        if (ImGui::Button("現在の左右角度を使用")) {
            o.yawTarget = playerWorldYaw.load(std::memory_order_relaxed);
            o.yawTargetSet = true;
            changed = true;
        }
        if (!o.yawTargetSet)
            ImGui::TextDisabled("未指定: この機能をONにした時点の角度で固定します（従来の動作）。");
        ImGui::EndDisabled();
        changed |= ImGui::Checkbox("上下の角度を固定",&o.lockPitch);
        ImGui::BeginDisabled(!o.lockPitch);
        if (ImGui::Checkbox("上下の固定角度を指定",&o.pitchTargetSet) && o.pitchTargetSet) {
            o.pitchTarget = playerWorldPitch.load(std::memory_order_relaxed);
            changed = true;
        }
        ImGui::BeginDisabled(!o.pitchTargetSet);
        ImGui::SetNextItemWidth(200.f);
        changed |= ImGui::SliderFloat("固定する上下角度(度)",&o.pitchTarget,-89.f,89.f,"%.1f");
        ImGui::EndDisabled();
        if (ImGui::Button("現在の上下角度を使用")) {
            o.pitchTarget = playerWorldPitch.load(std::memory_order_relaxed);
            o.pitchTargetSet = true;
            changed = true;
        }
        if (!o.pitchTargetSet)
            ImGui::TextDisabled("未指定: この機能をONにした時点の角度で固定します（従来の動作）。");
        ImGui::EndDisabled();
        if (ImGui::Button("推奨設定: 15度スナップ・固定なし")) {
            o.lockYaw = o.lockPitch = false;
            o.snapYaw = o.snapPitch = true;
            o.yawStep = o.pitchStep = 15.f;
            o.yawTargetSet = o.pitchTargetSet = false;
            changed = true;
        }
        if (!angleSnapActive(o)) {
            ImGui::SameLine();
            ImGui::TextDisabled("現在は何も選ばれていないため動作しません。");
        }
        changed |= ImGui::Checkbox("カメラ機能中もスナップ",&o.snapWhileCameraFeature);
        ImGui::TextDisabled("刻みは1〜90度、固定角度は左右-180〜180度・上下-89〜89度。"
            "無効な値は保存も適用もしません。");
        break;
    }
    case Feature::ToggleSneakSprint: {
        auto& o=config.toggleSneakSprintOptions;
        ImGui::TextDisabled("1回押すごとに切り替え。キーの押しっぱなし・自動リピートは無視します。");
        changed |= ImGui::Checkbox("スニーク切替を有効",&o.sneakEnabled);
        changed |= ImGui::Checkbox("ダッシュ切替を有効",&o.sprintEnabled);
        ImGui::TextWrapped("スニーク切替キー: %s",
            hotkeyDisplayName(o.sneakToggleKey, o.sneakModifiers).c_str());
        ImGui::TextWrapped("ダッシュ切替キー: %s",
            hotkeyDisplayName(o.sprintToggleKey, o.sprintModifiers).c_str());
        ImGui::TextDisabled("キーと修飾キーは「キー割当」で変更できます。");
        ImGui::TextWrapped("初期は無効。設定したキーを押すたびにスニーク/ダッシュを切り替えます。実際のShift/Ctrl操作・GUI・フォーカス喪失・ワールド変更で解除します。");
        break;
    }
    case Feature::DebugScreen: {
        auto& o=config.informationOptions.debugScreen;
        ImGui::TextWrapped("追加の診断HUD。LLが公開する値だけを表示し、取得できない値は「取得不可」と明示します。");
        changed |= ImGui::Checkbox("クライアント性能",&o.clientPerformance);
        changed |= ImGui::Checkbox("サーバー性能 (観測値)",&o.serverPerformance);
        changed |= ImGui::Checkbox("見ている対象",&o.lookingAt);
        changed |= ImGui::Checkbox("ワールド診断",&o.worldDiagnostics);
        changed |= ImGui::Checkbox("取得不可の項目も表示",&o.showUnavailable);
        ImGui::TextWrapped("Java版F3風: 座標・ワールド情報を左上、性能・メモリを右上に表示します。");
        ImGui::TextDisabled("DebugScreenの表示中はミニマップを一時的に非表示にします。");
        changed |= ImGui::SliderFloat("HUD倍率",&o.scale,.5f,3);
        auto color=colorFloats(o.textColor);
        if(ImGui::ColorEdit4("文字色##debug",color.data())){o.textColor=packedAbgr(color);changed=true;}
        ImGui::TextDisabled("サーバーのヒープ・チャンク数はクライアントSDKでは公開されません");
        break;
    }
    default:
        ImGui::TextDisabled("26.60ではこの機能を準備できません");
        break;
    }
}

void drawStandaloneCardDetails(RuntimeConfig& config, std::size_t index, bool& changed) {
    if (index == kMiniHudCard) {
        auto& shape = config.shapeOverlay;
        ImGui::TextWrapped("MiniHUD相当の名前付き3D形状。各形状は独立してON/OFFでき、"
            "プレイヤー追従または固定ワールド座標を選べます。");
        // The card header above owns the single ON/OFF (shape.enabled); the
        // detail page only holds per-shape and presentation options.
        ImGui::BeginDisabled(!shape.enabled);
        bool legacyOnly = true;
        for (auto const& entry : shape.shapes) if (!entry.name.empty() && entry.enabled) legacyOnly = false;
        if (legacyOnly && (shape.legacySingleShape || shape.kind != static_cast<int>(ShapeKind::Circle)
                || shape.radius != 16.0f || shape.showReferenceRanges)) {
            if (ImGui::Button("旧・単一形状の設定を名前付き形状へ変換")) {
                auto& first = shape.shapes[0];
                first = ShapeDefinition{};
                first.name = "変換した形状";
                first.enabled = true;
                first.kind = shape.kind;
                first.radius = shape.radius;
                first.height = shape.height;
                first.width = shape.width;
                first.depth = shape.depth;
                first.segments = shape.segments;
                first.offsetY = shape.offsetY;
                first.color = shape.color;
                first.followPlayer = true;
                shape.selectedShape = 0;
                shape.legacySingleShape = false;
                changed = true;
            }
        }
        ImGui::SeparatorText("形状リスト");
        for (int i = 0; i < static_cast<int>(shape.shapes.size()); ++i) {
            auto& entry = shape.shapes[static_cast<std::size_t>(i)];
            if (entry.name.empty()) continue;
            ImGui::PushID(i);
            changed |= ImGui::Checkbox("##shape_on", &entry.enabled);
            ImGui::SameLine();
            if (ImGui::Selectable(entry.name.c_str(), shape.selectedShape == i)) {
                shape.selectedShape = i;
                changed = true;
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%s / %s", entry.followPlayer ? "追従" : "固定",
                entry.mode == static_cast<int>(ShapeRenderMode::OuterEdge) ? "外側"
                : entry.mode == static_cast<int>(ShapeRenderMode::InnerEdge) ? "内側" : "全面");
            ImGui::PopID();
        }
        auto addShapeEntry = [&](ShapeDefinition prototype) {
            bool added = false;
            for (int i = 0; i < static_cast<int>(shape.shapes.size()); ++i) {
                auto& entry = shape.shapes[static_cast<std::size_t>(i)];
                if (!entry.name.empty()) continue;
                entry = std::move(prototype);
                entry.name = "形状" + std::to_string(i + 1);
                shape.selectedShape = i;
                added = true;
                break;
            }
            if (!added && shape.shapes.size() < maxNamedShapes) {
                if (prototype.name.empty()) prototype.name = "形状" + std::to_string(shape.shapes.size() + 1);
                shape.selectedShape = static_cast<int>(shape.shapes.size());
                shape.shapes.push_back(std::move(prototype));
                added = true;
            }
            changed |= added;
        };
        if (ImGui::Button("形状を追加")) {
            ShapeDefinition entry;
            entry.enabled = true;
            entry.followPlayer = true;
            addShapeEntry(std::move(entry));
        }
        ImGui::SameLine();
        static int presetIndex = 0;
        ImGui::SetNextItemWidth(210.f);
        ImGui::Combo("##minihud_preset", &presetIndex,
            "球 半径16\0円柱 半径16 高さ16\0円 半径16\0箱 32x16x16\0");
        ImGui::SameLine();
        if (ImGui::Button("プリセットを追加")) {
            ShapeDefinition preset;
            preset.enabled = true;
            preset.followPlayer = true;
            preset.snap = static_cast<int>(ShapeBlockSnap::Center);
            switch (presetIndex) {
            case 1:
                preset.kind = static_cast<int>(ShapeKind::Cylinder);
                preset.radius = 16.f; preset.height = 16.f; break;
            case 2:
                preset.kind = static_cast<int>(ShapeKind::Circle);
                preset.radius = 16.f; preset.height = 1.f; break;
            case 3:
                preset.kind = static_cast<int>(ShapeKind::Box);
                preset.width = 32.f; preset.height = 16.f; preset.depth = 16.f; break;
            case 0:
            default:
                preset.kind = static_cast<int>(ShapeKind::Sphere);
                preset.radius = 16.f; preset.height = 16.f; break;
            }
            addShapeEntry(std::move(preset));
        }
        ImGui::SameLine();
        bool const hasSelection = shape.selectedShape >= 0
            && shape.selectedShape < static_cast<int>(shape.shapes.size())
            && !shape.shapes[static_cast<std::size_t>(shape.selectedShape)].name.empty();
        ImGui::BeginDisabled(!hasSelection);
        if (ImGui::Button("選択した形状を削除")) {
            shape.shapes[static_cast<std::size_t>(shape.selectedShape)] = {};
            changed = true;
        }
        ImGui::EndDisabled();
        ImGui::SeparatorText("選択した形状の編集");
        if (!hasSelection) {
            ImGui::TextDisabled("「形状を追加」またはプリセットから作成し、一覧で選択してください。");
        } else {
            auto& selected = shape.shapes[static_cast<std::size_t>(shape.selectedShape)];
            static char nameBuffer[33]{};
            static int lastNameIndex = -1;
            if (lastNameIndex != shape.selectedShape) {
                lastNameIndex = shape.selectedShape;
                std::snprintf(nameBuffer, sizeof(nameBuffer), "%s", selected.name.c_str());
            }
            ImGui::SetNextItemWidth(220.f);
            if (ImGui::InputText("名前", nameBuffer, sizeof(nameBuffer))) {
                if (nameBuffer[0] != '\0') { selected.name = nameBuffer; changed = true; }
            }
            ImGui::SetNextItemWidth(180.f);
            if (ImGui::Combo("形状", &selected.kind, "球（ブロック）\0円柱\0箱（ブロック）\0円（ブロック）\0")) changed = true;
            ImGui::SetNextItemWidth(180.f);
            changed |= ImGui::SliderFloat("半径 (ブロック)", &selected.radius, 1.f, 1024.f, "%.0f");
            if (selected.kind == static_cast<int>(ShapeKind::Cylinder)
                || selected.kind == static_cast<int>(ShapeKind::Box)) {
                ImGui::SetNextItemWidth(180.f);
                changed |= ImGui::SliderFloat("高さ (ブロック)", &selected.height, 1.f, 260.f, "%.0f");
            }
            auto shapeColor = colorFloats(selected.color);
            if (ImGui::ColorEdit4("形状の色", shapeColor.data())) {
                selected.color = packedAbgr(shapeColor); changed = true;
            }
            changed |= ImGui::Checkbox("プレイヤーに追従", &selected.followPlayer);
            if (!selected.followPlayer) {
                float position[3]{selected.x, selected.y, selected.z};
                ImGui::SetNextItemWidth(260.f);
                if (ImGui::InputFloat3("固定座標 X/Y/Z", position, "%.1f")) {
                    selected.x = position[0];
                    selected.y = position[1];
                    selected.z = position[2];
                    changed = true;
                }
                if (ImGui::Button("現在位置を固定アンカーに設定")) {
                    selected.x = playerWorldX.load(std::memory_order_relaxed);
                    selected.y = playerWorldY.load(std::memory_order_relaxed);
                    selected.z = playerWorldZ.load(std::memory_order_relaxed);
                    changed = true;
                }
            } else {
                ImGui::TextDisabled("現在のプレイヤー足元を基準にします。固定する場合はチェックを外してください。");
            }
            if (ImGui::CollapsingHeader("描画の詳細（面モード・スナップ・面数）")) {
                ImGui::SetNextItemWidth(180.f);
                if (ImGui::Combo("描画面", &selected.mode, "外側の面\0内側の面\0全ブロック面\0")) changed = true;
                ImGui::SetNextItemWidth(180.f);
                if (ImGui::Combo("中心スナップ", &selected.snap, "ブロック中心\0ブロック角\0スナップなし\0")) changed = true;
                if (selected.kind == static_cast<int>(ShapeKind::Circle)
                    || selected.kind == static_cast<int>(ShapeKind::Cylinder)) {
                    ImGui::SetNextItemWidth(180.f);
                    if (ImGui::Combo("軸", &selected.axis, "上 (+Y)\0下 (-Y)\0東 (+X)\0西 (-X)\0南 (+Z)\0北 (-Z)\0")) changed = true;
                }
                if (selected.kind == static_cast<int>(ShapeKind::Box)) {
                    ImGui::SetNextItemWidth(180.f);
                    changed |= ImGui::SliderFloat("幅 (ブロック)", &selected.width, 1.f, 512.f, "%.0f");
                    ImGui::SetNextItemWidth(180.f);
                    changed |= ImGui::SliderFloat("奥行き (ブロック)", &selected.depth, 1.f, 512.f, "%.0f");
                }
                ImGui::SetNextItemWidth(180.f);
                changed |= ImGui::SliderFloat("高さオフセット", &selected.offsetY, -64.f, 128.f, "%.1f");
                if (ImGui::Button("選択した形状を初期値に戻す")) {
                    auto const kind = selected.kind;
                    selected = ShapeDefinition{};
                    selected.kind = kind;
                    selected.name = "形状" + std::to_string(shape.selectedShape + 1);
                    changed = true;
                }
                ImGui::SeparatorText("面数の上限");
                changed |= ImGui::Checkbox("面数を自動調整（推奨）", &shape.autoFaceBudget);
                if (shape.autoFaceBudget) {
                    ImGui::TextDisabled("形状ごとの必要面数を計算し、通常の球・円柱は省略しません。"
                        "上限は性能保護のため %zu 面です。", maxAutoShapeFaces);
                } else {
                    ImGui::SetNextItemWidth(180.f);
                    changed |= ImGui::SliderInt("最大ブロック面数", &shape.lineBudget, 512, 65536);
                }
                ImGui::TextDisabled("現在: ブロック %d / 描画面 %d / 必要面 %d",
                    miniHudBlocks.load(std::memory_order_relaxed),
                    miniHudFaces.load(std::memory_order_relaxed),
                    miniHudRequestedFaces.load(std::memory_order_relaxed));
                if (miniHudTruncated.load(std::memory_order_relaxed))
                    ImGui::TextColored({1.f,.65f,.2f,1.f},
                        "性能上限のため、アンカーに近い面から表示し残りを省略しています。"
                        "半径を下げるか、面数の自動調整を確認してください。");
                if (miniHudBlockLimitReached.load(std::memory_order_relaxed))
                    ImGui::TextColored({1.f,.55f,.3f,1.f},
                        "ブロック上限 (65536) に達しました。半径を下げてください。");
                ImGui::TextDisabled("形はブロック単位でラスタライズし、円弧の多角形近似はしません。"
                    "固定形状はプレイヤー移動では再生成しません。");
                ImGui::TextDisabled("面モード: 外側=外周面 / 内側=内周面 / 全ブロック面=露出面すべて。"
                    "線は各面の辺として描画します。");
            }
        }
        ImGui::EndDisabled();
        ImGui::SeparatorText("このワールド / ディメンションの保存");
        auto const scope = miniHudWorldScopeStatus();
        ImGui::TextWrapped("%s", scope.c_str());
        ImGui::TextDisabled("形状リストはワールドIDとディメンションごとに分離して保存されます。"
            "別ワールドへ移動すると、そのワールドのリストを読み込みます。");
        if (ImGui::Button("このワールドの形状リストを消去")) {
            (void)resetCurrentMiniHudShapeWorld();
        }
        if (ImGui::CollapsingHeader("技術オーバーレイ（ブロックグリッド・スライム・高さ・シミュレーション・構造物）")) {
        ImGui::SeparatorText("ブロックグリッド（クライアント実測位置）");
        changed |= ImGui::Checkbox("足元のブロックグリッドを表示", &shape.blockGridEnabled);
        ImGui::BeginDisabled(!shape.blockGridEnabled);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::Combo("グリッド方式", &shape.blockGridMode,
            "全域の格子 (ALL)\0非空気ブロック (NON_AIR)\0非空気に隣接する空気 (ADJACENT)\0");
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("水平半径 (ブロック)", &shape.blockGridRadius, 1, 32);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("垂直半径 (ブロック)", &shape.blockGridVerticalRadius, 0, 32);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderFloat("グリッド面の高さ", &shape.blockGridOffset, 0.f, 0.5f, "%.2f");
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("グリッド線の上限", &shape.blockGridLineBudget, 256, 65536);
        auto gridColor = colorFloats(shape.blockGridColor);
        if (ImGui::ColorEdit4("グリッド色", gridColor.data())) {
            shape.blockGridColor = packedAbgr(gridColor); changed = true;
        }
        ImGui::TextDisabled("ALL=立方体全域の格子 / NON_AIR=実ブロックの輪郭 / ADJACENT=空気セルの輪郭。"
            "読込済みチャンクの実データだけを読み、8ブロック移動するまで再生成しません。");
        if (technicalOverlayTruncated.load(std::memory_order_relaxed))
            ImGui::TextColored({1.f,.65f,.2f,1.f},"線数上限に達したため一部を省略しています。上限を上げてください。");
        ImGui::TextDisabled("現在の描画線数: %d", technicalBlockGridLines.load(std::memory_order_relaxed));
        ImGui::EndDisabled();

        ImGui::SeparatorText("スライムチャンク（統合版の座標アルゴリズム）");
        changed |= ImGui::Checkbox("スライムチャンクを表示", &shape.slimeChunks.enabled);
        ImGui::BeginDisabled(!shape.slimeChunks.enabled);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("表示半径 (チャンク)", &shape.slimeChunks.radiusChunks, 1, 32);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("最小Y", &shape.slimeChunks.minY, -64, 319);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("最大Y", &shape.slimeChunks.maxY, -63, 320);
        if (shape.slimeChunks.maxY <= shape.slimeChunks.minY)
            shape.slimeChunks.maxY = shape.slimeChunks.minY + 1;
        changed |= ImGui::Checkbox("中間面も表示", &shape.slimeChunks.showVolume);
        auto slimeColor = colorFloats(shape.slimeChunks.color);
        if (ImGui::ColorEdit4("スライム面の色", slimeColor.data())) {
            shape.slimeChunks.color = packedAbgr(slimeColor); changed = true;
        }
        auto slimeEdge = colorFloats(shape.slimeChunks.edgeColor);
        if (ImGui::ColorEdit4("スライム境界の色", slimeEdge.data())) {
            shape.slimeChunks.edgeColor = packedAbgr(slimeEdge); changed = true;
        }
        ImGui::TextDisabled("シード非依存のBEアルゴリズム（チャンク座標のみ）。"
            "現在の読込範囲内で該当: %d チャンク", technicalSlimeChunks.load(std::memory_order_relaxed));
        ImGui::TextDisabled("検証済み黄金値: chunk(-1,0)/chunk(109,3)=該当, chunk(0,0)/chunk(110,3)=非該当。");
        ImGui::EndDisabled();

        ImGui::SeparatorText("高さマップ（クライアント受信値）");
        changed |= ImGui::Checkbox("クライアント高さマップを表示", &shape.heightmap.enabled);
        ImGui::BeginDisabled(!shape.heightmap.enabled);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("表示半径 (ブロック)", &shape.heightmap.radius, 4, 64);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderFloat("不透明度", &shape.heightmap.opacity, 0.05f, 0.9f, "%.2f");
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderFloat("表面オフセット", &shape.heightmap.surfaceOffset, 0.0f, 0.5f, "%.3f");
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::Combo("色", &shape.heightmap.colorMode, "高さのグラデーション\0単色\0");
        auto heightColor = colorFloats(shape.heightmap.flatColor);
        if (ImGui::ColorEdit4("単色の色", heightColor.data())) {
            shape.heightmap.flatColor = packedAbgr(heightColor); changed = true;
        }
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("1tickの読取列", &shape.heightmap.scanBudget, 64, 2048);
        changed |= ImGui::Checkbox("高さマップ不正時は読込済み列を走査", &shape.heightmap.fallbackColumnScan);
        char const* heightSource = heightmapSource.load(std::memory_order_relaxed) == 1
            ? "クライアント高さマップ (BlockSource::getHeightmapPos)"
            : heightmapSource.load(std::memory_order_relaxed) == 2
                ? "読込済み列スキャン（フォールバック）" : "未計測";
        ImGui::TextDisabled("表示列: %d / データ源: %s",
            heightmapColumns.load(std::memory_order_relaxed), heightSource);
        ImGui::TextDisabled("サーバー権威の高さマップではありません。読込済みチャンクのみを表示します。");
        ImGui::EndDisabled();

        ImGui::SeparatorText("シミュレーション距離（BEルール）");
        changed |= ImGui::Checkbox("シミュレーション範囲を表示", &shape.simulation.enabled);
        ImGui::BeginDisabled(!shape.simulation.enabled);
        changed |= ImGui::Checkbox("クライアントのLevel値を優先", &shape.simulation.useClientTickRange);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("手動フォールバック距離 (チャンク)", &shape.simulation.manualSimulationChunks, 4, 12);
        changed |= ImGui::Checkbox("ランダムティック対象チャンク格子", &shape.simulation.showChunkTickGrid);
        changed |= ImGui::Checkbox("スポーン範囲 (24 / 上限)", &shape.simulation.showSpawnRange);
        changed |= ImGui::Checkbox("ランダムデスポーン範囲 (32 / 上限)", &shape.simulation.showRandomDespawnRange);
        changed |= ImGui::Checkbox("即時デスポーン範囲", &shape.simulation.showImmediateDespawnRange);
        auto tickColor = colorFloats(shape.simulation.tickColor);
        if (ImGui::ColorEdit4("ティック格子の色", tickColor.data())) {
            shape.simulation.tickColor = packedAbgr(tickColor); changed = true;
        }
        auto spawnColor = colorFloats(shape.simulation.spawnColor);
        if (ImGui::ColorEdit4("スポーン範囲の色", spawnColor.data())) {
            shape.simulation.spawnColor = packedAbgr(spawnColor); changed = true;
        }
        auto despawnColor = colorFloats(shape.simulation.despawnColor);
        if (ImGui::ColorEdit4("デスポーン範囲の色", despawnColor.data())) {
            shape.simulation.despawnColor = packedAbgr(despawnColor); changed = true;
        }
        int const simSource = technicalSimulationSource.load(std::memory_order_relaxed);
        int const simChunks = technicalSimulationChunks.load(std::memory_order_relaxed);
        ImGui::TextDisabled("現在値: %s",
            simChunks < 0 ? "未計測"
            : simSource == 1 ? "Level::getChunkTickRange() の受信値"
            : "手動フォールバック（推定）");
        if (simChunks >= 0) {
            auto const ranges = bedrockSpawnRanges(simChunks);
            ImGui::TextDisabled("距離 %d チャンク: スポーン %.0f..%.0f / 即時デスポーン %.0f%s",
                simChunks, ranges.minSpawn, ranges.maxSpawn, ranges.immediateDespawn,
                ranges.taxicabLimited ? " + タクシー距離上限" : "");
        }
        ImGui::TextDisabled("BE仕様表（Minecraft Wiki）に基づく表示です。サーバー側の実設定を"
            "直接問い合わせた値ではありません。");
        ImGui::EndDisabled();

        ImGui::SeparatorText("構造物の範囲");
        changed |= ImGui::Checkbox("構造物範囲を表示", &shape.structures.enabled);
        ImGui::BeginDisabled(!shape.structures.enabled);
        changed |= ImGui::Checkbox("読込済みチャンクのハードコード生成領域を表示",
            &shape.structures.showLoadedSpawningAreas);
        ImGui::TextDisabled("クライアント LevelChunk の mSpawningAreas（要塞・魔女の小屋・海底神殿・"
            "ピリジャーの前哨基地・村）のみ。空なら『データなし』であり『構造物なし』ではありません。");
        ImGui::TextDisabled("読込済みチャンク: %d / 検出領域: %d",
            technicalStructureChunks.load(std::memory_order_relaxed),
            technicalStructureAreas.load(std::memory_order_relaxed));
        changed |= ImGui::Checkbox("手動範囲を表示（サーバーデータではありません）", &shape.structures.manualEnabled);
        ImGui::BeginDisabled(!shape.structures.manualEnabled);
        int manualMin[3]{shape.structures.manualMinX, shape.structures.manualMinY, shape.structures.manualMinZ};
        int manualMax[3]{shape.structures.manualMaxX, shape.structures.manualMaxY, shape.structures.manualMaxZ};
        ImGui::SetNextItemWidth(280.f);
        if (ImGui::InputInt3("手動 最小 X/Y/Z", manualMin)) {
            shape.structures.manualMinX = manualMin[0];
            shape.structures.manualMinY = manualMin[1];
            shape.structures.manualMinZ = manualMin[2];
            changed = true;
        }
        ImGui::SetNextItemWidth(280.f);
        if (ImGui::InputInt3("手動 最大 X/Y/Z", manualMax)) {
            shape.structures.manualMaxX = manualMax[0];
            shape.structures.manualMaxY = manualMax[1];
            shape.structures.manualMaxZ = manualMax[2];
            changed = true;
        }
        if (ImGui::Button("現在位置を手動範囲の最小角に設定")) {
            shape.structures.manualMinX = blockFloor(playerWorldX.load(std::memory_order_relaxed));
            shape.structures.manualMinY = blockFloor(playerWorldY.load(std::memory_order_relaxed));
            shape.structures.manualMinZ = blockFloor(playerWorldZ.load(std::memory_order_relaxed));
            shape.structures.manualMaxX = shape.structures.manualMinX + 16;
            shape.structures.manualMaxY = shape.structures.manualMinY + 16;
            shape.structures.manualMaxZ = shape.structures.manualMinZ + 16;
            changed = true;
        }
        ImGui::TextDisabled("手動範囲はユーザー入力のみで、サーバーの構造物情報ではありません。");
        ImGui::EndDisabled();
        ImGui::EndDisabled();

        ImGui::SeparatorText("参考円（旧設定）");
        changed |= ImGui::Checkbox("スポーン／デスポーンの参考円", &shape.showReferenceRanges);
        ImGui::BeginDisabled(!shape.enabled || !shape.showReferenceRanges);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderFloat("デスポーン参考半径", &shape.despawnRadius, 1.f, 1024.f, "%.0f");
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderFloat("スポーン参考半径", &shape.spawnRadius, 1.f, 1024.f, "%.0f");
        ImGui::TextDisabled("参考円はJava版の既定値(128/24)を初期値とする表示であり、"
            "BEサーバーの実ルール取得値ではありません。");
        ImGui::EndDisabled();
        ImGui::SeparatorText("技術情報の扱い");
        ImGui::TextWrapped("スライムチャンクはシード非依存のBEアルゴリズム、高さマップはクライアントが"
            "受信した読込済みチャンクの値、シミュレーション範囲はBE仕様表とクライアントLevel値、"
            "構造物はクライアントLevelChunkの生成領域と明示的な手動範囲です。");
        ImGui::TextDisabled("サーバー権威の高さマップ・サーバー側スポーン設定・未受信の構造物は推測表示しません。"
            "MiniHUDの全設定はこのワールド/ディメンション単位で保存されます。");
        }
        return;
    }
    // FastBlockPlacement: an independent entry, no longer nested under FastRightClick.
    ImGui::TextWrapped("通常のブロック設置を、ネイティブの設置クロックとBuildContextに沿って加速します。FastRightClickの連打とは別の機能です。");
    // The card header above owns the single ON/OFF (config.fastBlockPlacement).
    ImGui::TextDisabled("上のON/OFFボタンだけが有効化スイッチです。設定ファイルへ保存され、再起動・ワールド移動後も維持されます。");
    ImGui::TextWrapped("マルチプレイへ参加すると、この設定から安全ゲートを自動で開きます。追加の有効化チェックや手動アームはありません。");
    ImGui::BeginDisabled(!config.fastBlockPlacement);
    ImGui::SetNextItemWidth(160.f);
    changed |= ImGui::SliderInt("再試行の最小間隔 (tick)", &config.fastBlockPlacementRemoteTicks, 3, 40);
    ImGui::TextDisabled("3 tick未満は保存・適用しません。");
    ImGui::TextDisabled("マルチプレイの自動判定: %s", fastBlockPlacementRemoteTrial() ? "有効（安全ゲート稼働中）" : "バニラ速度");
    if (fastBlockPlacementNativeTimingRejected()) {
        ImGui::TextColored({1.0f,.65f,.25f,1.f},
            "このワールドでは26.60のネイティブ継続が短縮タイマーを受け付けませんでした"
            "（ビルド時計と設置先が変化せず）。バニラ速度へ戻しています。偽の加速表示はしません。"
            "ON/OFFを切り直すと再試行します。");
    } else if (fastBlockPlacementRemoteTrialTripped()) {
        ImGui::TextColored({1.0f,.55f,.3f,1.f},
            "設置の巻き戻しを検出したため一時停止しました。バニラ速度へ戻り、条件が整えば自動で再試行します。"
            "すぐ再試行する場合はこのON/OFFを切り直してください。");
    }
    ImGui::TextDisabled("設置先・支持面・移動後の再武装はネイティブの最新ヒットで判定し、古いターゲットを再利用しません。");
    ImGui::EndDisabled();
    ImGui::SeparatorText("安全装置");
    ImGui::BulletText("マルチプレイでは最小間隔を空け、同じ設置先セルを短時間に再試行しません。");
    ImGui::BulletText("ネイティブのビルド時計・最終設置位置・設置先のいずれも変化しない試行が続くと停止します。");
    ImGui::BulletText("食べ物・弓・チャージ系など使用継続のあるアイテムは対象外です。");
    ImGui::BulletText("GUI表示中・フォーカス喪失中・柔軟配置キー押下中は追加設置しません。");
    ImGui::TextDisabled("サーバー側のクールダウンと権威判定は常に優先されます。");
}

bool drawCardIcon(char const* id, bool favorite, bool active = false) {
    ImVec2 const size{std::max(30.f,ImGui::GetFrameHeight()),ImGui::GetFrameHeight()};
    ImVec2 const start = ImGui::GetCursorScreenPos();
    bool const pressed = ImGui::InvisibleButton(id,size,ImGuiButtonFlags_EnableNav);
    bool const hovered = ImGui::IsItemHovered();
    auto* draw = ImGui::GetWindowDrawList();
    ImU32 const background = ImGui::GetColorU32(
        hovered ? ImGuiCol_ButtonHovered : active ? ImGuiCol_ButtonActive : ImGuiCol_Button);
    ImU32 const foreground = ImGui::GetColorU32(ImGuiCol_Text);
    draw->AddRectFilled(start, {start.x + size.x, start.y + size.y}, background, 5.0f);
    if(ImGui::IsItemFocused())draw->AddRect(start,{start.x+size.x,start.y+size.y},ImGui::GetColorU32(ImGuiCol_CheckMark),5.f,0,1.5f);
    ImVec2 const center{start.x + size.x * 0.5f, start.y + size.y * 0.5f};
    if (!favorite) {
        draw->AddCircle(center, 5.0f, foreground, 12, 1.8f);
        draw->AddCircleFilled(center, 1.8f, foreground, 10);
        for (int spoke = 0; spoke < 8; ++spoke) {
            float const angle = static_cast<float>(spoke) * 3.14159265f / 4.0f;
            draw->AddLine({center.x + std::cos(angle) * 6.0f, center.y + std::sin(angle) * 6.0f},
                          {center.x + std::cos(angle) * 8.0f, center.y + std::sin(angle) * 8.0f},
                          foreground, 1.8f);
        }
    } else {
        ImVec2 points[10];
        for (int point = 0; point < 10; ++point) {
            float const radius = point % 2 == 0 ? 8.0f : 3.6f;
            float const angle = -3.14159265f * 0.5f
                + static_cast<float>(point) * 3.14159265f / 5.0f;
            points[point] = {center.x + std::cos(angle) * radius,
                             center.y + std::sin(angle) * radius};
        }
        if (active) draw->AddConvexPolyFilled(points, 10, foreground);
        else draw->AddPolyline(points, 10, foreground, ImDrawFlags_Closed, 1.7f);
    }
    return pressed;
}

void drawProfiles(RuntimeConfig& config, bool& changed,std::uint64_t& revision,std::uint32_t& bindingEdits) {
    static char profileName[49]{};
    static std::string selected;
    static std::string status;
    ImGui::SeparatorText("保存済み設定");
    auto const profiles=listRuntimeProfiles();
    auto const listHeight=ImGui::GetTextLineHeightWithSpacing()*static_cast<float>(std::clamp<std::size_t>(profiles.size(),2,7))+ImGui::GetStyle().WindowPadding.y*2;
    ImGui::BeginChild("##saved_configs",{0.f,listHeight},ImGuiChildFlags_Borders);
    if(profiles.empty())ImGui::TextDisabled("保存済みプロファイルはありません。");
    for (auto const& name : profiles)
        if (ImGui::Selectable(name.c_str(), selected == name)) selected = name;
    ImGui::EndChild();
    bool const hasSelection = !selected.empty()&&std::find(profiles.begin(),profiles.end(),selected)!=profiles.end();
    if (!hasSelection) ImGui::BeginDisabled();
    if (ImGui::Button("読み込む", {110.0f, 31.0f})) {
        bool const loaded = loadRuntimeProfile(selected);
        status = loaded ? "読込を受け付けました" : "設定を読み込めませんでした";
        if (loaded) {
            auto view=runtimeConfigView();config=std::move(view.config);revision=view.revision;
            changed=false;bindingEdits=0;
        }
    }
    if(ImGui::GetContentRegionAvail().x>240.f)ImGui::SameLine();
    if(ImGui::Button("削除",{110.f,31.f}))ImGui::OpenPopup("プロファイル削除の確認");
    if (!hasSelection) ImGui::EndDisabled();
    if(ImGui::BeginPopupModal("プロファイル削除の確認",nullptr,ImGuiWindowFlags_AlwaysAutoResize)){
        ImGui::TextWrapped("%s",selected.c_str());
        if(ImGui::Button("削除する")&&hasSelection){
        status = deleteRuntimeProfile(selected) ? "削除を受け付けました" : "設定を削除できませんでした";
        selected.clear();ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();if(ImGui::Button("キャンセル"))ImGui::CloseCurrentPopup();ImGui::EndPopup();
    }
    ImGui::SeparatorText("現在の設定を保存");

    ImGui::TextUnformatted("現在の設定: config.json");
    if (ImGui::Button("現在の設定を保存", {180.0f, 32.0f}))
        status = flushRuntimeConfigAndWait(revision,2000)
            ? "ディスクへ保存しました"
            : "保存が完了していません。ストレージの再試行状態を確認してください";
    ImGui::TextUnformatted("設定名");
    ImGui::SetNextItemWidth(std::min(320.f,ImGui::GetContentRegionAvail().x));
    ImGui::InputText("##profile_name",profileName,sizeof(profileName));
    if (ImGui::Button("名前を付けて保存", {180.0f, 32.0f})) {
        if (changed) {
            if(!updateRuntimeConfigIfRevision(config,revision,bindingEdits)) {
                changed=false;
                status="設定の更新が拒否されたためプロファイルを保存できませんでした。";
                return;
            }
            auto view=runtimeConfigView();config=std::move(view.config);revision=view.revision;
            changed=false;bindingEdits=0;
        }
        status = saveRuntimeProfile(profileName) ? "保存を受け付けました" : "設定名または保存先を確認してください";
    }
    ImGui::TextWrapped("%s", storageStatusJa(configStorageStatus()).c_str());
    if (!status.empty()) disabledTextWrapped(status.c_str());
}

void drawPreviewSettings(RuntimeConfig& config, bool& changed) {
    auto& o=config.informationOptions;
    changed |= ImGui::Checkbox("バンドルの中身", &o.bundlePreview);
    if(ImGui::IsItemHovered())ImGui::SetTooltip("初期は無効。インベントリのバンドルにカーソルを合わせると中身を表示します。Shift限定やホットバー表示は下の設定で選べます。");
    changed |= ImGui::Checkbox("耐久値の説明を追加", &o.durabilityInformation);
    changed |= ImGui::Checkbox("詳細ツールチップ", &o.advancedTooltips);
    if(ImGui::IsItemHovered())ImGui::SetTooltip("通常の所持品ツールチップの下にID・補助値・個数・耐久値を追加します。中身プレビューが有効な箱では既存プレビューを優先します。");
    if (ImGui::CollapsingHeader("バンドルの表示")) {
        changed |= ImGui::Checkbox("ホットバーでも表示", &o.bundleShowInHotbar);
        changed |= ImGui::Checkbox("空きスロットも表示", &o.bundleShowEmpty);
        changed |= ImGui::Checkbox("Shiftを押した時だけ表示", &o.bundleRequireShift);
        changed |= ImGui::Checkbox("個数を表示", &o.bundleShowItemCount);
        changed |= ImGui::Checkbox("スロット番号を表示", &o.bundleShowSlotNumbers);
        changed |= ImGui::SliderFloat("バンドル倍率", &o.bundleScale, .75f, 2);
    }
}
#ifdef PRAXIS_GUI_HEADLESS_TEST
std::vector<std::string> hudSettingsTestSections;
// Actual widget IDs captured with the live ID stack so the offline UI test can
// activate the same selectable/toggle the player sees.
struct HudCardTestProbe { int card{}; ImGuiID selectId{}; ImGuiID toggleId{}; bool on{}; };
std::vector<HudCardTestProbe> hudSettingsTestCards;
int hudSettingsTestDetailCard{-1};
#endif
static int hudLayoutTargetRequest=-1;
void drawHudSettings(RuntimeConfig& config, bool& changed, int& selected) {
#ifdef PRAXIS_GUI_HEADLESS_TEST
    hudSettingsTestSections.clear();
    hudSettingsTestCards.clear();
#endif
    static char hudSearch[128]{};
    auto& o=config.informationOptions;
    auto& player=o.playerHud;
    ImGui::TextUnformatted("HUD");
    ImGui::SetNextItemWidth(-1.f);
    ImGui::InputTextWithHint("##hud_search", "HUD名・説明を検索", hudSearch, sizeof(hudSearch));
    if(ImGui::Button("HUD配置を開く")){hudLayoutTargetRequest=-1;selected=-9;}
    if(ImGui::IsItemHovered())ImGui::SetTooltip("HUDの位置と倍率をまとめて調整します");

    struct HudCard { char const* title; char const* search; char const* description;
                     bool* on; bool placement; bool tabTps{}; };
    HudCard cardsHud[]{
        {"情報HUD", "Information 座標 方角 FPS 見ている対象 ブロック メモリ 文字色",
         "座標・方角・FPS・見ている対象などの情報一覧", &o.infoHud, true},
        {"装備・耐久HUD", "Equipment Armor Durability 装備の耐久値",
         "装備の耐久値と表示形式", &o.durabilityHud, true},
        {"オフハンドHUD", "Offhand 左手 個数 耐久値 空スロット",
         "左手アイテムの個数・耐久値", &player.offhandHud, true},
        {"満腹度HUD / AppleSkin", "Food Hunger Saturation AppleSkin 隠し満腹度 消耗度 手持ちの食べ物",
         "食料回復見込み・隠し満腹度・AppleSkin表示", &player.foodHud, false},
        {"状態効果HUD", "EffectTimer Potion Effects 残り時間 効果",
         "効果の残り時間とレベル", &config.effectTimer, true},
        {"チャンク情報HUD", "Chunks ChunkBorders チャンク座標 高さ",
         "現在チャンクと高さの範囲", &config.chunkBorder.showHud, true},
        {"TabTPS", "TabTPS TPS MSPT Ping CPU メモリ サーバー性能",
         "サーバー観測値のTab/ActionBar/BossBar表示", nullptr, true, true},
        {"設計図・材料HUD / HUD配置", "Schematic Materials LHolo HUD Layout Editor 位置 倍率",
         "設計図と材料の表示はLHolo側。配置はHUD配置で調整", nullptr, true},
        {"照準ブロック情報 (Jade相当)", "BlockInfo Jade WAILA 照準 ブロック エンティティ アイコン パネル",
         "照準先のブロック・エンティティ情報（Jade相当）", &o.blockInfoHud, false},
    };
    constexpr int hudCardCount=int(std::size(cardsHud));
    static int hudDetail=0;
    if(hudDetail<0||hudDetail>=hudCardCount)hudDetail=0;

    auto const avail=ImGui::GetContentRegionAvail();
    bool const twoPane=avail.x>=560.f;
    float const listWidth=std::clamp(avail.x*0.34f,200.f,300.f);
    if(twoPane)ImGui::BeginChild("##hud_card_list",{listWidth,0.f},ImGuiChildFlags_Borders);
    else ImGui::BeginChild("##hud_card_list",{0.f,avail.y*0.5f},ImGuiChildFlags_Borders);
    int visible=0;int firstVisible=hudDetail;
    constexpr char const* shortTitles[]{"情報HUD","装備・耐久","オフハンド","満腹度 / AppleSkin","状態効果","チャンク情報","TabTPS","LHolo 設計図・材料","照準情報 / Jade"};
    bool const table=ImGui::BeginTable("##HudSelectorRows",2,ImGuiTableFlags_SizingStretchProp|ImGuiTableFlags_BordersInnerH|ImGuiTableFlags_NoPadOuterX);
    if(table){ImGui::TableSetupColumn("##name",ImGuiTableColumnFlags_WidthStretch);ImGui::TableSetupColumn("##state",ImGuiTableColumnFlags_WidthFixed,ImGui::GetFontSize()*3.4f);}
    for(int i=0;i<hudCardCount;++i) {
        auto const& card=cardsHud[i];
        if(!matches(card.title,card.search,hudSearch))continue;
        ++visible;if(visible==1)firstVisible=i;
#ifdef PRAXIS_GUI_HEADLESS_TEST
        hudSettingsTestSections.emplace_back(card.title);
#endif
        ImGui::PushID(i);
        if(table){ImGui::TableNextRow();ImGui::TableSetColumnIndex(0);}
        if(ImGui::Selectable(shortTitles[i],hudDetail==i))hudDetail=i;
        if(ImGui::IsItemHovered())ImGui::SetTooltip("%s",card.description);
#ifdef PRAXIS_GUI_HEADLESS_TEST
        HudCardTestProbe probe{};probe.card=i;probe.selectId=ImGui::GetItemID();
#endif
        if(card.on){
            if(table)ImGui::TableSetColumnIndex(1);
            if(ImGui::SmallButton(*card.on?"ON":"OFF")){*card.on=!*card.on;changed=true;}
#ifdef PRAXIS_GUI_HEADLESS_TEST
            probe.toggleId=ImGui::GetItemID();probe.on=*card.on;
#endif
        } else {
            if(table)ImGui::TableSetColumnIndex(1);
            ImGui::TextDisabled(card.tabTps ? "設定" : "LHolo");
        }
#ifdef PRAXIS_GUI_HEADLESS_TEST
        hudSettingsTestCards.push_back(probe);
#endif
        ImGui::PopID();
    }
    if(table)ImGui::EndTable();
    if(!visible){disabledTextWrapped("条件に一致するHUDはありません。");if(ImGui::Button("絞り込み解除"))hudSearch[0]=0;}
    ImGui::EndChild();

    if(hudDetail<firstVisible||hudDetail>=hudCardCount||!matches(cardsHud[hudDetail].title,cardsHud[hudDetail].search,hudSearch)){
        if(visible)hudDetail=firstVisible;
    }
    if(!visible){
#ifdef PRAXIS_GUI_HEADLESS_TEST
        hudSettingsTestDetailCard=-1;
#endif
        return;
    }
    auto const& card=cardsHud[hudDetail];
#ifdef PRAXIS_GUI_HEADLESS_TEST
    hudSettingsTestDetailCard=hudDetail;
#endif
    if(twoPane){ImGui::SameLine();ImGui::BeginChild("##hud_detail",{0.f,0.f},ImGuiChildFlags_Borders);}
    else ImGui::BeginChild("##hud_detail",{0.f,0.f},ImGuiChildFlags_Borders);
    ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark),"%s",card.title);
    disabledTextWrapped(card.description);
    if(card.on){
        if(*card.on)ImGui::TextColored({0.34f,0.84f,0.55f,1.f},"状態: ON");
        else ImGui::TextColored({1.f,.70f,.25f,1.f},"状態: OFF");
        if(ImGui::Button(*card.on?"OFFにする":"ONにする")){*card.on=!*card.on;changed=true;}
    }
    ImGui::SeparatorText("表示内容");
    ImGui::PushID(hudDetail);
    switch(hudDetail){
    case 0:
        changed |= ImGui::Checkbox("取得不可も表示", &o.showUnavailable);
        for (unsigned i=0;i<o.lines.size();++i)
            changed |= ImGui::Checkbox(informationDisplayNames[i], &o.lines[i]);
        ImGui::TextDisabled("照準ブロック情報 (Jade相当) は専用のHUDカードに移動しました。");
        ImGui::SeparatorText("位置・外観");
        changed |= ImGui::SliderFloat("HUD X", &o.x, 0, 4096);
        changed |= ImGui::SliderFloat("HUD Y", &o.y, 0, 2160);
        changed |= ImGui::SliderFloat("HUD倍率", &o.scale, .5f, 3);
        {auto color = colorFloats(o.textColor);
         if (ImGui::ColorEdit4("HUD文字色", color.data())) {o.textColor=packedAbgr(color); changed=true;}}
        ImGui::SeparatorText("詳細");
        // The sampler is separate from the always-visible HUD.
        changed |= ImGui::Checkbox("ブロック比較用の状態取得",&o.inspector.blockState);
        if(ImGui::IsItemHovered())ImGui::SetTooltip("比較データはF10のブロック比較ページだけに表示します");
        break;
    case 1:
        changed |= ImGui::SliderFloat("装備X", &o.durabilityX, 0, 4096);
        changed |= ImGui::SliderFloat("装備Y", &o.durabilityY, 0, 2160);
        changed |= ImGui::Combo("表示形式", &o.durabilityMode, "バー+数値\0数値\0バー\0");
        changed |= ImGui::Checkbox("無傷の装備も表示", &o.durabilityShowFull);
        break;
    case 2:
        changed |= ImGui::Checkbox("空でも表示", &player.offhandShowEmpty);
        changed |= ImGui::Checkbox("個数", &player.offhandShowCount);
        changed |= ImGui::Checkbox("耐久値", &player.offhandShowDurability);
        changed |= ImGui::SliderFloat("オフハンドX", &player.offhandX,0,4096);
        changed |= ImGui::SliderFloat("オフハンドY", &player.offhandY,0,2160);
        changed |= ImGui::SliderFloat("オフハンド倍率", &player.offhandScale,.5f,3);
        break;
    case 3:
        ImGui::TextWrapped("AppleSkin: バニラの満腹度バーに半透明の食料回復見込みと金色の隠し満腹度枠を重ねます。");
        ImGui::TextDisabled("ゲームの満腹度バーの位置に自動追従します。別の位置・倍率の指定は不要です。");
        ImGui::TextDisabled("取得できない値は描画しません。クリエイティブでは表示されません。");
        ImGui::SeparatorText("現在の観測値");
        {
            auto snapshot = informationSnapshot();
            if (snapshot && informationCurrent(*snapshot,worldGeneration.load(),GetTickCount64())) {
                auto lines = foodHudLinesJa(snapshot->food);
                for (auto const& line : lines) if (!line.empty()) ImGui::TextWrapped("%s",line.c_str());
            } else ImGui::TextDisabled("ワールドに入ると、公開SDKから取得可能な値を表示します。");
        }
        ImGui::TextDisabled("専用のテキストHUDは廃止。公開SDKのゲームUI描画を利用します。");
        break;
    case 4: {
        auto& e=o.effectTimer;
        ImGui::TextDisabled("アクティブな効果はSDKのgetAllEffects()から取得");
        changed |= ImGui::Checkbox("残り時間を表示",&e.showRemaining);
        changed |= ImGui::Checkbox("効果レベルを表示",&e.showAmplifier);
        changed |= ImGui::SliderFloat("効果X", &e.x,0,4096);
        changed |= ImGui::SliderFloat("効果Y", &e.y,0,2160);
        changed |= ImGui::SliderFloat("効果倍率", &e.scale,.5f,3);
        break; }
    case 5:
        ImGui::TextDisabled("ChunkBordersを有効にしたとき表示");
        ImGui::TextDisabled("表示距離・高さ範囲は「機能」のChunkBorders設定で調整します。");
        break;
    case 6:
        tabtps::drawTabTpsSettingsPage();
        break;
    case 7:
        disabledTextWrapped("設計図と材料の表示切替はLHoloで設定");
        break;
    case 8:
        // The card header above owns the single ON/OFF for blockInfoHud; the
        // detail page only holds its options, so the enable is never doubled.
        ImGui::BeginDisabled(!o.blockInfoHud);
        changed |= ImGui::Checkbox("ローカライズ表示名を使う",&o.blockInfoShowDisplayName);
        changed |= ImGui::Checkbox("ブロック状態を表示",&o.blockInfoShowStates);
        changed |= ImGui::Checkbox("距離を表示",&o.blockInfoShowDistance);
        changed |= ImGui::Checkbox("レジストリIDを表示",&o.blockInfoShowId);
        changed |= ImGui::Checkbox("エンティティ名と体力を表示",&o.blockInfoEntities);
        ImGui::BeginDisabled(!o.blockInfoEntities);
        changed |= ImGui::Checkbox("体力を表示",&o.blockInfoShowHealth);
        ImGui::EndDisabled();
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderInt("状態の最大表示数",&o.blockInfoMaxParts,1,6);
        changed |= ImGui::Checkbox("実際のブロック/アイテムアイコンを表示",&o.blockInfoShowIcon);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderFloat("パネル倍率",&o.blockInfoScale,.5f,2.5f);
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderFloat("パネル横オフセット",&o.blockInfoOffsetX,-400.f,400.f,"%.0f");
        ImGui::SetNextItemWidth(180.f);
        changed |= ImGui::SliderFloat("パネル縦オフセット",&o.blockInfoOffsetY,-80.f,240.f,"%.0f");
        ImGui::TextDisabled("ブロック状態はSDKが公開する値だけを表示します。硬度など未公開の値は表示しません。");
        ImGui::EndDisabled();
        break;
    }
    ImGui::PopID();
    if(card.placement){
        ImGui::SeparatorText("プレビューで位置・倍率を調整");
        constexpr int targetForCard[]{0,1,2,-1,5,4,-1,6,-1};
        if(hudDetail==6){
            if(ImGui::Button("Tab 配置")){hudLayoutTargetRequest=8;selected=-9;}
            if(ImGui::Button("Action Bar 配置")){hudLayoutTargetRequest=9;selected=-9;}
            if(ImGui::Button("Boss Bar 配置")){hudLayoutTargetRequest=10;selected=-9;}
        }else if(hudDetail==7){
            if(ImGui::Button("設計図HUDの配置")){hudLayoutTargetRequest=6;selected=-9;}
            if(ImGui::GetContentRegionAvail().x>ImGui::GetFontSize()*10.f)ImGui::SameLine();
            if(ImGui::Button("材料HUDの配置")){hudLayoutTargetRequest=7;selected=-9;}
        }else if(ImGui::Button("このHUDの配置を開く")){hudLayoutTargetRequest=targetForCard[hudDetail];selected=-9;}
    }
    ImGui::EndChild();
}
void drawDeathHistorySection() {
    auto log=deathLogSnapshot();
    ImGui::TextDisabled("最大64件。新しい順。地図の最後の死亡地点マーカーは維持されます。");
    ImGui::TextWrapped("状態: %s",log->status.c_str());
    if(log->session.valid())
        ImGui::TextDisabled("%s",log->persistent?"永続ワールド":"セッション限定");
    if(log->entries.empty())ImGui::TextUnformatted("記録はまだありません。");
    else {
        if(ImGui::Button("クリップボードへコピー")) {
            std::string lines;
            for(auto const& row:log->entries) {
                char line[160]{};
                std::snprintf(line,sizeof(line),"%llu, %d, %.2f, %.2f, %.2f\n",
                    static_cast<unsigned long long>(row.unixSeconds),row.dimension,row.x,row.y,row.z);
                lines+=line;
            }
            ImGui::SetClipboardText(lines.c_str());
        }
        ImGui::SameLine();
        if(ImGui::Button("履歴を消去")) (void)clearDeathLog();
        for(auto const& row:log->entries) {
            char date[40]="日時不明";
            std::time_t when=static_cast<std::time_t>(row.unixSeconds);
            std::tm local{};
            if(localtime_s(&local,&when)==0)
                std::strftime(date,sizeof(date),"%Y-%m-%d %H:%M:%S",&local);
            ImGui::Text("%s  X %.1f Y %.1f Z %.1f  [次元%d]",
                date,row.x,row.y,row.z,row.dimension);
        }
    }
}

void drawExperimentalFeaturesPage(RuntimeConfig& config, bool& changed, int& selected) {
    if (ImGui::Button("< 機能一覧へ戻る")) {
        selected = -1;
        return;
    }
    ImGui::Separator();
    ImGui::TextUnformatted("実験的機能");
    ImGui::TextColored({1.0f, 0.72f, 0.28f, 1.0f}, "非推奨・試験的（動作保証なし）");
    ImGui::TextWrapped(
        "未完成または実機で未確認の機能を、通常の機能一覧・検索・お気に入りから分離してここにまとめています。"
        "これらは削除されておらず、保存済みの設定とキー割当も保持されています。");
    ImGui::Spacing();
    bool optIn = config.experimentalFeaturesEnabled;
    if (ImGui::Checkbox("実験的機能を有効にする（自己責任）", &optIn)) {
        config.experimentalFeaturesEnabled = optIn;
        changed = true;
    }
    ImGui::TextDisabled(
        "初期値はOFFです。以前のバージョンで保存されたONも、ここを有効にするまで実行されません。"
        "OFFに戻すと即座に実行が止まり、保存値はそのまま残ります。");
    ImGui::SeparatorText("隔離された機能");
    for (std::size_t i = 0; i < kFeatureCardCount; ++i) {
        if (!experimentalCard(i)) continue;
        bool* saved = cardEnabledField(config, i);
        if (!saved) continue;
        bool const effective = config.experimentalFeaturesEnabled && *saved;
        ImGui::PushID(static_cast<int>(i));
        ImGui::BeginChild("##experimental_card", {0.0f, 0.0f},
            ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_Text),
            "%s", featureDisplayName(cardNameFor(i)));
        ImGui::TextDisabled("%s", cardDescriptionFor(i));
        ImGui::Text("保存値: %s / 実行状態: %s", *saved ? "ON" : "OFF",
            effective ? "有効" : (config.experimentalFeaturesEnabled ? "無効" : "無効（要・実験的機能の有効化）"));
        char const* note = "実機での動作は未検証です。";
        if (i < cards.size()) {
            switch (cards[i].feature) {
            case Feature::AngleSnap:
                note = "実機の視点回転・スナップは未検証です。";
                break;
            case Feature::AccurateBlockPlacement:
                note = "26.60のABI制約により、実設置は未検証のままです。";
                break;
            case Feature::FastRightClick:
                note = "実機の使用・取引成立は未検証です。";
                break;
            case Feature::FastLeftClick:
                note = "通常の採掘への影響を含め、実機では未検証です。";
                break;
            default:
                break;
            }
        } else {
            note = "マルチプレイでの実機効果は未検証です。";
        }
        ImGui::TextDisabled("%s", note);
        if (ImGui::Button("設定を開く", {120.0f, 26.0f})) selected = static_cast<int>(i);
        ImGui::SameLine();
        ImGui::BeginDisabled(!config.experimentalFeaturesEnabled);
        bool enabled = *saved;
        if (ImGui::Button(enabled ? "ON (クリックでOFF)" : "OFF (クリックでON)", {180.0f, 26.0f})) {
            *saved = !*saved;
            changed = true;
        }
        ImGui::EndDisabled();
        ImGui::EndChild();
        ImGui::PopID();
        ImGui::Spacing();
    }
    ImGui::TextDisabled("通常の機能一覧・検索・お気に入りには表示されません。");
    ImGui::TextDisabled("ここでの変更は設定ファイルに保存され、次回起動時にも保持されます。");
}

void drawLegacyPraxis(void* context) noexcept {
    try {
        GuiContextScope contextScope(context);
        if (sharedFontRequired.load(std::memory_order_acquire) && !sharedLegacyUiFontReady(context)) return;
        // Host callbacks can run on the input thread; consume their intent only
        // here on the drawing thread. Internal pages keep their current route.
        if (openModuleListPending.exchange(false, std::memory_order_acq_rel)) {
            legacyGuiState.selected = -1;
        }

        auto& selected = legacyGuiState.selected; // negative values select pages; nonnegative values select utility details
        auto& categoryFilter = legacyGuiState.categoryFilter;
        auto& favoritesOnly = legacyGuiState.favoritesOnly;
        auto& search = legacyGuiState.search;
        // Old internal page ids remain accepted for in-memory navigation, but
        // the persistent left sidebar exposes only direct non-feature pages.
        // AppleSkin/TabTPS are part of HUD, death history is part of the map,
        // the camera/design placeholder duplicates feature cards, and profile
        // plus display settings share one page.
        switch (selected) {
        case -17: case -20: selected = -8; break;
        case -16: selected = -7; break;
        case -18: case -11: case -6: selected = -1; break;
        case -2: selected = -3; break;
        case -5: case -15: selected = -14; break;
        default: break;
        }
        if (selected != -19) cancelCommandKeysCapture();

        auto view=runtimeConfigView();
        auto config=std::move(view.config);auto revision=view.revision;
        LegacyUiScope legacyScope(config.guiStyle.fontSize);
        std::uint32_t bindingEdits{};
        GuiStyleOptions canonical{};
        canonical.fontFamily = config.guiStyle.fontFamily;
        applyPraxisStyle(canonical);
        bool changed = false;

        auto const display = ImGui::GetIO().DisplaySize;
        float const maxWidth = std::max(160.0f, display.x - 24.0f);
        float const maxHeight = std::max(140.0f, display.y - 24.0f);
        float const minWidth = std::min(720.0f, maxWidth);
        float const minHeight = std::min(440.0f, maxHeight);
        ImGui::SetNextWindowSize({
            std::clamp(display.x * canonical.widthRatio, minWidth, maxWidth),
            std::clamp(display.y * canonical.heightRatio, minHeight, maxHeight)
        }, ImGuiCond_Appearing);
        if (display.x > 0.0f && display.y > 0.0f) {
            ImGui::SetNextWindowSizeConstraints(
                {std::min(540.0f, maxWidth), std::min(360.0f, maxHeight)},
                {maxWidth, maxHeight});
            ImGui::SetNextWindowPos(
                {display.x * 0.5f, display.y * 0.5f},
                ImGuiCond_Appearing,
                {0.5f, 0.5f});
        }
        ImGui::SetNextWindowBgAlpha(canonical.backgroundOpacity);

        if (!ImGui::Begin(
                "Praxis Client###praxis_client",
                nullptr,
                ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar)) {
            ImGui::End();
            return;
        }

        auto pageButton = [&](int page, char const* label) {
            bool const active = page == -1 ? (selected == -1 || selected >= 0) : page == -8 ? (selected == -8 || selected == -9) : selected == page;
            ImGui::PushStyleColor(ImGuiCol_Button, active
                ? ImGui::GetStyleColorVec4(ImGuiCol_HeaderActive)
                : ImGui::GetStyleColorVec4(ImGuiCol_ChildBg));
            if (ImGui::Button(label, {-1.0f, std::max(31.0f, ImGui::GetFrameHeight())})) selected = page;
            ImGui::PopStyleColor();
            if (active) {
                auto a=ImGui::GetItemRectMin(),b=ImGui::GetItemRectMax();
                // A three-pixel accent rail provides an unobtrusive selection cue.
                ImGui::GetWindowDrawList()->AddRectFilled(
                    {a.x+2,a.y+5},{a.x+5,b.y-5},
                    ImGui::GetColorU32(ImGuiCol_CheckMark),2.0f);
            }
        };
        auto categoryLabel = [](int category) {
            switch(category){
            case 0:return "視界・描画";
            case 1:return "情報表示";
            case 2:return "移動・視点";
            case 3:return "建築・回路";
            case 4:return "持ち物・道具";
            default:return "その他";
            }
        };
        float longestPageLabel{};
        for (char const* label : {"機能一覧", "HUD", "実験的機能", "コマンドキー",
                                  "リソパ", "ブロック比較", "地図",
                                  "キー割当", "設定", "情報"})
            longestPageLabel = std::max(longestPageLabel, ImGui::CalcTextSize(label).x);
        auto const& style = ImGui::GetStyle();
        float const labelWidth = longestPageLabel + 2 * style.FramePadding.x
            + 2 * style.WindowPadding.x;
        // Keep the persistent navigation narrow enough that the 480px
        // verification viewport still has a usable content column.
        float const sidebarWidth = std::clamp(
            std::max(labelWidth, ImGui::GetContentRegionAvail().x * 0.21f),
            128.0f, std::max(176.0f, std::min(labelWidth, ImGui::GetContentRegionAvail().x * 0.43f)));
        ImGui::BeginChild("##praxis_sidebar", {sidebarWidth, 0.0f}, ImGuiChildFlags_Borders);
        ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark),"PRAXIS");
        ImGui::SameLine();ImGui::TextDisabled("CLIENT");
        ImGui::Separator();
        ImGui::TextDisabled("メイン");
        pageButton(-1, "機能一覧");
        ImGui::SeparatorText("機能以外");
        // Direct destinations: no intermediate top tab layer and no placeholder
        // pages for features that already have their own card.
        pageButton(-8, "HUD");
        pageButton(-4, "キー割当");
        pageButton(-19, "コマンドキー");
        pageButton(-12, "リソパ");
        pageButton(-13, "ブロック比較");
        pageButton(-7, "地図");
        pageButton(-21, "実験的機能");
        pageButton(-3, "設定");
        pageButton(-14, "情報");
        ImGui::EndChild();

        ImGui::SameLine();
        int const renderedPage=selected;
        auto const scrollIndex=static_cast<std::size_t>(std::clamp(renderedPage+32,0,127));
        bool const pageChanged=legacyGuiState.renderedPage!=renderedPage;
        // Restore again after measuring the incoming page; don't overwrite
        // saved scroll with the first frame's outgoing content height clamp.
        if(pageChanged||legacyGuiState.pageScrollRestorePending)ImGui::SetNextWindowScroll({0.f,legacyGuiState.pageScroll[scrollIndex]});
        legacyGuiState.pageScrollRestorePending=pageChanged;
        ImGui::BeginChild("##praxis_content", {0.0f, 0.0f});
        legacyGuiState.renderedPage=renderedPage;
        if (selected == -12) {
            drawResourcePackPage();
        } else if (selected == -14) {
            ImGui::TextUnformatted("情報");
            ImGui::SeparatorText("Praxis Client");
            disabledTextWrapped("Minecraft Bedrock 1.26.60.05 / LeviLamina 26.60.8");
            ImGui::TextWrapped("Praxisの便利機能を設定する画面です。F10で開閉します。");
            ImGui::SeparatorText("互換性");
            bool const lamiumLoaded=GetModuleHandleW(L"Lamium.dll")!=nullptr;
            ImGui::TextUnformatted("Lamium");
            ImGui::SameLine();
            ImGui::TextColored(lamiumLoaded?ImVec4{.34f,.84f,.55f,1.f}:ImVec4{.68f,.70f,.74f,1.f},
                "%s",lamiumLoaded?"検出":"未検出");
            unsigned activeOverlaps=0;
            for(auto feature:lamiumOverlapCandidates) {
                auto* enabled=enabledField(config,feature);
                if(enabled&&*enabled)++activeOverlaps;
            }
            ImGui::TextDisabled("Praxisの重複候補: %u 件",activeOverlaps);
            if(lamiumLoaded&&activeOverlaps&&ImGui::Button("Praxisの重複機能をOFF")) {
                for(auto feature:lamiumOverlapCandidates) {
                    auto* enabled=enabledField(config,feature);
                    if(enabled&&mayDisablePraxisOverlap(lamiumLoaded,feature,*enabled)) {
                        *enabled=false;changed=true;
                    }
                }
            }
            if (ImGui::CollapsingHeader("診断と未公開の値")) {
                auto sample=informationSnapshot();
                auto const options=config.informationOptions.debugScreen;
                if(!sample->valid) {
                    ImGui::TextDisabled("ワールド内で情報を収集します。");
                } else {
                    auto lines=debugScreenLines(sample->debug,options);
                    if(lines.empty())ImGui::TextDisabled("表示する診断項目がありません。");
                    for(auto const& line:lines)ImGui::TextUnformatted(line.c_str());
                }
                ImGui::TextWrapped("サーバーのヒープ量・チャンク数・正確なMSPT/TPSはクライアントSDKでは取得できません。「観測」と表示された値は、クライアントが受信したサーバーティックIDの実時間差分です。");
                ImGui::TextDisabled("署名走査・オフセット解析・メモリスキャンは行いません。");
                ImGui::TextDisabled("デバッグHUDの表示項目は「機能」→DebugScreenで設定します。");
            }
        } else if (selected == -13) {
            ImGui::TextUnformatted("ブロック比較");
            ImGui::SeparatorText("状態");
            auto& inspector=config.informationOptions.inspector;
            if(!inspector.blockState) {
                if(ImGui::Button("比較機能をON")) {
                    inspector.blockState=true;changed=true;
                }
            }
            auto const generation=worldGeneration.load();
            auto& reference=legacyGuiState.pinnedBlock;
            if(reference&&reference->generation!=generation)reference.reset();
            auto current=blockOnMenuOpen.load();
            if(current&&current->generation!=generation)current.reset();
            auto shortLabel=[](BlockStateSample const* sample) {
                if(!sample)return std::string("未取得");
                std::string name=sample->label.substr(0,sample->label.find(" @ "));
                if(name.starts_with("minecraft:"))name.erase(0,10);
                return name;
            };
            auto const currentName=shortLabel(current.get());
            auto const referenceName=shortLabel(reference?&*reference:nullptr);
            ImGui::TextDisabled("対象");
            ImGui::SameLine(88.f);
            ImGui::TextWrapped("%s",currentName.c_str());
            if(ImGui::IsItemHovered()&&current)ImGui::SetTooltip("%s",current->label.c_str());
            ImGui::TextDisabled("基準");
            ImGui::SameLine(88.f);
            ImGui::TextWrapped("%s",referenceName.c_str());
            if(ImGui::IsItemHovered()&&reference)ImGui::SetTooltip("%s",reference->label.c_str());
            ImGui::Separator();
            if(reference) {
                auto const result=compareBlockStates(&*reference,current.get());
                if(result==BlockStateComparison::Same)
                    ImGui::TextColored({0.3f,0.9f,0.5f,1.0f},"比較結果: 一致");
                else if(result==BlockStateComparison::Different)
                    ImGui::TextColored({1.0f,0.65f,0.25f,1.0f},"比較結果: 異なる");
                else ImGui::TextDisabled("比較結果: 対象なし");
            } else ImGui::TextDisabled("まだ基準を保存していません。");
            ImGui::Spacing();
            if(current&&ImGui::Button("このブロックを基準にする"))reference=*current;
            if(reference) {
                if(current&&ImGui::GetContentRegionAvail().x>130.f)ImGui::SameLine();
                if(ImGui::Button("基準を消去"))reference.reset();
            }
            ImGui::TextDisabled("対象の更新: F10を閉じて開き直す");
        } else if (selected == -19) {
            drawCommandKeysPage(config, changed);
        } else if (selected == -3) {
            ImGui::TextUnformatted("設定");
            ImGui::SeparatorText("プロファイルと保存");
            drawProfiles(config,changed,revision,bindingEdits);
            ImGui::SeparatorText("表示");
            auto family = static_cast<LegacyUiFontFamily>(std::clamp(config.guiStyle.fontFamily, 0, 2));
            char const* preview = legacyUiFontDisplayName(family);
            ImGui::SetNextItemWidth(std::min(360.0f, ImGui::GetContentRegionAvail().x));
            if (ImGui::BeginCombo("UIフォント", preview)) {
                for (int value = 0; value < 3; ++value) {
                    auto candidate = static_cast<LegacyUiFontFamily>(value);
                    bool const current = candidate == family;
                    if (ImGui::Selectable(legacyUiFontDisplayName(candidate), current)) {
                        config.guiStyle.fontFamily = value;
                        changed = true;
                    }
                    if (current) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            ImGui::SetNextItemWidth(std::max(1.0f, std::min(240.0f, ImGui::GetContentRegionAvail().x - 110.0f)));
            changed |= ImGui::SliderFloat("文字サイズ##praxis_font_size", &config.guiStyle.fontSize, 12.0f, 24.0f, "%.0f px");
            if (ImGui::Button("初期サイズに戻す")) { config.guiStyle.fontSize = 18.0f; changed = true; }
            ImGui::PushStyleColor(ImGuiCol_Text,{1.f,.72f,.28f,1.f});
            ImGui::TextWrapped("フォント変更は次回起動時に反映されます。");ImGui::PopStyleColor();
            ImGui::TextWrapped("表示確認: Praxis Client / 日本語テスト / ABC xyz / 0123456789 / !?#");
            ImGui::SeparatorText("Minecraft UI");
            changed |= ImGui::Checkbox("旧サーバー画面（BDS優先）",&config.guiStyle.legacyPlayScreen);
            ImGui::PushStyleColor(ImGuiCol_Text,{1.f,.72f,.28f,1.f});
            ImGui::TextWrapped("警告: Minecraft本体のHBUIファイルを変更します。検証済みの元ファイルと変更後ファイル以外は拒否し、設定のディスク保存完了後に専用ワーカーがアトミックに更新します。");
            ImGui::PopStyleColor();
            ImGui::TextWrapped("26.60.05 専用。旧Ore UIのサーバー一覧に戻し、追加サーバーを上に表示します。反映にはMinecraftの再起動が必要です。");
            auto const legacyStatus=runtimeLegacyOreUiStatus();
            auto const stateText=[](LegacyOreUiFileState state)->char const* {
                switch(state) {
                case LegacyOreUiFileState::Unknown:return "不明";
                case LegacyOreUiFileState::Missing:return "欠落";
                case LegacyOreUiFileState::Original:return "検証済みの元ファイル";
                case LegacyOreUiFileState::Patched:return "検証済みの変更後ファイル";
                case LegacyOreUiFileState::Unsupported:return "未対応の内容（変更拒否）";
                case LegacyOreUiFileState::ReadError:return "読込エラー（変更拒否）";
                case LegacyOreUiFileState::TooLarge:return "サイズ超過（変更拒否）";
                }
                return "不明";
            };
            ImGui::TextWrapped("実ファイル状態: %s",stateText(legacyStatus.actual));
            ImGui::TextWrapped("要求revision: %llu%s",static_cast<unsigned long long>(legacyStatus.revision),
                legacyStatus.restartPending?" / 再起動待ち":"");
            ImGui::TextWrapped("%s",legacyStatus.message.c_str());
            if(!legacyStatus.actualSha256.empty())
                ImGui::TextDisabled("実ファイル SHA-256: %s",legacyStatus.actualSha256.c_str());
            if(legacyStatus.recoveryRecordFailed)
                ImGui::TextWrapped("復元記録の書込みに失敗しました。記録が古いか存在しない可能性があります。");
            else if(legacyStatus.restoreFailed&&!legacyStatus.recoveryRecordPath.empty())
                ImGui::TextWrapped("復元記録: %s",legacyStatus.recoveryRecordPath.string().c_str());
            if(legacyStatus.phase==LegacyOreUiApplyPhase::Failed||legacyStatus.restoreFailed) {
                if(ImGui::Button("HBUI適用を再試行"))(void)retryLegacyOreUiApplication();
            }
            ImGui::SeparatorText("グローバルキー割当");
            ImGui::TextWrapped("機能のON/OFF、カメラ、所持品操作、地図などの実行キーは「キー割当」でまとめて変更できます。");
            if (ImGui::Button("キー割当を開く")) selected = -4;
        } else if (selected == -8) {
            drawHudSettings(config, changed, selected);
        } else if(selected==-9) {
            if(ImGui::Button("< HUD設定へ戻る"))selected=-8;
            drawHudLayoutEditor(config,changed,hudLayoutTargetRequest,
                [&](RuntimeConfig const& next) {
                    if(!updateRuntimeConfigIfRevision(next,revision,bindingEdits))
                        return HudLayoutSaveResult::Rejected;
                    return flushRuntimeConfigAndWait(revision+1,2000) ? HudLayoutSaveResult::Saved
                        : HudLayoutSaveResult::MemoryOnly;
                },{revision,view.profileGeneration},[]{
                    auto const current=runtimeConfigView();
                    return HudDraftOwner{current.revision,current.profileGeneration};
                });
            hudLayoutTargetRequest=-1;
        } else if (selected == -21) {
            drawExperimentalFeaturesPage(config, changed, selected);
        } else if (selected == -4) {
            drawUnifiedHotkeys(config,changed,bindingEdits,[&]{
                return updateRuntimeConfigIfRevision(config,revision,bindingEdits);
            });
        } else if (selected == -7) {
            ImGui::TextUnformatted("地図");
            ImGui::Separator();
            drawMapSettings();
            ImGui::SeparatorText("死亡履歴");
            drawDeathHistorySection();
        } else if (selected == -1) {
#ifdef PRAXIS_GUI_HEADLESS_TEST
            moduleRowTestProbes.clear();
#endif
            unsigned onCount=0,totalCount=0;
            std::array<unsigned,6> counts{};
            for(std::size_t i=0;i<kFeatureCardCount;++i){
                if(i<cards.size()&&hiddenPlacementCard(cards[i].feature))continue;
                if(experimentalCard(i))continue;
                ++totalCount;++counts[0];auto cat=cardCategoryFor(i);if(cat>=0&&cat<5)++counts[cat+1];
                if(auto* enabled=cardEnabledField(config,i);enabled&&*enabled)++onCount;
            }
            bool filtersChanged=false;
            auto const font=ImGui::GetFontSize();auto const& style=ImGui::GetStyle();
            auto const clearWidth=ImGui::CalcTextSize("解除").x+style.FramePadding.x*2;
            auto const headerWidth=ImGui::GetContentRegionAvail().x;
            bool const hasFilter=search[0]||categoryFilter>=0||favoritesOnly||legacyGuiState.moduleStateFilter!=0;
            ImGui::SetNextItemWidth(std::max(1.f,headerWidth-clearWidth-style.ItemSpacing.x));
            filtersChanged|=ImGui::InputTextWithHint("##module_search","機能名・用途を検索",search,sizeof(search));
            ImGui::SameLine();ImGui::BeginDisabled(!hasFilter);
            if(ImGui::Button("解除##module_filters",{clearWidth,0})){search[0]=0;categoryFilter=-1;favoritesOnly=false;legacyGuiState.moduleStateFilter=0;filtersChanged=true;}
            ImGui::EndDisabled();
            // Only two filter controls. Every former state/favorite combination
            // remains reachable, but there are no redundant filter bars.
            bool const inlineFilters=headerWidth>=font*25.f;
            auto const filterWidth=inlineFilters?(headerWidth-style.ItemSpacing.x)*.5f:headerWidth;
            ImGui::SetNextItemWidth(std::max(1.f,filterWidth));
            auto categoryPreview=categoryFilter<0?std::string("分類：すべて"):std::string("分類：")+categoryLabel(categoryFilter);
            if(ImGui::BeginCombo("##module_category",categoryPreview.c_str())){
                for(int j=0;j<6;++j){
                    if(j&&counts[j]==0)continue;
                    auto label=std::string(j?categoryLabel(j-1):"すべて")+" ("+std::to_string(counts[j])+")###category"+std::to_string(j);
                    if(ImGui::Selectable(label.c_str(),categoryFilter==j-1)){categoryFilter=j-1;filtersChanged=true;}
                    if(categoryFilter==j-1)ImGui::SetItemDefaultFocus();
                }ImGui::EndCombo();
            }
            if(inlineFilters)ImGui::SameLine();
            int viewMode=legacyGuiState.moduleStateFilter+(favoritesOnly?3:0);
            constexpr char const* views[]{"表示：すべて","表示：ONのみ","表示：OFFのみ","表示：お気に入り","お気に入り（ON）","お気に入り（OFF）"};
            ImGui::SetNextItemWidth(std::max(1.f,ImGui::GetContentRegionAvail().x));
            if(ImGui::Combo("##module_state",&viewMode,views,6)){
                favoritesOnly=viewMode>=3;legacyGuiState.moduleStateFilter=viewMode%3;filtersChanged=true;
            }
            std::vector<std::size_t> filtered;
            for (std::size_t i = 0; i < kFeatureCardCount; ++i) {
                if (i < cards.size() && hiddenPlacementCard(cards[i].feature)) continue;
                if (experimentalCard(i)) continue; // explicit experimental page only
                int const category = cardCategoryFor(i);
                bool const favorite = (config.favoriteModules & (1u << favoriteBitForCard(i))) != 0;
                if (categoryFilter >= 0 && category != categoryFilter) continue;
                if (favoritesOnly && !favorite) continue;
                auto const* enabled=cardEnabledField(config,i);
                if(legacyGuiState.moduleStateFilter==1&&(!enabled||!*enabled))continue;
                if(legacyGuiState.moduleStateFilter==2&&(!enabled||*enabled))continue;
                if (!matches(cardNameFor(i), cardDescriptionFor(i), search)
                    && !matches(featureDisplayName(cardNameFor(i)), cardDescriptionFor(i), search)) continue;
                filtered.push_back(i);
            }
            std::stable_sort(filtered.begin(), filtered.end(), [&](std::size_t a, std::size_t b) {
                bool const af = (config.favoriteModules & (1u << favoriteBitForCard(a))) != 0;
                bool const bf = (config.favoriteModules & (1u << favoriteBitForCard(b))) != 0;
                if (af != bf) return af > bf;
                if(!af&&cardCategoryFor(a)!=cardCategoryFor(b))return cardCategoryFor(a)<cardCategoryFor(b);
                return std::string_view(cardNameFor(a)) < std::string_view(cardNameFor(b));
            });
            ImGui::TextDisabled("%zu / %u 件  |  %u ON",filtered.size(),totalCount,onCount);
            auto const modeLabel=legacyGuiState.moduleDescriptions?"簡易表示":"説明を表示";
            auto const modeWidth=ImGui::CalcTextSize(modeLabel).x+style.FramePadding.x*2;
            if(ImGui::GetItemRectMax().x+style.ItemSpacing.x+modeWidth<=ImGui::GetWindowPos().x+ImGui::GetWindowContentRegionMax().x)ImGui::SameLine();
            if(ImGui::SmallButton(modeLabel))legacyGuiState.moduleDescriptions=!legacyGuiState.moduleDescriptions;
            if(ImGui::IsItemHovered())ImGui::SetTooltip("機能の短い説明を表示・非表示");
            ImGui::Separator();
            if(ImGui::SmallButton("実験的機能（非推奨）を開く"))selected=-21;
            if(filtered.empty())disabledTextWrapped("条件に一致する機能はありません。");
            else{
                if(filtersChanged)ImGui::SetNextWindowScroll({0,0});
                ImGui::BeginChild("##module_cards",{0,0});
                bool first=true,wasFavorite=false;int previousCategory=-1;
                for(auto i:filtered){
                    bool const favorite=(config.favoriteModules&(1u<<favoriteBitForCard(i)))!=0;
                    auto const cat=cardCategoryFor(i);
                    if(first||favorite!=wasFavorite||(!favorite&&cat!=previousCategory)){
                        if(!favoritesOnly&&(favorite||categoryFilter<0))ImGui::SeparatorText(favorite?"お気に入り":categoryLabel(cat));
                    }
                    first=false;wasFavorite=favorite;previousCategory=cat;
                    ImGui::PushID(static_cast<int>(i));
                    ImGui::BeginChild("##module_card",{0,0},ImGuiChildFlags_AutoResizeY|ImGuiChildFlags_AlwaysAutoResize,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
                    auto const h=ImGui::GetFrameHeight();auto const& st=ImGui::GetStyle();
                    auto const toggleWidth=std::max(h*1.6f,ImGui::CalcTextSize("OFF").x+st.FramePadding.x*2);
                    auto const actionWidth=toggleWidth+std::max(30.f,h)+st.ItemSpacing.x+st.CellPadding.x*2;
                    auto const wide=ImGui::GetContentRegionAvail().x>=actionWidth+font*7.f;
#ifdef PRAXIS_GUI_HEADLESS_TEST
                    ModuleRowTestProbe probe{};probe.card=i;
#endif
                    auto actions=[&]{
                        auto* enabled=cardEnabledField(config,i);bool const on=enabled&&*enabled;
                        if(on)ImGui::PushStyleColor(ImGuiCol_Button,ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
                        ImGui::BeginDisabled(!enabled);
                        if(ImGui::Button(on?"ON###toggle":"OFF###toggle",{toggleWidth,h})&&enabled){*enabled=!*enabled;changed=true;}
                        ImGui::EndDisabled();if(on)ImGui::PopStyleColor();
#ifdef PRAXIS_GUI_HEADLESS_TEST
                        probe.toggle=ImGui::GetItemID();probe.toggleMin=ImGui::GetItemRectMin();probe.toggleMax=ImGui::GetItemRectMax();
#endif
                        if(ImGui::IsItemHovered())ImGui::SetTooltip(on?"クリックでOFF":"クリックでON");
                        ImGui::SameLine();if(drawCardIcon("##favorite",true,favorite)){config.favoriteModules^=(1u<<favoriteBitForCard(i));changed=true;}
#ifdef PRAXIS_GUI_HEADLESS_TEST
                        probe.favorite=ImGui::GetItemID();
#endif
                        if(ImGui::IsItemHovered())ImGui::SetTooltip(favorite?"お気に入りから外す":"お気に入りに追加");
                    };
                    auto info=[&]{
                        auto const name=featureDisplayName(cardNameFor(i));
                        auto const w=std::max(1.f,ImGui::GetContentRegionAvail().x);
                        auto const inset=std::min(font*.35f,w*.05f);
                        auto const textWidth=std::max(1.f,w-font*1.25f-inset*2.f);
                        auto const ts=ImGui::CalcTextSize(name,nullptr,false,textWidth);
                        auto const description=cardDescriptionFor(i);
                        auto const descriptionHeight=legacyGuiState.moduleDescriptions?ImGui::CalcTextSize(description,nullptr,false,textWidth).y:0.f;
                        auto const bodyHeight=ts.y+(descriptionHeight>0?descriptionHeight+st.ItemInnerSpacing.y:0.f);
                        auto const height=std::max(h+2.f,bodyHeight+st.FramePadding.y*2.f);
                        auto const pos=ImGui::GetCursorScreenPos();
                        // Name, explanation and arrow are ONE full-height hit target.
                        if(ImGui::Selectable("##module_open",false,ImGuiSelectableFlags_None,{w,height}))selected=static_cast<int>(i);
#ifdef PRAXIS_GUI_HEADLESS_TEST
                        probe.detail=ImGui::GetItemID();probe.detailMin=ImGui::GetItemRectMin();probe.detailMax=ImGui::GetItemRectMax();
#endif
                        auto* draw=ImGui::GetWindowDrawList();auto const y=pos.y+(height-bodyHeight)*.5f;
                        draw->AddText(ImGui::GetFont(),font,{pos.x+inset,y},ImGui::GetColorU32(ImGuiCol_Text),name,nullptr,textWidth);
                        if(descriptionHeight>0)draw->AddText(ImGui::GetFont(),font,{pos.x+inset,y+ts.y+st.ItemInnerSpacing.y},ImGui::GetColorU32(ImGuiCol_TextDisabled),description,nullptr,textWidth);
                        auto const cx=pos.x+w-font*.55f,cy=pos.y+height*.5f,r=font*.18f;
                        auto const arrowColor=ImGui::GetColorU32(ImGui::IsItemHovered()||ImGui::IsItemFocused()?ImGuiCol_Text:ImGuiCol_TextDisabled);
                        draw->AddLine({cx-r,cy-r},{cx+r,cy},arrowColor,1.5f);draw->AddLine({cx+r,cy},{cx-r,cy+r},arrowColor,1.5f);
                        if(ImGui::IsItemHovered()){ImGui::BeginTooltip();ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+font*25.f);ImGui::TextUnformatted(name);ImGui::TextWrapped("%s",description);ImGui::Separator();ImGui::TextUnformatted("クリックして詳細設定");ImGui::PopTextWrapPos();ImGui::EndTooltip();}
                    };
                    if(wide&&ImGui::BeginTable("##row",2,ImGuiTableFlags_SizingStretchProp|ImGuiTableFlags_NoPadOuterX)){
                        ImGui::TableSetupColumn("##info",ImGuiTableColumnFlags_WidthStretch);
                        ImGui::TableSetupColumn("##actions",ImGuiTableColumnFlags_WidthFixed,actionWidth);
                        ImGui::TableNextRow();ImGui::TableSetColumnIndex(0);info();ImGui::TableSetColumnIndex(1);actions();ImGui::EndTable();
                    }else{info();actions();}
#ifdef PRAXIS_GUI_HEADLESS_TEST
                    moduleRowTestProbes.push_back(probe);
#endif
                    ImGui::EndChild();ImGui::PopID();ImGui::Separator();
                }
                ImGui::EndChild();
            }
        } else if (selected >= 0 && selected < static_cast<int>(kFeatureCardCount)
                   && (isStandaloneCard(static_cast<std::size_t>(selected))
                       || !hiddenPlacementCard(cards[static_cast<std::size_t>(selected)].feature))) {
            std::size_t const cardIndex = static_cast<std::size_t>(selected);
            bool const standalone = isStandaloneCard(cardIndex);
            bool const quarantined = experimentalCard(cardIndex);
            if (quarantined && !config.experimentalFeaturesEnabled) {
                // A stale in-memory route (for example from before a settings
                // reload) must not expose a quarantined page without opt-in.
                selected = -21;
                ImGui::TextDisabled("実験的機能が無効なため、実験的機能ページへ移動します。");
            } else if (ImGui::Button(
                           quarantined ? "< 実験的機能へ戻る" : "< 機能一覧へ戻る")) {
                selected = quarantined ? -21 : -1;
            } else {
                ImGui::SameLine();
                ImGui::TextDisabled("%s", categoryLabel(cardCategoryFor(cardIndex)));
                ImGui::Separator();
                if (quarantined) {
                    ImGui::TextColored({1.0f, 0.72f, 0.28f, 1.0f},
                        "実験的機能（非推奨・試験的） — 実機での動作は未検証です。");
                    ImGui::TextWrapped(
                        "この機能は通常の一覧・検索から分離されています。設定とキー割当は保持されますが、"
                        "実験的機能を有効にするまで実行されません。");
                    ImGui::Separator();
                }
                ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark),
                    "%s",featureDisplayName(cardNameFor(cardIndex)));
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::TextWrapped("%s", cardDescriptionFor(cardIndex));
                ImGui::PopStyleColor();
                ImGui::Spacing();

                bool* enabled = cardEnabledField(config, cardIndex);
                bool const isEnabled = enabled && *enabled;
                auto const available=std::max(1.f,ImGui::GetContentRegionAvail().x);
                auto const toggleWidth=std::min(available,190.f);
                auto const favoriteWidth=std::min(available,150.f);
                bool const sharedControlRow=available>=toggleWidth+ImGui::GetStyle().ItemSpacing.x+favoriteWidth;
                if (isEnabled) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
                if (ImGui::Button(
                        isEnabled ? "ON (クリックでOFF)" : "OFF (クリックでON)",
                        {toggleWidth,std::max(34.f,ImGui::GetFrameHeight())})) {
                    if (enabled) {
                        *enabled = !*enabled;
                        changed = true;
                    }
                }
                if (isEnabled) ImGui::PopStyleColor();

                if (!quarantined) {
                    if (sharedControlRow) ImGui::SameLine();
                    bool const favorite = (config.favoriteModules & (1u << favoriteBitForCard(cardIndex))) != 0;
                    if (ImGui::Button(
                            favorite ? "お気に入り済み" : "お気に入りに追加",
                            {favoriteWidth,std::max(34.f,ImGui::GetFrameHeight())})) {
                        config.favoriteModules ^= (1u << favoriteBitForCard(cardIndex));
                        changed = true;
                    }
                }

                ImGui::SeparatorText("機能設定");
                if (standalone) drawStandaloneCardDetails(config, cardIndex, changed);
                else drawDetails(config, cards[cardIndex].feature, changed);
                // Key assignments have a single owner: the dedicated hotkey
                // page. The detail page below only reports the stored chord.
                if (!standalone)
                    drawFeatureKeyBinding(config, static_cast<unsigned>(cards[cardIndex].feature), changed, bindingEdits);
                else
                    drawStandaloneKeyBinding(config,
                        cardIndex == kMiniHudCard ? standaloneToggleGroupMiniHud
                                                  : standaloneToggleGroupFastBlock,
                        cardIndex == kMiniHudCard ? "ミニHUD形状 表示/非表示" : "高速ブロック設置 ON/OFF",
                        changed, bindingEdits);
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
                hotkeyControllessPageProbes.clear();
                HotkeyControllessPageProbe pageProbe{};
                pageProbe.kind=standalone?1:0;
                pageProbe.feature=standalone?0u:static_cast<unsigned>(cards[cardIndex].feature);
                pageProbe.group=standalone?(cardIndex==kMiniHudCard?standaloneToggleGroupMiniHud:standaloneToggleGroupFastBlock):0;
                pageProbe.readOnlyShown=!standalone&&!featureBindingProbes.empty();
                hotkeyControllessPageProbes.push_back(pageProbe);
#endif
                if(ImGui::CollapsingHeader("使い方")) {
                    if (quarantined)
                        ImGui::TextWrapped("「機能」の最下部にある「実験的機能（非推奨）」から設定とON/OFFを管理します。");
                    else if (standalone && cardIndex == kMiniHudCard)
                        ImGui::TextWrapped("「機能」の検索欄で MiniHUD / ミニHUD と入力すると、この独立した設定に直接たどり着けます。");
                    else if (standalone)
                        ImGui::TextWrapped("「機能」の検索欄で FastBlockPlacement / 高速ブロック設置 と入力すると、この独立した設定に直接たどり着けます。");
                    else if(cards[cardIndex].feature==Feature::Freelook||cards[cardIndex].feature==Feature::FreeCamera)
                        ImGui::TextWrapped("有効化してから「キー割当」でカメラ操作キーを設定します。");
                    else if(cards[cardIndex].feature==Feature::OffhandSwap)
                        ImGui::TextWrapped("有効化してから「キー割当」で実行キーを設定します。");
                    else
                        ImGui::TextWrapped("キー操作で切り替える場合は「キー割当」で設定できます。");
                }
            }
        }

        if(!pageChanged)legacyGuiState.pageScroll[scrollIndex]=ImGui::GetScrollY();
        // Key assignment is centralized on the dedicated page (selected == -4).
        // Feature detail pages only display the stored chords read-only.

        ImGui::EndChild();
        ImGui::End();

        if(changed&&!updateRuntimeConfigIfRevision(config,revision,bindingEdits))
            logGuiError("Praxis settings update rejected");
    } catch (...) { logGuiError("Praxis GUI drawing failed"); }
}


void drawPraxis(void* context) noexcept { drawLegacyPraxis(context); }

void onVisibility(bool visible) noexcept {
    notifyPraxisGuiVisibility(visible);
    Renderer::get().setGuiOpen(visible);
    if (!visible) flushRuntimeConfig();
    logGuiInfo(visible ? "LHolo bridge: F10 OPEN" : "LHolo bridge: F10 CLOSE");
}
bool hudNeeded() noexcept {
    bool const tabNeeded=tabtps::tabHudNeeded();
    if(!tabNeeded)tabtps::clearPanelSnapshots();
    return frameHudNeeded.load(std::memory_order_acquire)
        || shulkerPreviewNeeded()
        || informationHudNeeded()
        || blockInfoHudNeeded()
        || tabNeeded
        || effectHudNeeded()
        || debugHudNeeded()
        || foodHudNeeded()
        || mapHudNeeded();
}
void drawChunkHud(void* context) noexcept {
    ImGuiContext* const previousContext = ImGui::GetCurrentContext();
    try {
        ImGui::SetCurrentContext(static_cast<ImGuiContext*>(context));
        auto current = settings();
        if (!current->on(Feature::ChunkBorder) || !current->chunkBorder.showHud
            || !chunkHudPlayerSeen.load(std::memory_order_acquire)) {
            ImGui::SetCurrentContext(previousContext);
            return;
        }
        auto display=ImGui::GetIO().DisplaySize;
        auto sample=informationSnapshot();
        float lx=sample->logicalWidth/display.x,ly=sample->logicalHeight/display.y;
        std::array obstacles{paperDollBounds(lx,ly),durabilityHudBounds(),informationHudBounds()};
        auto const padding=ImGui::GetStyle().WindowPadding;
        std::array<std::string,5> chunkLines;
        char text[128];
        chunkLines[0]="チャンク境界";
        std::snprintf(text,sizeof(text),"表示距離: %d",current->chunkBorder.renderDistance);chunkLines[1]=text;
        std::snprintf(text,sizeof(text),"現在のチャンク: %d / %d",chunkHudX.load(),chunkHudZ.load());chunkLines[2]=text;
        std::snprintf(text,sizeof(text),"チャンク内: %d / %d",chunkHudInX.load(),chunkHudInZ.load());chunkLines[3]=text;
        std::snprintf(text,sizeof(text),"高さ: %d - %d",chunkHudY.load()-current->chunkBorder.heightBelow,chunkHudY.load()+current->chunkBorder.heightAbove);chunkLines[4]=text;
        auto const transform=informationOptions()->hudLayouts.panels[static_cast<unsigned>(HudId::Chunks)];
        float const chunkScale=transform.custom?transform.scale:1.f;
        unsigned count=current->chunkBorder.showYCoordinates?5:4;
        float width=0;for(unsigned i=0;i<count;++i)width=std::max(width,ImGui::CalcTextSize(chunkLines[i].c_str()).x*chunkScale);
        width+=2*padding.x;
        float height=count*ImGui::GetTextLineHeightWithSpacing()*chunkScale+2*padding.y;
        auto placement=placeHud(transformHud({10,300,width,height},transform,display.x,display.y),display.x,display.y,obstacles);
        ImGui::SetNextWindowPos({placement.x,placement.y},ImGuiCond_Always);
        ImGui::SetNextWindowSize({placement.width,placement.height},ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.4f);
        ImGui::Begin("Chunks##praxis_overlay", nullptr,
            ImGuiWindowFlags_NoDecoration
            | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs);
        ImGui::SetWindowFontScale(chunkScale);
        ImGui::TextColored({0.3f, 0.9f, 0.6f, 1.0f}, "%s",chunkLines[0].c_str());
        for(unsigned i=1;i<count;++i)ImGui::TextUnformatted(chunkLines[i].c_str());
        ImGui::End();
        ImGui::SetCurrentContext(previousContext);
    } catch (...) { ImGui::SetCurrentContext(previousContext); }
}

} // namespace

void drawPraxisContent(void* context) noexcept { drawPraxis(context); }

void notifyPraxisGuiVisibility(bool visible) noexcept {
    bool const previous = praxisMenuVisible.exchange(visible, std::memory_order_acq_rel);
    if (visible && !previous) {
        openModuleListPending.store(true, std::memory_order_release);
        auto recent=lastInspectedBlockSample();
        if(recent&&recentBlockStateSample(*recent,worldGeneration.load(),GetTickCount64()))
            blockOnMenuOpen.store(std::move(recent));
        else blockOnMenuOpen.store(nullptr);
    }
    if (!visible) {
        blockOnMenuOpen.store(nullptr);
        cancelUnifiedHotkeyCapture();
        cancelCommandKeysCapture();
    }
}
void drawChunkHudContent(void* context) noexcept {
    try {
        GuiContextScope contextScope(context);
        if (sharedFontRequired.load(std::memory_order_acquire) && !sharedLegacyUiFontReady(context)) {
            tabtps::clearPanelSnapshots();
            return;
        }
        LegacyUiScope legacyScope;
        if (informationHudNeeded()) drawInformationHud(context);
        if (blockInfoHudNeeded()) drawBlockInfoHud(context);
        tabtps::drawTabHud(context);
        if (effectHudNeeded()) drawEffectHud(context);
        if (debugHudNeeded()) drawDebugHud(context);
        // AppleSkin uses the game HUD texture renderer (AfterUIRenderEvent),
        // not a floating text ImGui window.
        drawChunkHud(context);
        if (shulkerPreviewNeeded()) drawShulkerPreviewContent(context);
        if (mapHudNeeded()) drawMapHud(context);
    } catch (...) { tabtps::clearPanelSnapshots();logGuiError("Praxis HUD drawing failed"); }
}
bool chunkHudNeeded() noexcept { return hudNeeded(); }

#ifndef PRAXIS_GUI_HEADLESS_TEST
bool lholoBridgeCompatible() noexcept {
    try {
        auto mod = ll::mod::ModManagerRegistry::getInstance().getMod("LHolo");
        if (!mod || mod->getType() != ll::mod::NativeModManagerName || !mod->isEnabled()) return false;
        auto provider = std::static_pointer_cast<ll::mod::NativeMod>(mod);
        if (!provider->getHandle()) return false;
        HMODULE module{};
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                reinterpret_cast<LPCWSTR>(provider->getHandle()), &module)) return false;
        bool const v2 = GetProcAddress(module, "lholo_register_companion_gui_v2")
            && GetProcAddress(module, "lholo_unregister_companion_gui_v2")
            && GetProcAddress(module, "lholo_companion_gui_registered_v2")
            && GetProcAddress(module, "lholo_close_companion_gui_v2")
            && GetProcAddress(module, "lholo_menu_input_captured_v2")
            && GetProcAddress(module, "lholo_set_companion_gui_font_initializer_v2")
            && GetProcAddress(module, "lholo_set_companion_gui_graphics_callbacks_v2");
        FreeLibrary(module);
        return v2;
    } catch (...) { return false; }
}
#endif

void quiesceBridgeReaders() noexcept {
    registeredFn.store(nullptr, std::memory_order_seq_cst);
    inputCapturedFn.store(nullptr, std::memory_order_seq_cst);
    closeFn.store(nullptr, std::memory_order_seq_cst);
    while (bridgeReaders.load(std::memory_order_seq_cst) != 0) Sleep(0);
}

void releaseLocalBridge() noexcept {
    cancelUnifiedHotkeyCapture();
    registered = false;
    bridgeOwner.store(nullptr, std::memory_order_release);
    closeFn.store(nullptr, std::memory_order_release);
    unregisterFn = nullptr;
    sharedFontRequired.store(false, std::memory_order_release);
    sharedInitializerAccepted.store(false, std::memory_order_release);
    clearLegacyUiFontMeasurement();
    Renderer::get().setGuiOpen(false);
    if (auto module = bridgeModule.exchange(nullptr, std::memory_order_acq_rel)) FreeLibrary(module);
}

#ifndef PRAXIS_GUI_HEADLESS_TEST
bool startLholoBridge() noexcept {
    if (!runtimeReady.load(std::memory_order_acquire)) return false;
    bridgeReaders.fetch_add(1, std::memory_order_seq_cst);
    auto checkRegistered = registeredFn.load(std::memory_order_seq_cst);
    auto owner = bridgeOwner.load(std::memory_order_acquire);
    bool const active = checkRegistered && owner && checkRegistered(owner);
    bridgeReaders.fetch_sub(1, std::memory_order_seq_cst);
    if (active && sharedInitializerAccepted.load(std::memory_order_acquire)) return true;
    if (GetTickCount64() < nextBridgeAttempt.load(std::memory_order_acquire)) return false;
    std::lock_guard lock(bridgeMutex);
    if (!runtimeReady.load(std::memory_order_acquire)) return false;
    auto const currentRegistration = registeredFn.load(std::memory_order_acquire);
    if (registered && currentRegistration && currentRegistration(bridgeOwner.load(std::memory_order_acquire))
        && sharedInitializerAccepted.load(std::memory_order_acquire))
        return true;
    if (registered) {
        auto const previousInputCaptured = inputCapturedFn.load(std::memory_order_acquire);
        auto const previousClose = closeFn.load(std::memory_order_seq_cst);
        quiesceBridgeReaders();
        if (!unregisterFn || !unregisterFn(bridgeOwner.load(std::memory_order_acquire))) {
            registeredFn.store(currentRegistration, std::memory_order_seq_cst);
            inputCapturedFn.store(previousInputCaptured, std::memory_order_seq_cst);
            closeFn.store(previousClose, std::memory_order_seq_cst);
            return false;
        }
        releaseLocalBridge();
    }
    auto const now = GetTickCount64();
    if (now < nextBridgeAttempt.load(std::memory_order_acquire)) return false;
    nextBridgeAttempt.store(now + 500, std::memory_order_release);
    auto mod = ll::mod::ModManagerRegistry::getInstance().getMod("LHolo");
    if (!mod || mod->getType() != ll::mod::NativeModManagerName || !mod->isEnabled()) return false;
    auto provider = std::static_pointer_cast<ll::mod::NativeMod>(mod);
    if (!provider->getHandle()) return false;
    HMODULE module{};
    owner = GetModuleHandleW(L"PraxisCompanion.dll");
    if (!owner || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCWSTR>(provider->getHandle()), &module)) return false;

    auto registerV2 = reinterpret_cast<RegisterV2Fn>(
        GetProcAddress(module, "lholo_register_companion_gui_v2"));
    auto unregisterV2 = reinterpret_cast<UnregisterFn>(
        GetProcAddress(module, "lholo_unregister_companion_gui_v2"));
    auto isRegisteredV2 = reinterpret_cast<RegisteredFn>(
        GetProcAddress(module, "lholo_companion_gui_registered_v2"));
    auto closeV2 = reinterpret_cast<CloseFn>(
        GetProcAddress(module, "lholo_close_companion_gui_v2"));
    auto inputCapturedV2 = reinterpret_cast<InputCapturedFn>(
        GetProcAddress(module, "lholo_menu_input_captured_v2"));
    auto setFontInitializer = reinterpret_cast<SetFontInitializerFn>(
        GetProcAddress(module, "lholo_set_companion_gui_font_initializer_v2"));
    auto setGraphicsCallbacks = reinterpret_cast<SetGraphicsCallbacksFn>(
        GetProcAddress(module, "lholo_set_companion_gui_graphics_callbacks_v2"));
    if (!registerV2 || !unregisterV2 || !isRegisteredV2 || !closeV2 || !inputCapturedV2
        || !setFontInitializer || !setGraphicsCallbacks) {
        logGuiError("LHolo bridge: shared Praxis font/graphics provider is unavailable");
        FreeLibrary(module);
        return false;
    }
    sharedFontRequired.store(true, std::memory_order_release);
    if (!registerV2(owner, VK_F10, drawPraxis, drawChunkHudContent, hudNeeded, onVisibility,
                    IMGUI_VERSION_NUM, sizeof(ImGuiIO), sizeof(ImGuiStyle), sizeof(ImDrawVert))) {
        sharedFontRequired.store(false, std::memory_order_release);
        FreeLibrary(module);
        return false;
    }
    if (!setFontInitializer(owner, initializeSharedLegacyUiFont)
        || !setGraphicsCallbacks(owner, prepareSharedMapGraphics, resetSharedMapGraphics)) {
        // Keep the module alive if the provider cannot drain the registration.
        if (!unregisterV2(owner)) {
            bridgeModule.store(module, std::memory_order_release);
            bridgeOwner.store(owner, std::memory_order_release);
            unregisterFn = unregisterV2;
            registeredFn.store(isRegisteredV2, std::memory_order_release);
            registered = true;
        } else {
            sharedFontRequired.store(false, std::memory_order_release);
            FreeLibrary(module);
        }
        logGuiError("LHolo bridge: Praxis font/graphics callback registration rejected");
        return false;
    }
    sharedInitializerAccepted.store(true, std::memory_order_release);
    bridgeModule.store(module, std::memory_order_release);
    bridgeOwner.store(owner, std::memory_order_release);
    unregisterFn = unregisterV2;
    closeFn.store(closeV2, std::memory_order_release);
    inputCapturedFn.store(inputCapturedV2, std::memory_order_release);
    registeredFn.store(isRegisteredV2, std::memory_order_release);
    registered = true;
    nextBridgeAttempt.store(0, std::memory_order_release);
    logGuiInfo("LHolo shared-context bridge v2 registered");
    return true;
}
#endif

bool stopLholoBridge() noexcept {
    std::lock_guard lock(bridgeMutex);
    if (!registered) return true;
    auto checkRegistered = registeredFn.load(std::memory_order_acquire);
    auto inputCaptured = inputCapturedFn.load(std::memory_order_acquire);
    auto close = closeFn.load(std::memory_order_seq_cst);
    quiesceBridgeReaders();
    bool const removed = unregisterFn && unregisterFn(bridgeOwner.load(std::memory_order_acquire));
    if (!removed) {
        registeredFn.store(checkRegistered, std::memory_order_seq_cst);
        inputCapturedFn.store(inputCaptured, std::memory_order_seq_cst);
        closeFn.store(close, std::memory_order_seq_cst);
    }
    if (!removed) return false;
    releaseLocalBridge();
    return true;
}

bool lholoBridgeInputCaptured() noexcept {
    if (Renderer::get().isGuiOpen()) return true;
    bridgeReaders.fetch_add(1, std::memory_order_seq_cst);
    auto fn = inputCapturedFn.load(std::memory_order_seq_cst);
    bool const captured = fn && fn();
    bridgeReaders.fetch_sub(1, std::memory_order_seq_cst);
    return captured;
}
bool lholoBridgeRegistered() noexcept {
    bridgeReaders.fetch_add(1, std::memory_order_seq_cst);
    auto fn = registeredFn.load(std::memory_order_seq_cst);
    auto owner = bridgeOwner.load(std::memory_order_seq_cst);
    bool const result = fn && owner && fn(owner);
    bridgeReaders.fetch_sub(1, std::memory_order_seq_cst);
    return result;
}
void closeLholoBridge() noexcept {
    bridgeReaders.fetch_add(1, std::memory_order_seq_cst);
    if (auto close = closeFn.load(std::memory_order_seq_cst)) close();
    bridgeReaders.fetch_sub(1, std::memory_order_seq_cst);
}
} // namespace praxis::companion
