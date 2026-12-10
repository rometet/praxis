#pragma once
// Shared, layout-stable human-readable key names. Both GuiBridge and HudTools
// previously had their own formatters; the fallback exposed raw VK numbers and
// duplicated translations. This header is intentionally Windows-independent so
// the pure display/capture policy can be unit tested without a game process.
#include "core/CommandKeysOptions.h"
#include "core/HotkeyPolicy.h"
#include <string>

namespace praxis::companion {

inline std::string keyDisplayName(unsigned key) {
    switch (key) {
    case 0: return "未設定";
    case 0x01: return "マウス左";
    case 0x02: return "マウス右";
    case 0x04: return "マウス中";
    case 0x05: return "マウス戻る";
    case 0x06: return "マウス進む";
    case 0x08: return "Backspace";
    case 0x09: return "Tab";
    case 0x0D: return "Enter";
    case 0x13: return "Pause";
    case 0x14: return "CapsLock";
    case 0x15: return "カナ";
    case 0x19: return "漢字";
    case 0x1C: return "変換";
    case 0x1D: return "無変換";
    case 0x1B: return "Esc";
    case 0x20: return "Space";
    case 0x21: return "PageUp";
    case 0x22: return "PageDown";
    case 0x23: return "End";
    case 0x24: return "Home";
    case 0x25: return "Left";
    case 0x26: return "Up";
    case 0x27: return "Right";
    case 0x28: return "Down";
    case 0x2D: return "Insert";
    case 0x2C: return "PrintScreen";
    case 0x2E: return "Delete";
    case 0x6A: return "テンキー *";
    case 0x6B: return "テンキー +";
    case 0x6C: return "テンキー -";
    case 0x6D: return "テンキー区切り";
    case 0x6E: return "テンキー .";
    case 0x6F: return "テンキー /";
    case 0x90: return "NumLock";
    case 0x91: return "ScrollLock";
    case 0xA0: return "左Shift";
    case 0xA1: return "右Shift";
    case 0xA2: return "左Ctrl";
    case 0xA3: return "右Ctrl";
    case 0xA4: return "左Alt";
    case 0xA5: return "右Alt";
    case 0xBA: return ";";
    case 0xBB: return "=";
    case 0xBC: return ",";
    case 0xBD: return "-";
    case 0xBE: return ".";
    case 0xBF: return "/";
    case 0xC0: return "`";
    case 0xDB: return "[";
    case 0xDC: return "\\";
    case 0xDD: return "]";
    case 0xDE: return "'";
    case 0xDF: return "半角/全角";
    case 0xE2: return "ろ (OEM)";
    default: break;
    }
    if (key >= 'A' && key <= 'Z') return std::string(1, static_cast<char>(key));
    if (key >= '0' && key <= '9') return std::string(1, static_cast<char>(key));
    if (key >= 0x60 && key <= 0x69) {
        std::string name = "テンキー ";
        name.push_back(static_cast<char>('0' + (key - 0x60)));
        return name;
    }
    if (key >= 0x70 && key <= 0x87) {
        return "F" + std::to_string(key - 0x70 + 1);
    }
    // Explicit unknown label. Raw VK numbers must never be the primary label.
    return "不明なキー";
}

inline std::string hotkeyDisplayName(unsigned key, unsigned modifiers) {
    if (!key) return "未設定";
    std::string out;
    if (modifiers == anyModifiers) out = "修飾キー不問 + ";
    else if (modifiers > anyModifiers) out = "修飾キー不明 + ";
    else out = std::string(hotkeyModifierPrefix(modifiers));
    out += keyDisplayName(key);
    return out;
}

inline bool commandKeysCaptureAllowed(unsigned key) noexcept {
    // Keep the UI's capture policy in lockstep with the runtime's safeKey: the
    // shared named-key universe (letters, digits, F1-F24, OEM/JIS punctuation,
    // numpad, navigation, IME keys) minus the reserved set, so every accepted
    // key also has a human-readable name above.
    return commandKeySafeKey(key);
}

} // namespace praxis::companion
