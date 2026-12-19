#pragma once
#include "core/RuntimePolicy.h"
#include "runtime/ProfileEditHistory.h"
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <memory>
namespace praxis::companion {
struct LoadedProfile { RuntimeConfig config; std::uint64_t requestRevision{}; std::string sourceDocument; };
enum class ConfigSaveState { Unknown, Pending, Saved, Failed, Superseded };
// Pass a nonzero revision only for a decoded, already persisted config.
bool startConfigStorage(std::filesystem::path const& configFile,std::uint64_t loadedRevision=0);
// revision zero preserves the original fire-and-forget API. Runtime config
// saves pass their config revision so consumers can distinguish queued, saved,
// failed and superseded instead of treating queue admission as disk success.
bool queueConfigSave(RuntimeConfig const&, std::filesystem::path const&, std::string sourceDocument = {},ProfileEditHistory = {},std::uint64_t revision = 0);
ConfigSaveState configSaveState(std::filesystem::path const&,std::uint64_t revision);
bool queueProfileLoad(std::filesystem::path const&, std::uint64_t revision);
bool queueProfileDelete(std::filesystem::path const&);
std::vector<std::string> cachedProfileNames();
std::optional<LoadedProfile> takeLoadedProfile();
std::string configStorageStatus();
bool stopConfigStorage() noexcept;
}
