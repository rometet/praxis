#include "runtime/Runtime.h"
#include "runtime/LegacyOreUiService.h"
#include "platform/EffectPatches.h"
#include "runtime/ConfigStorage.h"
#include "platform/FlexiblePlacement.h"
#include "runtime/ConfigMigration.h"
#include "core/RuntimePolicy.h"
#include "platform/Native.h"
#include "platform/WeatherChanger.h"
#include "platform/CameraCandidate.h"
#include "platform/HandRestock.h"
#include "platform/InventoryRequest.h"
#include "platform/InventoryActions.h"
#include "platform/InventoryActions.h"
#include "platform/CommandKeysRuntime.h"
#include "core/CommandKeysConfig.h"
#include "render/Renderer.h"
#include "render/WorldOverlays.h"
#include "gui/GuiBridge.h"
#include "gui/HudTools.h"
#include "map/MapRuntime.h"
#include "resourcepacks/WorldPackSwitch.h"
#include "runtime/InformationRuntime.h"
#include "runtime/GameplayRuntime.h"
#include "runtime/DeathLog.h"
#include "runtime/ShapeWorldStore.h"
#include "core/ShapeWorldScope.h"
#include "ll/api/Config.h"
#include "runtime/ConfigCodec.h"
#include "runtime/ProfileDocument.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/storage/LevelData.h"
#include "mc/world/level/dimension/Dimension.h"
#include <Windows.h>
#include <array>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
#include <cctype>
#include <fstream>

namespace praxis::companion {
namespace {
std::mutex serviceMutex;
RuntimeConfig config;
std::filesystem::path configPath;
std::string configSourceDocument;
ProfileEditHistory configEdits;
ZoomState zoomState;
std::chrono::steady_clock::time_point previousZoomUpdate{};
std::chrono::steady_clock::time_point previousMouseUpdate{};
bool active{};
bool previousMapKeyDown{};
std::array<bool, map::mapActionCount> previousMapActionKeyDown{};
bool configDirty{};
std::uint64_t configRevision{};
std::uint64_t profileGeneration{};
std::chrono::steady_clock::time_point configChangedAt{};
// CommandKeys is applied from the same persisted RuntimeConfig document. The
// last applied copy prevents reconfiguring the scheduler every frame while the
// scheduler itself keeps its own new-keypress edge state.
CommandKeysConfig appliedCommandKeys{};
bool commandKeysApplied{};
LocalPlayer const* observedPlayer{};
Dimension const* observedDimension{};
std::array<bool, featureCount> previousModuleKeyDown{};
bool previousShapeOverlayToggleKeyDown{};
bool previousFastBlockPlacementToggleKeyDown{};
const auto disabledSettings = std::make_shared<Settings const>();

// Bounded per-world/dimension MiniHUD shape registry. The active bucket is
// saved before a world/dimension transition and the destination bucket is
// loaded after it; no bucket can be read by another world.
ShapeWorldRegistry shapeWorldRegistry;
std::string activeShapeWorldKey;
std::string activeShapeWorldLabel;
int activeShapeWorldDimension{};
bool shapeWorldLoaded{};
bool shapeWorldDirty{};
bool shapeWorldStoreUnavailable{};

std::filesystem::path shapeWorldPath() {
    if (configPath.empty()) return {};
    return configPath.parent_path() / "minihud-shapes.json";
}

void ensureShapeWorldLoadedLocked() {
    if (shapeWorldLoaded) return;
    shapeWorldLoaded = true;
    auto const path = shapeWorldPath();
    if (path.empty()) return;
    shapeWorldStoreUnavailable = !loadShapeWorldStore(path, shapeWorldRegistry);
    if (shapeWorldStoreUnavailable)
        logGuiInfo("MiniHUD world shape store was unreadable; starting from the global list");
}

bool flushShapeWorldLocked() {
    if (!shapeWorldDirty) return true;
    auto const path = shapeWorldPath();
    if (path.empty() || !saveShapeWorldStore(path, shapeWorldRegistry)) {
        static bool logged{};
        if (!logged) {
            logged = true;
            logGuiInfo("MiniHUD world shape store save failed; changes stay in memory and will retry");
        }
        return false;
    }
    shapeWorldDirty = false;
    return true;
}

void saveActiveShapeWorldLocked() {
    if (activeShapeWorldKey.empty()) return;
    if (shapeWorldRegistry.put(activeShapeWorldKey, activeShapeWorldLabel,
            activeShapeWorldDimension, config.shapeOverlay))
        shapeWorldDirty = true;
}

void syncShapeWorldLocked(LocalPlayer& player) {
    ensureShapeWorldLoadedLocked();
    std::string levelId;
    std::string levelName;
    try {
        auto& level = player.getLevel();
        levelId = level.getLevelId();
        levelName = level.getLevelData().mLevelName.get();
    } catch (...) {
        return;
    }
    int const dimension = static_cast<int>(player.getDimensionId());
    auto key = makeShapeWorldKey(levelId, levelName, dimension);
    if (key.empty()) {
        saveActiveShapeWorldLocked();
        (void)flushShapeWorldLocked();
        activeShapeWorldKey.clear();
        activeShapeWorldLabel.clear();
        return;
    }
    if (key == activeShapeWorldKey) return;

    // Persist the world we are leaving before replacing the live options.
    saveActiveShapeWorldLocked();
    auto const label = makeShapeWorldLabel(levelName, dimension);
    if (auto stored = shapeWorldRegistry.find(key)) {
        config.shapeOverlay = *stored;
        ++configRevision;
        configDirty = true;
        configChangedAt = std::chrono::steady_clock::now();
    } else {
        // First visit: the current list becomes this world/dimension's seed.
        if (shapeWorldRegistry.put(key, label, dimension, config.shapeOverlay))
            shapeWorldDirty = true;
    }
    activeShapeWorldKey = std::move(key);
    activeShapeWorldLabel = label;
    activeShapeWorldDimension = dimension;
    (void)flushShapeWorldLocked();
}

void leaveShapeWorldLocked() {
    saveActiveShapeWorldLocked();
    (void)flushShapeWorldLocked();
    activeShapeWorldKey.clear();
    activeShapeWorldLabel.clear();
    activeShapeWorldDimension = 0;
}

bool flushConfigLocked() {
    if (!configDirty) return true;
    saveActiveShapeWorldLocked();
    (void)flushShapeWorldLocked();
    bool const queued=!configPath.empty()&&queueConfigSave(config,configPath,
        configSourceDocument,configEdits,configRevision);
    if(queued)configDirty=false;
    // If this save supersedes a revision awaited by the HBUI worker, move
    // that wait to the newest revision instead of leaving it stuck.
    notifyLegacyOreUiConfigSave(configRevision,queued);
    return queued;
}

bool validProfileName(std::string const& name) {
    if (name.empty() || name.size() > 48) return false;
    for (unsigned char ch : name)
        if (!(std::isalnum(ch) || ch == '-' || ch == '_')) return false;
    return true;
}

std::filesystem::path profilePath(std::string const& name) {
    return configPath.parent_path() / "profiles" / (name + ".json");
}

bool gameHasFocus() noexcept {
    DWORD process{};
    auto window = GetForegroundWindow();
    return window && GetWindowThreadProcessId(window, &process) && process == GetCurrentProcessId();
}

bool toggleFeatureRequest(Feature feature) {
    // Round-5 amendment: a saved experimental module must not be switched from
    // an old toggle key while the explicit experimental opt-in is off. The
    // persisted value is left exactly as it was.
    if (isQuarantinedFeature(feature) && !config.experimentalFeaturesEnabled) {
        char message[160]{};
        sprintf_s(message, "Keybind ignored for quarantined experimental feature %s (opt-in OFF)",
                  featureNames[static_cast<unsigned>(feature)]);
        logGuiInfo(message);
        return false;
    }
    bool* value{};
    switch (feature) {
    case Feature::NoRender: value = &config.noRender.enabled; break;
    case Feature::ChunkBorder: value = &config.chunkBorder.enabled; break;
    case Feature::Fullbright: value = &config.fullbright; break;
    case Feature::ShulkerPreview: value = &config.shulkerPreview; break;
    case Feature::RedstoneOverlay: value = &config.redstoneOverlay; break;
    case Feature::LightOverlay: value = &config.lightOverlay; break;
    case Feature::Zoom: value = &config.zoom; break;
    case Feature::TimeChanger: value = &config.timeChanger; break;
    case Feature::WeatherChanger: value = &config.weatherChanger; break;
    case Feature::ToolProtection: value = &config.toolProtection; break;
    case Feature::WeaponSwitch: value = &config.weaponSwitch; break;
    case Feature::HandRestock: value = &config.handRestock; break;
    case Feature::InventorySort: value = &config.inventorySort; break;
    case Feature::InventoryTransfer: value = &config.inventoryTransfer; break;
    case Feature::Hitbox: value = &config.hitboxOptions.enabled; break;
    case Feature::InventoryHUD: value = &config.inventoryHud; break;
    case Feature::AntiEffect: value = &config.antiEffect; break;
    case Feature::FlexibleBlockPlacement: value = &config.flexibleBlockPlacement; break;
    case Feature::AccurateBlockPlacement: value = &config.accurateBlockPlacement; break;
    case Feature::FastRightClick: value = &config.fastRightClick; break;
    case Feature::FastLeftClick: value = &config.fastLeftClick; break;
    case Feature::AutoTool: value = &config.autoTool; break;
    case Feature::EffectTimer: value = &config.effectTimer; break;
    case Feature::AngleSnap: value = &config.angleSnap; break;
    case Feature::ToggleSneakSprint: value = &config.toggleSneakSprint; break;
    case Feature::DebugScreen: value = &config.debugScreen; break;
    default: return false;
    }
    *value = !*value;
    for(unsigned i=0;i<featureProfileFields.size();++i) {
        auto const& owner=featureProfileFields[i];
        if(owner.slot==static_cast<unsigned>(feature)
            &&(feature==Feature::Hitbox||!std::string_view(owner.field).ends_with("Options")))
            configEdits.fields|=featureRegistryBit(i);
    }
    ++configRevision;
    configDirty = true;
    configChangedAt = std::chrono::steady_clock::now();
    char message[160]{};
    sprintf_s(message, "Keybind toggled %s: %s",
              featureNames[static_cast<unsigned>(feature)], *value ? "ON" : "OFF");
    logGuiInfo(message);
    return true;
}

unsigned currentModifiers() noexcept {
 return modifierBits((GetAsyncKeyState(VK_CONTROL)&0x8000)!=0,
  (GetAsyncKeyState(VK_SHIFT)&0x8000)!=0,(GetAsyncKeyState(VK_MENU)&0x8000)!=0);
}
// Standalone cards have no Feature slot; their toggle keys are polled beside
// the module keybinds with the same edge and modifier rules.
bool toggleStandaloneField(bool& field, char const* label) {
    field = !field;
    ++configRevision;
    configDirty = true;
    configChangedAt = std::chrono::steady_clock::now();
    char message[160]{};
    sprintf_s(message, "Keybind toggled %s: %s", label, field ? "ON" : "OFF");
    logGuiInfo(message);
    return true;
}
void pollStandaloneToggleKeybinds(bool dispatch) {
    auto const modifiers = currentModifiers();
    bool const shapeDown = config.shapeOverlayToggleKey > 0 && config.shapeOverlayToggleKey < 256
        && (GetAsyncKeyState(config.shapeOverlayToggleKey) & 0x8000) != 0;
    if (dispatch && shapeDown && !previousShapeOverlayToggleKeyDown
        && modifiersMatch(config.shapeOverlayToggleModifiers, modifiers))
        (void)toggleStandaloneField(config.shapeOverlay.enabled, "MiniHUD");
    previousShapeOverlayToggleKeyDown = shapeDown;
    bool const fastDown = config.fastBlockPlacementToggleKey > 0 && config.fastBlockPlacementToggleKey < 256
        && (GetAsyncKeyState(config.fastBlockPlacementToggleKey) & 0x8000) != 0;
    // FastBlockPlacement is quarantined as a standalone experimental card. Its
    // old toggle key is inert until the experimental page opt-in is enabled.
    if (dispatch && fastDown && !previousFastBlockPlacementToggleKeyDown
        && config.experimentalFeaturesEnabled
        && modifiersMatch(config.fastBlockPlacementToggleModifiers, modifiers))
        (void)toggleStandaloneField(config.fastBlockPlacement, "FastBlockPlacement");
    previousFastBlockPlacementToggleKeyDown = fastDown;
}
void pollModuleKeybinds(bool dispatch) {
    auto const modifiers=currentModifiers();
    bool const mapDown = config.mapToggleKey > 0 && (GetAsyncKeyState(config.mapToggleKey) & 0x8000) != 0;
    if (dispatch && mapDown && !previousMapKeyDown && modifiersMatch(config.mapToggleModifiers,modifiers)) toggleMapEnabled();
    previousMapKeyDown = mapDown;
    pollStandaloneToggleKeybinds(dispatch);
    for (unsigned i = 0; i < featureCount; ++i) {
        // Only implemented slots can dispatch; reserved future slots persist.
        if (!(ownedFeatureSlotMask & (1u<<i))) {previousModuleKeyDown[i]=false;continue;}
        // Camera's formal event ledger exclusively owns session activation.
        if(i==static_cast<unsigned>(Feature::Freelook)||i==static_cast<unsigned>(Feature::FreeCamera)
            ||i==static_cast<unsigned>(Feature::OffhandSwap))continue;
        int const key = config.keybinds[i];
        bool const down = key > 0 && key < 256 && (GetAsyncKeyState(key) & 0x8000) != 0;
        if (dispatch && down && !previousModuleKeyDown[i]
            && modifiersMatch(config.keybindModifiers[i],modifiers))
            toggleFeatureRequest(static_cast<Feature>(i));
        previousModuleKeyDown[i] = down;
    }
}

void applyStorageCompletionLocked() {
    if (auto loaded=takeLoadedProfile(); loaded && loaded->requestRevision==configRevision) {
        bool const legacyChanged=loaded->config.guiStyle.legacyPlayScreen!=config.guiStyle.legacyPlayScreen;
        ++profileGeneration;
        config=std::move(loaded->config);
        configSourceDocument=std::move(loaded->sourceDocument);
        configEdits={};
        configureInformationRuntime(config.informationOptions);
        ++configRevision;
        configDirty=true;
        configChangedAt=std::chrono::steady_clock::now();
        if(legacyChanged) {
            bool const queued=flushConfigLocked();
            requestLegacyOreUiApplication(config.guiStyle.legacyPlayScreen,configRevision,queued);
        }
    }
}

void pollMapKeybinds(bool dispatch) {
    auto const keys = mapActionBindings();
    for (std::size_t i = 0; i < keys.size(); ++i) {
        int const key = keys[i];
        bool const down = key > 0 && key < 256 && (GetAsyncKeyState(key) & 0x8000) != 0;
        // Preserve the legacy enable binding without applying a second action
        // when a newer binding uses the same key.
        if (dispatch && down && !previousMapActionKeyDown[i] && key != config.mapToggleKey)
            (void)dispatchMapAction(static_cast<map::MapAction>(i));
        previousMapActionKeyDown[i] = down;
    }
}

// Apply the saved CommandKeys profile exactly once per config revision. This is
// not a user-facing arm step: the persisted enable toggle is the only switch.
// Invalid/conflicting profiles stay saved but are not armed, so the UI can show
// the conflict while gameplay stays safe.
void syncCommandKeysLocked(RuntimeConfig const& next) {
    if (commandKeysApplied && next.commandKeys == appliedCommandKeys) return;
    appliedCommandKeys = next.commandKeys;
    commandKeysApplied = true;
    if (!next.commandKeys.enableOnStart) {
        (void)configureCommandKeys({});
        return;
    }
    auto macros = commandKeysFromConfig(next.commandKeys);
    bool const safe = !macros.empty() && validCommandKeyProfile(macros)
        && std::all_of(macros.begin(), macros.end(), [](CommandKeyMacro const& macro) {
            return commandKeySafeKey(macro.hotkey.key) && macro.mode != CommandKeyMode::Type;
        });
    if (safe) (void)configureCommandKeys(std::move(macros));
    else (void)configureCommandKeys({});
}

// Called under serviceMutex from the render/tick callbacks; no game object is retained or dereferenced.
void serviceFrame() {
    if (!active) return;
    applyStorageCompletionLocked();
    bool const allowed = inputAllowed.load(std::memory_order_acquire)
        && gameHasFocus() && !guiInputCaptured();
    // Match legacy ModuleManager::pollKeybinds(): update edge state even while
    // dispatch is blocked, but only toggle modules while gameplay input is free.
    pollModuleKeybinds(allowed);
    pollMapKeybinds(allowed);
    if (configDirty && std::chrono::steady_clock::now() - configChangedAt >= std::chrono::milliseconds(350))
        flushConfigLocked();
    auto next = runtimeSettings(config, availableRenderPasses.load(std::memory_order_acquire),
                                availableFeatures.load(std::memory_order_acquire));
    if (settingsChanged(*settings(), next)) {
        publishedSettings.store(std::make_shared<Settings const>(next), std::memory_order_release);
    }
    // QuickTrade was removed from production by user request (USER-QA-20261126).
    // quickTradeEnableOnStart stays in the saved profile for compatibility but is
    // deliberately ignored; the old confirmation keys do nothing.
    // CommandKeys keeps its saved profile and applies it once per change. No
    // command is sent on startup/join; the runtime requires a new key press.
    syncCommandKeysLocked(config);
    pollWeatherChangerDiagnostics(config.weatherChanger);
    frameHudNeeded.store(next.on(Feature::ChunkBorder) && next.chunkBorder.showHud
                         && chunkHudPlayerSeen.load(std::memory_order_acquire), std::memory_order_release);
    bool held = allowed && config.zoomKey>0 && (GetAsyncKeyState(config.zoomKey) & 0x8000) != 0
        && modifiersMatch(config.zoomModifiers,currentModifiers());
    auto const now = std::chrono::steady_clock::now();
    float const seconds = previousZoomUpdate.time_since_epoch().count() == 0 ? 1.0f / 60.0f
        : std::chrono::duration<float>(now - previousZoomUpdate).count();
    previousZoomUpdate = now;
    float const factor = zoomState.update(config.zoom, allowed, held, config.zoomOptions, seconds);
    zoomHeld.store(zoomState.engaged(), std::memory_order_release);
    zoomFactor.store(factor, std::memory_order_release);
}
} // namespace

bool loadRuntimeConfig(std::filesystem::path const& path) {
    std::lock_guard lock(serviceMutex);
    if (active) return false;
    RuntimeConfig candidate;
    std::filesystem::create_directories(path.parent_path());
    if (!std::filesystem::exists(path) && !ll::config::saveConfig(candidate, path)) return false;
    auto content = ll::file_utils::readFile(path);
    if (!content || content->empty() || content->size()>1024*1024) return false;
    auto data = nlohmann::ordered_json::parse(*content, nullptr, true, true);
    if (!decodeRuntimeConfig(data,candidate)) return false;
    int const sourceVersion = data["version"].get<int>();
    if (sourceVersion == 1) {
        auto backup = path;
        backup += ".v1.backup";
        if (!std::filesystem::exists(backup)) std::filesystem::copy_file(path, backup);
        auto persisted=nlohmann::ordered_json::parse(*content,nullptr,true,true);
        overlayOwnedConfig(persisted,ll::reflection::serialize<nlohmann::ordered_json>(candidate).value());
        auto saved=persisted.dump(2);if(saved.size()>1024*1024)return false;
        auto temporary=path;temporary+=".v1.pending-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64());
        if(std::filesystem::exists(temporary))return false;
        std::ofstream output(temporary,std::ios::binary|std::ios::trunc);output<<saved;output.close();
        if(!output || !MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return false;
    }
    ++profileGeneration;
    config = candidate;
    ++configRevision;
    configSourceDocument=*content;
    configEdits={};
    configPath = std::filesystem::absolute(path);
    commandKeysApplied=false;
    shapeWorldRegistry.clear();
    shapeWorldLoaded = false;
    shapeWorldDirty = false;
    activeShapeWorldKey.clear();
    activeShapeWorldLabel.clear();
    shapeWorldStoreUnavailable = false;
    configureInformationRuntime(config.informationOptions);
    if (!startConfigStorage(configPath,sourceVersion==1?0:configRevision)) return false;
    // The v1 migration uses the same owned atomic writer as later edits.
    configDirty = sourceVersion == 1;
    configChangedAt = std::chrono::steady_clock::now();
    return true;
}

RuntimeConfig runtimeConfigSnapshot() {
    std::lock_guard lock(serviceMutex);
    if (active) applyStorageCompletionLocked();
    return config;
}

RuntimeConfigView runtimeConfigView() {
    std::lock_guard lock(serviceMutex);
    if(active)applyStorageCompletionLocked();
    return {config,configRevision,profileGeneration};
}

bool updateRuntimeConfigIfRevision(RuntimeConfig const& next,std::uint64_t expectedRevision,std::uint32_t bindingEdits) {
    std::lock_guard lock(serviceMutex);
    if(!active||configPath.empty()||configRevision!=expectedRevision||!validRuntimeConfig(next))return false;
    bool const legacyChanged=next.guiStyle.legacyPlayScreen!=config.guiStyle.legacyPlayScreen;
    recordProfileEdits(configEdits,ll::reflection::serialize<ConfigJson>(config).value(),
        ll::reflection::serialize<ConfigJson>(next).value());
    // Explicit Clear/Reset may leave a value unchanged. Claim these slots only
    // when the same GUI draft is accepted; rejected drafts own no history.
    configEdits.keys|=bindingEdits&ownedFeatureSlotMask;
    configEdits.modifiers|=bindingEdits&ownedFeatureSlotMask;
    config=next;configureInformationRuntime(config.informationOptions);
    ++configRevision;configDirty=true;configChangedAt=std::chrono::steady_clock::now();
    if(legacyChanged) {
        bool const queued=flushConfigLocked();
        requestLegacyOreUiApplication(config.guiStyle.legacyPlayScreen,configRevision,queued);
    }
    return true;
}

bool updateRuntimeConfig(RuntimeConfig const& next) {
    std::lock_guard lock(serviceMutex);
    if (!active || configPath.empty() || !validRuntimeConfig(next)) return false;
    bool const legacyChanged=next.guiStyle.legacyPlayScreen!=config.guiStyle.legacyPlayScreen;
    recordProfileEdits(configEdits,ll::reflection::serialize<ConfigJson>(config).value(),
        ll::reflection::serialize<ConfigJson>(next).value());
    config = next;
    configureInformationRuntime(config.informationOptions);
    ++configRevision;
    configDirty = true;
    configChangedAt = std::chrono::steady_clock::now();
    if(legacyChanged) {
        bool const queued=flushConfigLocked();
        requestLegacyOreUiApplication(config.guiStyle.legacyPlayScreen,configRevision,queued);
    }
    return true;
}

bool flushRuntimeConfig() noexcept {
    try {
        std::lock_guard lock(serviceMutex);
        return flushConfigLocked();
    } catch (...) { return false; }
}

bool flushRuntimeConfigAndWait(std::uint64_t revision,unsigned timeoutMs) noexcept {
    try {
        std::filesystem::path path;
        {
            std::lock_guard lock(serviceMutex);
            if(!active||configPath.empty()||configRevision!=revision)return false;
            if(!flushConfigLocked()&&configDirty)return false;
            path=configPath;
        }
        auto const deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(timeoutMs);
        for(;;) {
            auto const state=configSaveState(path,revision);
            if(state==ConfigSaveState::Saved)return true;
            // Failed saves stay owned by ConfigStorage for background retry.
            // The explicit UI operation reports that disk completion did not
            // happen; it must not claim success from queue admission.
            if(state==ConfigSaveState::Failed||state==ConfigSaveState::Superseded
                ||state==ConfigSaveState::Unknown)return false;
            if(std::chrono::steady_clock::now()>=deadline)return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    } catch (...) { return false; }
}

LegacyOreUiStatusSnapshot runtimeLegacyOreUiStatus() {
    return legacyOreUiStatus();
}

bool retryLegacyOreUiApplication() noexcept {
    try {
        std::lock_guard lock(serviceMutex);
        if(!active||configPath.empty()||legacyOreUiStatus().phase==LegacyOreUiApplyPhase::Disabled)
            return false;
        bool const queued=flushConfigLocked();
        requestLegacyOreUiApplication(config.guiStyle.legacyPlayScreen,configRevision,queued);
        return true;
    } catch (...) { return false; }
}

std::vector<std::string> listRuntimeProfiles() { return cachedProfileNames(); }
bool saveRuntimeProfile(std::string const& name) noexcept {
    try { std::lock_guard lock(serviceMutex);
        return active && !configPath.empty() && validProfileName(name) && queueConfigSave(config, profilePath(name),configSourceDocument,configEdits);
    } catch (...) { return false; }
}
bool loadRuntimeProfile(std::string const& name) noexcept {
    try { std::lock_guard lock(serviceMutex);
        if (!active || configPath.empty() || !validProfileName(name)) return false;
        auto nextRevision=configRevision+1;
        if (!queueProfileLoad(profilePath(name), nextRevision)) return false;
        configRevision=nextRevision;
        return true;
    } catch (...) { return false; }
}
bool deleteRuntimeProfile(std::string const& name) noexcept {
    try { std::lock_guard lock(serviceMutex);
        return active && !configPath.empty() && validProfileName(name) && queueProfileDelete(profilePath(name));
    } catch (...) { return false; }
}

void activateRuntime() {
    {
    std::lock_guard lock(serviceMutex);
    if (!startConfigStorage(std::filesystem::absolute(configPath))
        || !initializeMap(std::filesystem::absolute(configPath.parent_path()/"map")))
        throw std::runtime_error("Failed to start owned storage services");
    auto next = std::make_shared<Settings const>(runtimeSettings(config, availableRenderPasses.load(),
                                                                 availableFeatures.load()));
    publishedSettings.store(std::move(next), std::memory_order_release);
    observedPlayer = nullptr;
    observedDimension = nullptr;
    chunkHudPlayerSeen = false;
    zoomState.reset();
    previousZoomUpdate = previousMouseUpdate = {};
    previousModuleKeyDown.fill(false);
    previousMapKeyDown = false;
    previousMapActionKeyDown.fill(false);
    zoomHeld = false;
    zoomFactor = 1.0f;
    configureInformationRuntime(config.informationOptions);
    if(!startDeathLog(std::filesystem::absolute(configPath.parent_path()/"deathlog")))
        logGuiInfo("Death log persistence worker unavailable; dedicated death log disabled");
    active = true;
    runtimeReady = true;
    auto const bundlePath=legacyOreUiPathFromModule();
    if(bundlePath.empty()||!startLegacyOreUiService(std::filesystem::absolute(configPath),
        bundlePath,config.guiStyle.legacyPlayScreen))
        logGuiError("LegacyOreUI: apply worker unavailable; no file changed");
    }
    setMapActionDispatcherAvailable(true);
    // Selection waits for the first UI frame, after initial mod enable.
}

void deactivateRuntime() noexcept {
    requestCameraCandidateReset();
    cancelUnifiedHotkeyCapture();
    {
        std::lock_guard lock(serviceMutex);
        active = false;
        runtimeReady=false;
        (void)flushConfigLocked();
        leaveShapeWorldLocked();
        stopDeathLog();
        resetGameplayRuntime();
        expireWeatherChangerDiagnostics();
        configureInformationRuntime(InformationOptions{});
        retireMap();
        resetInformationRuntime();
        worldGeneration.fetch_add(1);
        observedPlayer = nullptr;
        observedDimension = nullptr;
        chunkHudPlayerSeen = false;
        zoomState.reset();
        previousZoomUpdate = previousMouseUpdate = {};
        previousModuleKeyDown.fill(false);
        previousMapKeyDown = false;
        previousMapActionKeyDown.fill(false);
        resetFullbrightReadiness();
        clearWorldOverlays();
        publishedSettings.store(disabledSettings, std::memory_order_release);
        inputAllowed = false;
        zoomHeld = false;
        zoomFactor = 1.0f;
        frameHudNeeded = false;
        Renderer::get().setGuiOpen(false);
        setMapActionDispatcherAvailable(false);
    }
    // Bundle and config file I/O must not run while holding serviceMutex.
    try {
        bool const restored=stopLegacyOreUiService();
        auto const status=legacyOreUiStatus();
        if(!restored)logGuiError("LegacyOreUI: original bundle restoration failed");
        if(status.recoveryRecordFailed)
            logGuiError("LegacyOreUI: recovery record write failed. The record may be missing or outdated.");
        else if(!restored&&!status.recoveryRecordPath.empty())
            logGuiError(("LegacyOreUI recovery record: "+status.recoveryRecordPath.string()).c_str());
    } catch (...) { logGuiError("LegacyOreUI: original bundle restoration failed"); }
    try {
        if(!stopConfigStorage())
            logGuiError("Configuration save is still pending after storage shutdown; pending files were retained");
    } catch (...) { logGuiError("Configuration storage shutdown failed"); }
}

void updateWorld(LocalPlayer& player) {
    std::lock_guard lock(serviceMutex);
    if (!active) return;
    auto const* dimension = &player.getDimension();
    if (observedPlayer != &player || observedDimension != dimension) {
        packs::invalidateWorldPackOperation();
        requestCameraCandidateReset();
        cancelUnifiedHotkeyCapture();
        observedPlayer = &player;
        observedDimension = dimension;
        zoomState.reset();
        resetFullbrightReadiness();
        if(!restoreEffectPatches())logGuiError("World/dimension effect restoration failed");
        clearWorldOverlays();
        retireMap();
        resetInformationRuntime();
        worldGeneration.fetch_add(1, std::memory_order_acq_rel);
    }
    syncShapeWorldLocked(player);
    auto const position = player.getPosition();
    int const x = blockFloor(position.x), z = blockFloor(position.z);
    chunkHudX.store(chunkCoordinate(x), std::memory_order_relaxed);
    chunkHudZ.store(chunkCoordinate(z), std::memory_order_relaxed);
    chunkHudInX.store(positiveMod(x, 16), std::memory_order_relaxed);
    chunkHudInZ.store(positiveMod(z, 16), std::memory_order_relaxed);
    chunkHudY.store(blockFloor(position.y), std::memory_order_relaxed);
    playerWorldX.store(position.x, std::memory_order_relaxed);
    playerWorldY.store(position.y, std::memory_order_relaxed);
    playerWorldZ.store(position.z, std::memory_order_relaxed);
    auto const rotation=player.getRotation();
    playerWorldPitch.store(rotation.x, std::memory_order_relaxed);
    playerWorldYaw.store(rotation.y, std::memory_order_relaxed);
    chunkHudPlayerSeen.store(true, std::memory_order_release);
    updateMap(player, worldGeneration.load(std::memory_order_acquire));
    serviceFrame();
}

void drawWorld(BaseActorRenderContext& context, bool alphaLayer) {
    if (!alphaLayer) {
        std::lock_guard lock(serviceMutex);
        serviceFrame();
    }
    renderWorldOverlays(context, alphaLayer);
    renderFlexiblePlacementOverlay(context, alphaLayer);
}

bool handleZoomScroll(int direction) {
    std::lock_guard lock(serviceMutex);
    if (!active || !inputAllowed.load(std::memory_order_acquire) || !gameHasFocus()
        || guiInputCaptured()) return false;
    return zoomState.scroll(direction, config.zoomOptions);
}

void adjustZoomMouse(short& dx, short& dy) {
    std::lock_guard lock(serviceMutex);
    if (!active || !inputAllowed.load(std::memory_order_acquire) || !gameHasFocus()
        || guiInputCaptured()) return;
    auto const now = std::chrono::steady_clock::now();
    float const seconds = previousMouseUpdate.time_since_epoch().count() == 0 ? 1.0f / 60.0f
        : std::chrono::duration<float>(now - previousMouseUpdate).count();
    previousMouseUpdate = now;
    zoomState.adjustMouse(dx, dy, config.zoomOptions, seconds);
}

void resetWorldRuntime() noexcept {
    resetFlexiblePlacement();
    resetGameplayRuntime();
    resetDeathLog();
    resetInventoryActions();
    packs::invalidateWorldPackOperation();
    requestCameraCandidateReset();
    cancelUnifiedHotkeyCapture();
    std::lock_guard lock(serviceMutex);
    leaveShapeWorldLocked();
    retireMap();
    resetInformationRuntime();
    requestHandRestockReset();
    resetInventoryActions();
    inventory::resetRequests();
    observedPlayer = nullptr;
    observedDimension = nullptr;
    chunkHudPlayerSeen = false;
    frameHudNeeded = false;
    resetFullbrightReadiness();
    if(!restoreEffectPatches())logGuiError("World exit effect restoration failed");
    zoomState.reset();
    previousZoomUpdate = previousMouseUpdate = {};
    previousModuleKeyDown.fill(false);
    previousMapKeyDown = false;
    previousMapActionKeyDown.fill(false);
    zoomHeld = false;
    zoomFactor = 1.0f;
    inputAllowed = false;
    clearWorldOverlays();
    availableFeatures.fetch_and(~((1u << static_cast<unsigned>(Feature::ChunkBorder))
        | (1u << static_cast<unsigned>(Feature::LightOverlay))
        | (1u << static_cast<unsigned>(Feature::RedstoneOverlay))
        | (1u << static_cast<unsigned>(Feature::ShulkerPreview))
        | featureRegistryBit(unsigned(Feature::InventoryHUD))), std::memory_order_acq_rel);
    worldGeneration.fetch_add(1, std::memory_order_acq_rel);
}

std::string miniHudWorldScopeStatus() {
    std::lock_guard lock(serviceMutex);
    if (activeShapeWorldKey.empty()) return "ワールド未接続（グローバル形状）";
    return activeShapeWorldLabel + " / 保存済み " + std::to_string(shapeWorldRegistry.size()) + " 件";
}

bool resetCurrentMiniHudShapeWorld() noexcept {
    try {
        std::lock_guard lock(serviceMutex);
        if (activeShapeWorldKey.empty()) return false;
        // Reset means this world/dimension really gets an empty shape list; if
        // the bucket were simply erased, the next profile flush would put the
        // current list straight back.
        config.shapeOverlay = ShapeOverlayOptions{};
        shapeWorldDirty = true;
        saveActiveShapeWorldLocked();
        ++configRevision;
        configDirty = true;
        configChangedAt = std::chrono::steady_clock::now();
        return flushShapeWorldLocked();
    } catch (...) {
        return false;
    }
}
} // namespace praxis::companion
