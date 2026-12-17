#pragma once
#include "core/RenderPolicy.h"
#include "core/ChunkBorderGeometry.h"
#include "core/ShapeOverlayGeometry.h"
#include "core/ZoomPolicy.h"
#include "core/LightOverlayPolicy.h"
#include "core/RedstoneOverlayPolicy.h"
#include "core/ShulkerPreviewPolicy.h"
#include "core/ToolProtectionPolicy.h"
#include "core/FeatureSlots.h"
#include "core/HotkeyPolicy.h"
#include "core/CommandKeysConfig.h"
#include "core/WeaponSwitchPolicy.h"
#include "core/HandRestockPolicy.h"
#include "core/InventorySortPolicy.h"
#include "core/InventoryTransferPolicy.h"
#include "core/PlayerHudPolicy.h"
#include "core/AutoToolPolicy.h"
#include "core/AngleSnapPolicy.h"
#include "core/ToggleSneakSprintPolicy.h"
#include "core/EffectTimerPolicy.h"
#include "core/DebugScreenPolicy.h"
#include "core/FeatureRegistryPolicy.h"
#include "core/CameraCandidatePolicy.h"
#include "core/WeatherOptions.h"
#include "core/FlexiblePlacementPolicy.h"
#include "core/AccuratePlacementPolicy.h"
#include "core/FastClickPolicy.h"
#include "core/FastClickPolicy.h"
#include <array>
#include <atomic>
#include <memory>
namespace praxis::companion {
// Storage extent 31; own 0..21, 24, 26..30. Retired InventoryHUD23 and
// unknown/reserved slots stay opaque.
inline constexpr std::uint32_t ownedFeatureSlotMask=[]() constexpr {
    std::uint32_t mask=0;
    for(unsigned i=0;i<=21u;++i)mask|=featureRegistryBit(i);
    mask|=featureRegistryBit(24u);
    for(unsigned i=26u;i<=30u;++i)mask|=featureRegistryBit(i);
    return mask;
}();
struct Settings {
 bool legacyPlayScreen{};
 HitboxOptions hitboxOptions{};
 RenderMask renderMask{};
 std::array<bool,featureCount> enabled{};
 std::array<int,featureCount> keys{};
 std::array<unsigned,featureCount> keyModifiers=[]{std::array<unsigned,featureCount> v;v.fill(anyModifiers);return v;}();
 int chunkRadius=3; int heightAbove=24; int heightBelow=8; bool regions=true;
 float brightness=25.0f;
 int scanRadius=8; int scanHeight=6; int scanBudget=512; bool skyLight=false;
 bool onlyDark=false; bool previewRequireShift=false; float previewScale=1.0f;
 float zoomFov=20.0f; float zoomSpeed=12.0f; bool zoomHold=true;
 bool zoomSensitivity=true;
 ChunkBorderOptions chunkBorder{};
 ShapeOverlayOptions shapeOverlay{};
 ZoomOptions zoomOptions{};
 LightOverlayOptions lightOptions{};
 RedstoneOverlayOptions redstoneOptions{};
 ShulkerPreviewOptions shulkerOptions{};
 ToolProtectionOptions toolProtection{};
 WeaponSwitchOptions weaponSwitch{};
 HandRestockOptions handRestock{};
 InventorySortOptions inventorySort{};
 InventoryTransferOptions inventoryTransfer{};
 AutoToolOptions autoTool{};
 AngleSnapOptions angleSnap{};
 ToggleSneakSprintOptions toggleSneakSprint{};
 EffectTimerOptions effectTimer{};
 DebugScreenOptions debugScreen{};
 bool quickTradeEnableOnStart{};
 bool beiItemCatalog{}; // BEI canceled by user (USER-QA-20261125): tolerated, ignored.
 bool beiRecipeBrowser{}; // BEI canceled by user (USER-QA-20261125): tolerated, ignored.
 CommandKeysConfig commandKeys{};
 FlexiblePlacementOptions flexiblePlacement{};
 AccuratePlacementOptions accuratePlacement{};
 FastClickOptions fastRightClick{}, fastLeftClick{};
 bool fastBlockPlacement{};
 bool fastBlockPlacementRemoteAuto{}; // Legacy persisted field; ignored by the one-toggle runtime.
 int fastBlockPlacementRemoteTicks{3}; // Remote BDS trial cadence; never below the 3-tick safety floor.
 int pickBlockKey{};            // 0 = unbound by default
 unsigned pickBlockModifiers{anyModifiers};
 CameraOptions freelookOptions{},freeCameraOptions{};
 WeatherOptions weatherOptions{};
 int zoomActionKey='C',mapToggleActionKey='M';
 unsigned zoomActionModifiers=anyModifiers,mapToggleActionModifiers=anyModifiers;
 bool on(Feature feature) const noexcept{return enabled[static_cast<unsigned>(feature)];}
 bool operator==(Settings const&) const noexcept = default;
};
inline std::atomic<std::shared_ptr<Settings const>> publishedSettings{std::make_shared<Settings>()};
inline std::shared_ptr<Settings const> settings() noexcept{return publishedSettings.load(std::memory_order_acquire);}
inline std::atomic<RenderMask> availableRenderPasses{};
inline std::atomic<unsigned> availableFeatures{};
inline std::atomic_bool inputAllowed{};
inline std::atomic_bool zoomHeld{};
inline std::atomic<float> zoomFactor{1.0f};
inline std::atomic_bool runtimeReady{};
inline std::atomic_bool frameHudNeeded{};
inline std::atomic_bool chunkHudPlayerSeen{};
inline std::atomic<int> chunkHudX{}, chunkHudZ{}, chunkHudInX{}, chunkHudInZ{}, chunkHudY{};
inline std::atomic<float> playerWorldX{}, playerWorldY{}, playerWorldZ{};
// Latest client rotation for feature pages that need a "use current angle"
// action (AngleSnap fixed targets). Read-only UI hint; never authoritative.
inline std::atomic<float> playerWorldPitch{}, playerWorldYaw{};
inline std::atomic<unsigned long long> worldGeneration{};
// Runtime status of the Bedrock-specific technical overlays. The GUI reads
// these counters and labels the actual data source; they are never used as a
// claim about server state.
inline std::atomic<int> technicalSimulationChunks{-1};
inline std::atomic<int> technicalSimulationSource{}; // 0 none, 1 client Level, 2 manual estimate
inline std::atomic<int> technicalStructureAreas{};
inline std::atomic<int> technicalStructureChunks{};
inline std::atomic<int> technicalBlockGridLines{};
inline std::atomic<int> technicalSlimeChunks{};
inline std::atomic_bool technicalOverlayTruncated{};
inline std::atomic<int> heightmapColumns{};
inline std::atomic<int> heightmapSource{}; // 0 none, 1 client heightmap, 2 loaded column scan
inline std::atomic<int> miniHudBlocks{};
inline std::atomic<int> miniHudFaces{};
inline std::atomic<int> miniHudRequestedFaces{};
inline std::atomic_bool miniHudTruncated{};
inline std::atomic_bool miniHudBlockLimitReached{};
inline bool featureAvailable(Feature f) noexcept {return static_cast<unsigned>(f)<featureCount&&(availableFeatures.load(std::memory_order_acquire)&featureRegistryBit(static_cast<unsigned>(f)))!=0;}
}
