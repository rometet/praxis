#pragma once
#include <imgui.h>
#include <string_view>

namespace praxis::companion {

enum class LegacyUiFontFamily : int {
    CorporateLogo = 0,
    NotoSansInter = 1,
    IbmPlexSans = 2,
};

char const* legacyUiFontDisplayName(LegacyUiFontFamily family) noexcept;
bool configureLegacyUiFont(LegacyUiFontFamily family, float pixelSize = 18.0f) noexcept;

// Called by the shared GUI host only while its atlas is unlocked. This appends
// the embedded Praxis font without changing the host's default font or style.
void initializeSharedLegacyUiFont(void* context) noexcept;
bool sharedLegacyUiFontReady(void* context) noexcept;

// Measure with the same ImGui font and pixel size used by the HUD draw pass,
// so a panel sized from this value cannot be a glyph too narrow for the text it
// publishes. Returns false until the host font atlas is ready (the caller then
// keeps its native-font fallback for that frame).
bool measureLegacyUiText(std::string_view text, float pixelSize, float& width) noexcept;
// Retire the measurement font before its owning ImGui context is destroyed
// (standalone device loss) or the LHolo bridge module is unloaded. A later
// configure/initialize repopulates it.
void clearLegacyUiFontMeasurement() noexcept;

// Use the accepted 18px Praxis font and the original ImGui spacing for one
// borrowed frame, then restore all host state before returning the callback.
class LegacyUiScope {
public:
    explicit LegacyUiScope(float fontSize = 18.0f);
    ~LegacyUiScope();
    LegacyUiScope(LegacyUiScope const&) = delete;
    LegacyUiScope& operator=(LegacyUiScope const&) = delete;
private:
    ImGuiStyle savedStyle_;
    float savedFontGlobalScale_{};
};

} // namespace praxis::companion
