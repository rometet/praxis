#pragma once
#include "core/CommandKeysOptions.h"
#include <string>
#include <vector>

namespace praxis::companion {
// Process-local scheduler configured from the persisted "commandKeys"
// document. It never changes numeric Feature slots and never executes on load.
bool configureCommandKeys(std::vector<CommandKeyMacro> macros);
std::vector<CommandKeyMacro> commandKeysProfile();
std::string commandKeysStatus();
bool startCommandKeysRuntime();
bool stopCommandKeysRuntime() noexcept;
void resetCommandKeysRuntime() noexcept;
} // namespace praxis::companion
