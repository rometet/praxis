#pragma once
#include "core/RuntimePolicy.h"
#include <functional>
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
#include "api/HudControlApi.h"
#include "core/TabTpsLayoutSnapshot.h"
#include <array>
#include <string>
#include <vector>
#endif
namespace praxis::companion {
enum class HudLayoutSaveResult { Saved, Rejected, MemoryOnly };
using HudLayoutSaveCallback=std::function<HudLayoutSaveResult(RuntimeConfig const&)>;
struct HudDraftOwner {
    std::uint64_t revision{},profile{};
    bool operator==(HudDraftOwner const&) const = default;
};
using BindingCommit=std::function<bool()>;
void drawHudLayoutEditor(RuntimeConfig&,bool&,int requestedTarget,HudLayoutSaveCallback const& save,HudDraftOwner owner={},
    std::function<HudDraftOwner()> const& currentOwner={});
void drawUnifiedHotkeys(RuntimeConfig&,bool&,std::uint32_t& bindingEdits,BindingCommit const& commit={});
// Feature detail pages report their stored shortcut read-only. Key assignment
// is centralized on the dedicated hotkey page (drawUnifiedHotkeys); these two
// entrypoints render no assign/clear/reset controls and never write a binding.
void drawFeatureKeyBinding(RuntimeConfig&,unsigned feature,bool&,std::uint32_t& bindingEdits);
// Standalone cards (MiniHUD shapes, FastBlockPlacement) have no persisted
// Feature slot. Their toggle keys join the same unified capture/conflict
// registry through these dedicated binding groups.
inline constexpr int standaloneToggleGroupMiniHud = 11;
inline constexpr int standaloneToggleGroupFastBlock = 12;
// CommandKeys macros join the same registry so macro chords conflict with
// feature/action/LHolo bindings in both directions. id = macro slot index.
inline constexpr int commandKeysMacroGroup = 13;
void drawStandaloneKeyBinding(RuntimeConfig&,int group,char const* label,bool&,std::uint32_t& bindingEdits);
void cancelUnifiedHotkeyCapture() noexcept;
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
struct UnifiedHotkeyUiProbe {
    int group{}, id{}, category{};
    float assignX{}, assignY{}, clearX{}, clearY{}, resetX{}, resetY{};
    unsigned assignId{}, clearId{}, resetId{};
    bool visible{}, compact{}, withinClip{true};
    float nameBottom{}, contextTop{}, contextBottom{}, conflictTop{-1.f};
};
struct FeatureBindingProbe {
    unsigned feature{};
    std::string keyText{};
    bool conflict{false};
};
// Read-only page audit: which detail pages were drawn and whether any
// assign/clear/reset control appeared on them.
struct HotkeyControllessPageProbe {
    int kind{};                    // 0 = feature detail, 1 = standalone card
    unsigned feature{};
    int group{};
    unsigned assignmentControls{}; // 0 for a controlless page
    bool readOnlyShown{false};
};
extern std::array<bool,256> unifiedHotkeyTestKeys;
extern bool unifiedHotkeyTestOwner;
extern HudControlApiV1 unifiedHotkeyTestApi;
extern std::vector<UnifiedHotkeyUiProbe> unifiedHotkeyUiProbes;
extern std::vector<FeatureBindingProbe> featureBindingProbes;
extern std::vector<HotkeyControllessPageProbe> hotkeyControllessPageProbes;
extern std::array<float,4> unifiedHotkeyHeaderProbe;
extern std::array<float,2> unifiedHotkeyFilterClearProbe;
extern unsigned hudLayoutTestTargetCount;
extern int hudLayoutTestSelectedTarget;
extern std::string hudLayoutTestSaveStatus;
extern bool hudLayoutTestDirty;
extern std::array<HudRect,11> hudLayoutTestPanelRects;
extern std::array<bool,11> hudLayoutTestSnapshotRects;
extern std::string unifiedHotkeyTestResetStatus;
bool unifiedHotkeyTestCapturing() noexcept;
// Applies a binding through the production setBinding path (headless tests).
bool unifiedHotkeyTestApplyBinding(RuntimeConfig&,int group,int id,unsigned key,
    unsigned modifiers,unsigned operation,std::uint32_t& bindingEdits);
bool unifiedHotkeyTestResetAll(RuntimeConfig&,std::uint32_t& bindingEdits,BindingCommit const& commit={});
#endif
}
