#pragma once
#include <filesystem>
#include <string>
#include <vector>
#include "core/RuntimePolicy.h"

namespace praxis::companion {
struct LegacyOreUiStatusSnapshot;
struct RuntimeConfigView {RuntimeConfig config;std::uint64_t revision;std::uint64_t profileGeneration{};};
RuntimeConfigView runtimeConfigView();
bool updateRuntimeConfigIfRevision(RuntimeConfig const&,std::uint64_t expectedRevision,std::uint32_t bindingEdits=0);
bool loadRuntimeConfig(std::filesystem::path const& path);
RuntimeConfig runtimeConfigSnapshot();
bool updateRuntimeConfig(RuntimeConfig const& next);
bool flushRuntimeConfig() noexcept;
// Explicit HUD saves use this to report disk completion, not queue admission.
bool flushRuntimeConfigAndWait(std::uint64_t revision,unsigned timeoutMs) noexcept;
LegacyOreUiStatusSnapshot runtimeLegacyOreUiStatus();
bool retryLegacyOreUiApplication() noexcept;
std::vector<std::string> listRuntimeProfiles();
bool saveRuntimeProfile(std::string const& name) noexcept;
bool loadRuntimeProfile(std::string const& name) noexcept;
bool deleteRuntimeProfile(std::string const& name) noexcept;
bool handleZoomScroll(int direction);
void adjustZoomMouse(short& dx, short& dy);
void resetWorldRuntime() noexcept;
void activateRuntime();
void deactivateRuntime() noexcept;
std::string miniHudWorldScopeStatus();
bool resetCurrentMiniHudShapeWorld() noexcept;
} // namespace praxis::companion
