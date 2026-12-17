#include "gui/LegacyUiFont.h"
#include "resources/ResourceIds.h"
#include "runtime/Runtime.h"
#include "gui/GuiBridge.h"

#include <Windows.h>
#include <imgui.h>

#include <cstddef>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <limits>
#include <mutex>

namespace praxis::companion {
namespace {
std::mutex sharedFontMutex;
ImGuiContext* sharedContext{};
ImFontAtlas* sharedAtlas{};
ImFont* sharedFont{};

struct FontBlob {
    unsigned char const* data{};
    std::size_t size{};
    explicit operator bool() const noexcept { return data && size; }
};

void moduleAnchor() {}

FontBlob resourceData(int id) noexcept {
    HMODULE module{};
    if (!GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&moduleAnchor), &module)) return {};
    HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
    if (!resource) return {};
    HGLOBAL loaded = LoadResource(module, resource);
    if (!loaded) return {};
    DWORD const size = SizeofResource(module, resource);
    auto const* bytes = static_cast<unsigned char const*>(LockResource(loaded));
    return bytes && size ? FontBlob{bytes, static_cast<std::size_t>(size)} : FontBlob{};
}

ImFont* addFont(FontBlob blob, float pixels, ImWchar const* ranges, bool merge) noexcept {
    if (!blob || blob.size > static_cast<std::size_t>(std::numeric_limits<int>::max())) return nullptr;
    ImFontConfig config{};
    // LHolo can rebuild its atlas after Praxis has unregistered and unloaded.
    // Give the atlas an owned copy, rather than borrowing DLL resource memory.
    // Glyph ranges also point into this DLL's statically linked ImGui. Keep
    // their owned copy in the same allocation the atlas releases for FontData.
    std::size_t rangeCount{};
    if (ranges) while (ranges[rangeCount]) ++rangeCount;
    ++rangeCount;
    auto const rangeOffset = (blob.size + alignof(ImWchar) - 1) & ~(alignof(ImWchar) - 1);
    auto const allocationSize = rangeOffset + rangeCount * sizeof(ImWchar);
    auto* copied = ImGui::MemAlloc(allocationSize);
    if (!copied) return nullptr;
    std::memcpy(copied, blob.data, blob.size);
    auto* copiedRanges = reinterpret_cast<ImWchar*>(static_cast<unsigned char*>(copied) + rangeOffset);
    if (ranges) std::memcpy(copiedRanges, ranges, rangeCount * sizeof(ImWchar));
    else copiedRanges[0] = 0;
    config.FontDataOwnedByAtlas = true;
    config.OversampleH = 2;
    config.OversampleV = 2;
    config.MergeMode = merge;
    config.PixelSnapH = false;
    return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(
        copied,
        static_cast<int>(blob.size),
        pixels,
        &config,
        copiedRanges);
}
ImFont* latinWithJapanese(int latinId, float pixels) noexcept {
    auto& io = ImGui::GetIO();
    ImFont* base = addFont(resourceData(latinId), pixels, io.Fonts->GetGlyphRangesDefault(), false);
    if (!base) return nullptr;
    if (!addFont(resourceData(IDR_NOTO_SANS_JP_FONT), pixels, io.Fonts->GetGlyphRangesJapanese(), true))
        return nullptr;
    return base;
}

ImFont* appendLegacyUiFont(LegacyUiFontFamily family, float pixels) noexcept {
    switch (family) {
    case LegacyUiFontFamily::NotoSansInter:
        return latinWithJapanese(IDR_INTER_FONT, pixels);
    case LegacyUiFontFamily::IbmPlexSans:
        return latinWithJapanese(IDR_IBM_PLEX_SANS_FONT, pixels);
    case LegacyUiFontFamily::CorporateLogo:
    default:
        return addFont(resourceData(IDR_CORPORATE_LOGO_FONT), pixels,
                       ImGui::GetIO().Fonts->GetGlyphRangesJapanese(), false);
    }
}

} // namespace

char const* legacyUiFontDisplayName(LegacyUiFontFamily family) noexcept {
    switch (family) {
    case LegacyUiFontFamily::NotoSansInter: return "Noto Sans JP + Inter";
    case LegacyUiFontFamily::IbmPlexSans: return "IBM Plex Sans";
    case LegacyUiFontFamily::CorporateLogo:
    default: return "Corporate Logo";
    }
}
bool configureLegacyUiFont(LegacyUiFontFamily family, float pixelSize) noexcept {
    std::lock_guard lock(sharedFontMutex);
    auto& io = ImGui::GetIO();
    // Standalone owns io.FontDefault directly; only the LHolo initializer arms
    // the shared-context cache used by LegacyUiScope.
    sharedContext = nullptr;
    sharedAtlas = nullptr;
    sharedFont = nullptr;
    io.Fonts->Clear();

    io.FontDefault = appendLegacyUiFont(family, pixelSize);
    bool const configured = io.FontDefault != nullptr;
    if (!configured) io.FontDefault = io.Fonts->AddFontDefault();
    // The host draws the Jade text with io.FontDefault when no shared LHolo font
    // was installed, so this is also the exact measurement font.
    sharedAtlas = io.Fonts;
    sharedFont = io.FontDefault;
    return configured;
}

void initializeSharedLegacyUiFont(void* context) noexcept {
    auto* previous = ImGui::GetCurrentContext();
    auto* requested = static_cast<ImGuiContext*>(context);
    if (!requested) return;
    std::lock_guard lock(sharedFontMutex);
    ImGui::SetCurrentContext(requested);
    sharedContext = requested;
    sharedAtlas = ImGui::GetIO().Fonts;
    sharedFont = nullptr;
    try {
        auto const config = runtimeConfigSnapshot();
        auto const family = static_cast<LegacyUiFontFamily>(std::clamp(config.guiStyle.fontFamily, 0, 2));
        sharedFont = appendLegacyUiFont(family, 18.0f);
        if (!sharedFont) logGuiError("LHolo bridge: embedded Praxis 18px font registration failed");
    } catch (...) {
        logGuiError("LHolo bridge: embedded Praxis font registration failed");
    }
    ImGui::SetCurrentContext(previous);
}

bool measureLegacyUiText(std::string_view text, float pixelSize, float& width) noexcept {
    width = 0.0f;
    if (text.empty() || !std::isfinite(pixelSize) || pixelSize <= 0.0f) return false;
    std::lock_guard lock(sharedFontMutex);
    if (!sharedFont || !sharedAtlas || sharedFont->ContainerAtlas != sharedAtlas) return false;
    // CalcTextSizeA is a read-only glyph-advance query on this font; it does not
    // inspect or mutate the current ImGui frame, so the native HUD pass can use
    // the exact draw metric without switching the host's ImGui context.
    ImVec2 const measured = sharedFont->CalcTextSizeA(
        pixelSize, FLT_MAX, 0.0f, text.data(), text.data() + text.size());
    if (!std::isfinite(measured.x) || measured.x <= 0.0f) return false;
    width = measured.x;
    return true;
}

void clearLegacyUiFontMeasurement() noexcept {
    std::lock_guard lock(sharedFontMutex);
    sharedContext = nullptr;
    sharedAtlas = nullptr;
    sharedFont = nullptr;
}

bool sharedLegacyUiFontReady(void* context) noexcept {
    return context && context == sharedContext && sharedFont
        && ImGui::GetIO().Fonts == sharedAtlas;
}

LegacyUiScope::LegacyUiScope(float fontSize)
    : savedStyle_(ImGui::GetStyle()), savedFontGlobalScale_(ImGui::GetIO().FontGlobalScale) {
    ImGuiStyle praxisStyle{};
    ImGui::StyleColorsDark(&praxisStyle);
    ImGui::GetStyle() = praxisStyle;
    ImGui::GetIO().FontGlobalScale = std::isfinite(fontSize) ? std::clamp(fontSize, 12.0f, 24.0f) / 18.0f : 1.0f;
    ImGui::PushFont(sharedLegacyUiFontReady(ImGui::GetCurrentContext())
                       ? sharedFont : ImGui::GetIO().FontDefault);
}

LegacyUiScope::~LegacyUiScope() {
    ImGui::GetStyle() = savedStyle_;
    ImGui::GetIO().FontGlobalScale = savedFontGlobalScale_;
    ImGui::PopFont();
}

} // namespace praxis::companion
