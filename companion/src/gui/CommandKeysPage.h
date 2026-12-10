#pragma once
namespace praxis::companion {
struct RuntimeConfig;
// Edits the persisted CommandKeys document in `config`. Auto-save is performed
// by the caller's normal changed/revision path; this page never mutates the
// live scheduler directly.
void drawCommandKeysPage(RuntimeConfig& config, bool& changed);
// Notification hook kept for the existing GUI close path. This page owns no key
// capture: macro chords are assigned on the dedicated hotkey page only.
void cancelCommandKeysCapture() noexcept;
} // namespace praxis::companion
