#pragma once
#include "runtime/LegacyOreUiPatch.h"
#include <cstdint>
#include <filesystem>
#include <string>
namespace praxis::companion {
enum class LegacyOreUiApplyPhase {
    Disabled, Inspecting, WaitingForConfigSave, Applying, Applied, Failed
};
struct LegacyOreUiStatusSnapshot {
    bool requested{};
    bool applying{};
    bool restartPending{};
    bool restoreFailed{};
    bool recoveryRecordFailed{};
    std::uint64_t revision{};
    LegacyOreUiFileState actual{LegacyOreUiFileState::Unknown};
    LegacyOreUiApplyPhase phase{LegacyOreUiApplyPhase::Disabled};
    std::filesystem::path bundlePath;
    std::filesystem::path recoveryRecordPath;
    std::string actualSha256;
    std::string message{"旧UI適用ワーカーは停止中です"};
};
// The bundle worker owns all HBUI file I/O. Runtime only supplies the desired
// state and the config revision whose disk save must complete first.
bool startLegacyOreUiService(std::filesystem::path const& configFile,
    std::filesystem::path const& bundlePath,bool requested,
    LegacyOreUiBundleIdentity const& identity = {});
void requestLegacyOreUiApplication(bool requested,std::uint64_t configRevision,
    bool configSaveQueued);
// Re-target a pending application when a newer config save supersedes its
// revision. Unrelated applied/disabled states are left untouched.
void notifyLegacyOreUiConfigSave(std::uint64_t configRevision,bool configSaveQueued);
LegacyOreUiStatusSnapshot legacyOreUiStatus();
// Stops new applications and restores the verified original bundle. The
// requested config value is intentionally preserved for a later re-enable.
bool stopLegacyOreUiService() noexcept;
std::filesystem::path legacyOreUiRecoveryRecordPath();
} // namespace praxis::companion
