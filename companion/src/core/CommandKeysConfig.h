#pragma once
// Persisted CommandKeys profile: the named "commandKeys" document described in
// CommandKeysOptions.h ("The runtime adapter saves these under a named
// "commandKeys" object, not under legacy numbered Feature slots").
//
// Why a FLAT schema: the pinned SDK serializer/deserializer round-trips nested
// structs (inventorySortOptions) but not a vector of structs -- a populated
// `bindings: [{...}]` makes decodeRuntimeConfig reject the whole file, while an
// empty array loads. Each macro is therefore stored as parallel scalars plus a
// command list, which every other field of this config already proves works.
//
// Capacity is the full runtime capacity (32 macros x 8 command lines). The
// original schema only had 8 slots / 4 lines; layoutVersion == 2 marks the new
// exact-modifier/hold/conflict schema. ConfigCodec pads and migrates old
// documents in place, so no saved macro is silently truncated.
#include "core/CommandKeysOptions.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace praxis::companion {

inline constexpr unsigned commandKeysSchemaVersion = 2;
inline constexpr unsigned commandKeysSlots = commandKeyMacroMax;      // 32 macros
inline constexpr unsigned commandKeysCommandsMax = commandKeyPayloadsMax; // 8 steps

struct CommandKeysConfig {
    // 2 = exact modifiers (0 means "no modifier", 8 means "Any"), per-macro
    // hold behavior and conflict policy. Loaded old documents are migrated by
    // ConfigCodec::decodeRuntimeConfig before decoding.
    unsigned layoutVersion{commandKeysSchemaVersion};
    // Normal persisted ON/OFF. Defaults OFF on a fresh profile.
    bool enableOnStart{};
    // Per macro slot: name, virtual key, modifiers, mode, delay, repeats.
    std::array<std::string, commandKeysSlots> names{};
    std::array<int, commandKeysSlots> keys{};
    std::array<unsigned, commandKeysSlots> modifiers{};
    std::array<unsigned, commandKeysSlots> modes{};
    std::array<unsigned, commandKeysSlots> delays{};
    std::array<unsigned, commandKeysSlots> repeats{};
    // Commands for the same slot, joined by '\n'. One string per slot keeps the
    // document scalar-only; empty means "no active macro in this slot".
    std::array<std::string, commandKeysSlots> commands{};
    // Repeat mode only: true = stop when the key is released.
    std::array<bool, commandKeysSlots> holds{};
    // CommandKeyConflictPolicy (Ignore/Both/Suppress) for this macro.
    std::array<unsigned, commandKeysSlots> conflicts{};
    bool operator==(CommandKeysConfig const&) const = default;
};

inline std::vector<std::string_view> splitCommandKeys(std::string_view text) noexcept {
    std::vector<std::string_view> out;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t next = text.find('\n', start);
        auto piece = text.substr(start, next == std::string_view::npos ? std::string_view::npos
                                                                      : next - start);
        if (!piece.empty()) out.push_back(piece);
        if (next == std::string_view::npos) break;
        start = next + 1;
    }
    return out;
}

inline std::string joinCommandKeys(std::span<std::string const> payloads) {
    std::string joined;
    for (std::size_t i = 0; i < payloads.size(); ++i) {
        if (i) joined.push_back('\n');
        joined += payloads[i];
    }
    return joined;
}

// Bound methods keep the struct comparable and the call sites short.
inline unsigned commandKeysConfigBindingCount(CommandKeysConfig const& c) noexcept {
    unsigned n = 0;
    for (unsigned slot = 0; slot < commandKeysSlots; ++slot)
        if (c.keys[slot] > 0 && !c.names[slot].empty() && !c.commands[slot].empty()) ++n;
    return n;
}
inline bool validCommandKeysConfig(CommandKeysConfig const& config) noexcept {
    if (config.layoutVersion != commandKeysSchemaVersion) return false;
    unsigned bindings = 0;
    for (unsigned slot = 0; slot < commandKeysSlots; ++slot) {
        // A cleared key is an inactive draft: the UI may keep a name/command
        // while the user is choosing a new key. It is neither saved as an
        // armed macro nor rejected as a malformed profile.
        if (config.keys[slot] == 0) continue;
        if (config.keys[slot] < 0 || config.keys[slot] > 255) return false;
        auto const& name = config.names[slot];
        auto const& command = config.commands[slot];
        if (name.empty() || name.size() > commandKeyNameLengthMax) return false;
        if (!validModifiers(config.modifiers[slot])) return false;
        if (!validCommandKeyMode(static_cast<CommandKeyMode>(config.modes[slot]))) return false;
        if (config.conflicts[slot] > 2) return false;
        unsigned const delay = config.delays[slot] ? config.delays[slot] : 250u;
        if (!commandKeyDelayInRange(delay)) return false;
        unsigned const repeats = config.repeats[slot] ? config.repeats[slot] : 1u;
        if (!repeats || repeats > commandKeyRepeatMax) return false;
        auto const steps = splitCommandKeys(command);
        if (steps.empty() || steps.size() > commandKeysCommandsMax) return false;
        for (auto step : steps)
            if (!validCommandKeyText(step)) return false;
        for (unsigned char c : name)
            if (c < 0x20 || c == 0x7f) return false;
        auto const mode = static_cast<CommandKeyMode>(config.modes[slot]);
        if (mode == CommandKeyMode::Type && steps.size() != 1) return false;
        if (mode != CommandKeyMode::Repeat && repeats != 1) return false;
        if (steps.size() * repeats > commandKeyRateActionsMax) return false;
        ++bindings;
    }
    return bindings <= commandKeyMacroMax;
}


inline std::vector<CommandKeyMacro> commandKeysFromConfig(CommandKeysConfig const& config) {
    std::vector<CommandKeyMacro> macros;
    if (config.layoutVersion != commandKeysSchemaVersion) return macros;
    for (unsigned slot = 0; slot < commandKeysSlots; ++slot) {
        if (config.keys[slot] <= 0
            || config.names[slot].empty() || config.commands[slot].empty()) continue;
        CommandKeyMacro m;
        m.name = config.names[slot];
        // Exact persisted value: 0 = no modifier, 8 = Any. Never rewrite a
        // stored 0 to Any (the old schema did that and changed user hotkeys).
        m.hotkey = HotkeyChord{static_cast<unsigned>(config.keys[slot]),
                               config.modifiers[slot], 1};
        m.mode = static_cast<CommandKeyMode>(config.modes[slot]);
        m.conflict = static_cast<CommandKeyConflictPolicy>(config.conflicts[slot]);
        for (auto step : splitCommandKeys(config.commands[slot]))
            m.payloads.emplace_back(step);
        m.delayMs = config.delays[slot] ? config.delays[slot] : 250u;
        m.repeats = config.repeats[slot] ? config.repeats[slot] : 1u;
        m.repeatWhileHeld = config.holds[slot];
        macros.push_back(std::move(m));
    }
    return macros;
}

// Editing view: unlike the runtime projection, a macro whose key was cleared is
// still shown so the user can assign a new key or delete it explicitly.
inline std::vector<CommandKeyMacro> commandKeysUiFromConfig(CommandKeysConfig const& config) {
    std::vector<CommandKeyMacro> macros;
    if (config.layoutVersion != commandKeysSchemaVersion) return macros;
    for (unsigned slot = 0; slot < commandKeysSlots; ++slot) {
        if (config.names[slot].empty() && config.commands[slot].empty()
            && config.keys[slot] <= 0) continue;
        CommandKeyMacro m;
        m.name = config.names[slot];
        m.hotkey = HotkeyChord{static_cast<unsigned>(std::max(config.keys[slot], 0)),
                               config.modifiers[slot], 1};
        m.mode = static_cast<CommandKeyMode>(config.modes[slot]);
        m.conflict = static_cast<CommandKeyConflictPolicy>(config.conflicts[slot]);
        for (auto step : splitCommandKeys(config.commands[slot]))
            m.payloads.emplace_back(step);
        m.delayMs = config.delays[slot] ? config.delays[slot] : 250u;
        m.repeats = config.repeats[slot] ? config.repeats[slot] : 1u;
        m.repeatWhileHeld = config.holds[slot];
        macros.push_back(std::move(m));
    }
    return macros;
}

// Inverse conversion used by the UI's auto-save path. A cleared hotkey is a
// valid persisted draft (the runtime projection skips it), but names/payloads
// still have to be well formed. Returns false instead of silently truncating
// when a draft exceeds the supported 32x8 capacity.
inline bool commandKeysConfigFromMacros(std::span<CommandKeyMacro const> macros,
                                        bool enableOnStart,
                                        CommandKeysConfig& out) {
    if (macros.size() > commandKeysSlots) return false;
    CommandKeysConfig next;
    next.enableOnStart = enableOnStart;
    for (std::size_t i = 0; i < macros.size(); ++i) {
        auto const& m = macros[i];
        if (m.name.empty() || m.name.size() > commandKeyNameLengthMax
            || m.payloads.empty() || m.payloads.size() > commandKeysCommandsMax)
            return false;
        for (unsigned char c : m.name)
            if (c < 0x20 || c == 0x7f) return false;
        for (auto const& payload : m.payloads)
            if (!validCommandKeyText(payload)) return false;
        if (m.hotkey.key != 0 && !validCommandKeyMacro(m)) return false;
        if (m.hotkey.key == 0 && !validCommandKeyMode(m.mode)) return false;
        if (m.hotkey.key == 0
            && !validCommandKeyConflictPolicy(m.conflict)) return false;
        next.names[i] = m.name;
        next.keys[i] = static_cast<int>(m.hotkey.key);
        next.modifiers[i] = m.hotkey.modifiers;
        next.modes[i] = static_cast<unsigned>(m.mode);
        next.delays[i] = m.delayMs;
        next.repeats[i] = m.repeats;
        next.commands[i] = joinCommandKeys(m.payloads);
        next.holds[i] = m.repeatWhileHeld;
        next.conflicts[i] = static_cast<unsigned>(m.conflict);
    }
    if (!validCommandKeysConfig(next)) return false;
    out = std::move(next);
    return true;
}

} // namespace praxis::companion
