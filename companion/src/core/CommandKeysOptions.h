#pragma once
#include "core/HotkeyPolicy.h"
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace praxis::companion {
// CommandKeys is an additive, explicitly triggered module. It owns no persisted
// Feature slot; its document lives under the separate "commandKeys" object so
// existing numeric Feature slots and their masks are never renumbered.
inline constexpr unsigned commandKeySchemaVersion = 1;
inline constexpr unsigned commandKeyMacroMax = 32;
inline constexpr unsigned commandKeyPayloadsMax = 8;
inline constexpr unsigned commandKeyPayloadLengthMax = 256;
inline constexpr unsigned commandKeyNameLengthMax = 48;
inline constexpr unsigned commandKeyRepeatMax = 64;
inline constexpr unsigned commandKeyDelayMinMs = 100;
inline constexpr unsigned commandKeyDelayMaxMs = 60000;
inline constexpr unsigned commandKeyRateActionsMax = 256;

// CommandKeys binds the same key universe as every other Praxis control
// (letters, digits, F1-F24, OEM/JIS punctuation, numpad, navigation and IME
// keys), expressed as the exact shared named-key set so no raw or unnamed VK
// can enter a profile or the UI. Not bindable: mouse buttons and the modifier
// keys (both represented elsewhere -- mouse stays a gameplay action, modifiers
// ride HotkeyChord::modifiers), Esc (the capture-cancel key), the Windows keys
// (OS chords) and F10/F11 (fixed Praxis/Minecraft engine bindings).
inline constexpr bool commandKeySafeKey(unsigned key) noexcept {
    if (key < 0x08 || key > 0xE2) return false;
    if (key <= 0x0F) return key == 0x08 || key == 0x09 || key == 0x0D;
    if (key <= 0x2F) {
        if (key == 0x13 || key == 0x14) return true;             // Pause, CapsLock
        if (key == 0x15 || key == 0x19 || key == 0x1C || key == 0x1D) return true;
        return key >= 0x20 && key <= 0x2E && key != 0x29 && key != 0x2A && key != 0x2B;
    }
    if (key <= 0x39) return true;                                // 0-9
    if (key <= 0x40) return false;                               // unassigned VK gap
    if (key <= 0x5A) return true;                                // A-Z
    if (key <= 0x5F) return false;                               // Windows/Apps/Sleep keys
    if (key <= 0x6F) return true;                                // numpad 0-9 and operators
    if (key <= 0x87) return key != 0x79 && key != 0x7A;          // F1-F24 minus F10/F11
    if (key <= 0xB9) return false;                               // unassigned VK gap
    if (key <= 0xC0) return true;                                // ; = , - . / `
    if (key <= 0xDA) return false;                               // unassigned VK gap
    if (key <= 0xDE) return true;                                // [ \ ] '
    if (key == 0xDF) return true;                                // 半角/全角
    if (key <= 0xE1) return false;                               // reserved VKs
    return key == 0xE2;                                          // OEM_102 (JIS ろ)
}

enum class CommandKeyMode : unsigned { Send = 0, Cycle = 1, Repeat = 2, Type = 3 };
enum class CommandKeyConflictPolicy : unsigned { Ignore = 0, Both = 1, Suppress = 2 };

inline constexpr bool validCommandKeyMode(CommandKeyMode mode) noexcept {
    return static_cast<unsigned>(mode) <= static_cast<unsigned>(CommandKeyMode::Type);
}
inline constexpr bool validCommandKeyConflictPolicy(CommandKeyConflictPolicy policy) noexcept {
    return static_cast<unsigned>(policy) <= static_cast<unsigned>(CommandKeyConflictPolicy::Suppress);
}
inline constexpr bool commandKeyDelayInRange(unsigned delayMs) noexcept {
    return delayMs >= commandKeyDelayMinMs && delayMs <= commandKeyDelayMaxMs;
}
// Persistence-independent configuration model. The runtime adapter saves these
// under a named "commandKeys" object, not under legacy numbered Feature slots.
struct CommandKeyMacro {
    std::string name;
    HotkeyChord hotkey{};
    CommandKeyMode mode{CommandKeyMode::Send};
    CommandKeyConflictPolicy conflict{CommandKeyConflictPolicy::Ignore};
    std::vector<std::string> payloads;
    unsigned delayMs{250};
    unsigned repeats{1};
    bool repeatWhileHeld{true};
};
inline bool validCommandKeyText(std::string_view text) noexcept {
    if (text.empty() || text.size() > commandKeyPayloadLengthMax) return false;
    for (unsigned char c : text)
        if (c < 0x20 || c == 0x7f) return false; // prevent multiline/control injection
    return true;
}
inline bool validCommandKeyMacro(CommandKeyMacro const& m) noexcept {
    if (m.name.empty() || m.name.size() > commandKeyNameLengthMax
        || !validCommandKeyMode(m.mode) || !validCommandKeyConflictPolicy(m.conflict)
        || !validModifiers(m.hotkey.modifiers) || !m.hotkey.key
        || !m.hotkey.contexts
        || m.payloads.empty() || m.payloads.size() > commandKeyPayloadsMax
        || !commandKeyDelayInRange(m.delayMs)
        || !m.repeats || m.repeats > commandKeyRepeatMax)
        return false;
    for (unsigned char c : m.name) if (c < 0x20 || c == 0x7f) return false;
    for (auto const& p : m.payloads) if (!validCommandKeyText(p)) return false;
    if (m.mode == CommandKeyMode::Type && m.payloads.size() != 1) return false;
    if (m.mode != CommandKeyMode::Repeat && m.repeats != 1) return false;
    return m.payloads.size() * m.repeats <= commandKeyRateActionsMax;
}
inline bool validCommandKeyProfile(std::span<CommandKeyMacro const> macros) noexcept {
    if (macros.size() > commandKeyMacroMax) return false;
    for (std::size_t i=0; i<macros.size(); ++i) {
        if (!validCommandKeyMacro(macros[i])) return false;
        for (std::size_t j=0; j<i; ++j) {
            if (macros[j].name == macros[i].name) return false;
            if (hotkeyConflict(macros[j].hotkey, macros[i].hotkey)
                && (macros[j].conflict != CommandKeyConflictPolicy::Both
                    || macros[i].conflict != CommandKeyConflictPolicy::Both))
                return false;
        }
    }
    return true;
}
} // namespace praxis::companion
