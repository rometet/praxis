#include "core/CommandKeysConfig.h"
#include "gui/KeyText.h"
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>
using namespace praxis::companion;
namespace {
void put(CommandKeysConfig& c, unsigned slot, std::string name, int key, std::string commands,
         unsigned modifiers = anyModifiers, unsigned mode = 0) {
    c.names[slot] = std::move(name);
    c.keys[slot] = key;
    c.modifiers[slot] = modifiers;
    c.modes[slot] = mode;
    c.commands[slot] = std::move(commands);
}
}
int main() {
    unsigned checks = 0;
    auto require = [&](bool good, char const* why) {
        ++checks;
        if (!good) throw std::runtime_error(why);
    };
    try {
        // 1) default profile: off and valid, nothing armed
        {
            CommandKeysConfig c;
            require(!c.enableOnStart, "default off");
            require(c.layoutVersion == commandKeysSchemaVersion, "current layout marker");
            require(commandKeysSlots == 32 && commandKeysCommandsMax == 8, "full runtime capacity");
            require(validCommandKeysConfig(c), "empty profile valid");
            require(commandKeysFromConfig(c).empty(), "no macros from an empty profile");
        }
        // 2) the harness profile: Ctrl+Shift+G sends the score command once
        {
            CommandKeysConfig c;
            c.enableOnStart = true;
            put(c, 0, "qa", 0x47, "/scoreboard players set @s dsh_qa 7",
                encodeModifiers(true, true, false));
            require(validCommandKeysConfig(c), "harness profile valid");
            auto macros = commandKeysFromConfig(c);
            require(macros.size() == 1, "one macro");
            require(macros[0].name == "qa" && macros[0].hotkey.key == 0x47, "name and key");
            require(macros[0].hotkey.modifiers == 3u, "ctrl+shift");
            require(macros[0].mode == CommandKeyMode::Send, "send mode");
            require(macros[0].payloads.size() == 1, "one step");
            require(macros[0].payloads[0] == "/scoreboard players set @s dsh_qa 7", "payload");
            require(!macros[0].repeatWhileHeld, "hold behavior preserved");
            require(validCommandKeyProfile(macros), "runtime accepts it");
        }
        // 3) a multi-step macro is a newline-joined command list (8 = max)
        {
            CommandKeysConfig c;
            put(c, 0, "eight", 0x48,
                "/say 1\n/say 2\n/say 3\n/say 4\n/say 5\n/say 6\n/say 7\n/say 8");
            auto macros = commandKeysFromConfig(c);
            require(macros.size() == 1, "one macro");
            require(macros[0].payloads.size() == 8, "eight steps");
            require(macros[0].payloads[7] == "/say 8", "eighth step");
            require(validCommandKeyProfile(macros), "eight-step macro accepted");
        }
        // 4) several slots stay independent
        {
            CommandKeysConfig c;
            put(c, 0, "a", 0x41, "/say a");
            put(c, 3, "b", 0x42, "/say b");
            auto macros = commandKeysFromConfig(c);
            require(macros.size() == 2, "two macros");
            require(commandKeysConfigBindingCount(c) == 2, "count");
            require(validCommandKeysConfig(c), "two slots valid");
        }
        // 5) invalid slots fail closed, but a cleared key is an inactive draft
        {
            CommandKeysConfig a;
            put(a, 0, "", 0x47, "/say x");
            require(!validCommandKeysConfig(a), "empty name rejected");
            CommandKeysConfig b;
            put(b, 0, "k", 0, "/say x");
            require(validCommandKeysConfig(b), "cleared key is an inactive draft");
            require(commandKeysFromConfig(b).empty(), "cleared key arms nothing");
            auto draftView = commandKeysUiFromConfig(b);
            require(draftView.size() == 1 && draftView[0].hotkey.key == 0
                && draftView[0].name == "k" && draftView[0].payloads[0] == "/say x",
                "editing view keeps a cleared macro for reassignment");
            CommandKeysConfig cleared;
            require(commandKeysConfigFromMacros(draftView, false, cleared)
                && cleared.keys[0] == 0 && cleared.names[0] == "k",
                "cleared draft round-trips through the UI save path");
            require(validCommandKeysConfig(cleared), "cleared persisted draft stays loadable");
            CommandKeysConfig d;
            put(d, 0, "k", 0x47, "bad\nchar\x01");
            require(!validCommandKeysConfig(d), "control character rejected");
            CommandKeysConfig e;
            put(e, 0, "k", 0x47, "/1\n/2\n/3\n/4\n/5\n/6\n/7\n/8\n/9");
            require(!validCommandKeysConfig(e), "nine steps rejected");
            CommandKeysConfig f;
            put(f, 0, "k", 0x47, "/say x", 99);
            require(!validCommandKeysConfig(f), "bad modifiers rejected");
            CommandKeysConfig g;
            put(g, 0, "k", 0x47, "/say x", anyModifiers, 9);
            require(!validCommandKeysConfig(g), "bad mode rejected");
            CommandKeysConfig h;
            put(h, 0, "k", 0x47, "/say x", anyModifiers, 2);
            h.repeats[0] = 65;
            require(!validCommandKeysConfig(h), "repeat limit rejected");
        }
        // 6) splitting/joining is exact: no empty steps, order kept
        {
            auto steps = splitCommandKeys("/a\n\n/b\n");
            require(steps.size() == 2, "empty pieces dropped");
            require(steps[0] == "/a" && steps[1] == "/b", "order kept");
            std::vector<std::string> in{"/a", "/b", "/c"};
            require(joinCommandKeys(in) == "/a\n/b\n/c", "join preserves order");
        }
        // 7) full 32x8 capacity, exact zero-vs-Any modifiers, hold, conflict
        {
            CommandKeysConfig c;
            c.enableOnStart = true;
            for (unsigned slot = 0; slot < commandKeysSlots; ++slot) {
                char name[24]{};
                std::snprintf(name, sizeof(name), "macro%u", slot);
                std::string commands;
                for (unsigned line = 0; line < commandKeysCommandsMax; ++line) {
                    if (line) commands.push_back('\n');
                    commands += "/say " + std::to_string(slot) + "-" + std::to_string(line);
                }
                put(c, slot, name, static_cast<int>('A' + slot % 26), commands,
                    slot % 2 ? anyModifiers : 0u,
                    slot % 3 == 0 ? 2u : 0u);
                c.delays[slot] = 100 + slot;
                c.repeats[slot] = slot % 3 == 0 ? 2u : 1u;
                c.holds[slot] = slot % 3 == 0;
                c.conflicts[slot] = slot % 2 ? 1u : 0u;
            }
            require(validCommandKeysConfig(c), "full 32x8 profile valid");
            auto macros = commandKeysFromConfig(c);
            require(macros.size() == 32, "all 32 macros preserved");
            require(macros[0].hotkey.modifiers == 0u, "exact zero modifier is not Any");
            require(macros[1].hotkey.modifiers == anyModifiers, "explicit Any modifier preserved");
            require(macros[0].repeatWhileHeld && !macros[1].repeatWhileHeld, "hold behavior per macro");
            require(macros[0].conflict == CommandKeyConflictPolicy::Ignore, "conflict policy preserved");
            require(macros[1].conflict == CommandKeyConflictPolicy::Both, "Both conflict policy preserved");
            require(macros[0].payloads.size() == 8, "eight payloads preserved");
            CommandKeysConfig round;
            require(commandKeysConfigFromMacros(macros, c.enableOnStart, round), "inverse conversion accepted");
            require(round == c, "config -> macro -> config is lossless");
        }
        // 8) conflicting chords stay saved but are rejected by runtime arming
        {
            CommandKeysConfig c;
            put(c, 0, "one", 'H', "/say one");
            put(c, 1, "two", 'H', "/say two");
            require(validCommandKeysConfig(c), "conflicting profile remains loadable");
            auto macros = commandKeysFromConfig(c);
            require(!validCommandKeyProfile(macros), "runtime refuses conflicting macro profile");
        }
        // 9) shared human-readable key formatting and capture policy
        {
            require(keyDisplayName('H') == "H", "letter key name");
            require(keyDisplayName(0x31) == "1", "digit key name");
            require(keyDisplayName(0x70) == "F1", "F1 key name");
            require(keyDisplayName(0x79) == "F10", "F10 key name");
            require(keyDisplayName(0x20) == "Space", "Space key name");
            require(keyDisplayName(0x01) == "マウス左", "mouse key name");
            require(keyDisplayName(0) == "未設定", "unbound label");
            require(keyDisplayName(0xFE) == "不明なキー", "unknown label never exposes raw VK");
            require(hotkeyDisplayName('H', 3) == "Ctrl+Shift+H", "modifier chord label");
            require(hotkeyDisplayName('H', 0) == "H", "no-modifier chord label");
            require(hotkeyDisplayName('H', anyModifiers) == "修飾キー不問 + H", "Any chord label");
            require(commandKeysCaptureAllowed('H') && commandKeysCaptureAllowed(0x70)
                && commandKeysCaptureAllowed(0x20), "ordinary keys captureable");
            require(!commandKeysCaptureAllowed(0x79) && !commandKeysCaptureAllowed(0x7A),
                "F10/F11 reserved");
            require(!commandKeysCaptureAllowed(0x01) && !commandKeysCaptureAllowed(0x02),
                "mouse buttons are not CommandKeys chords");
            // Round-2 shared key policy: the same named-key universe as every
            // other Praxis control, not only letters/digits/F1-F9/Space.
            require(commandKeysCaptureAllowed(0x87) && commandKeysCaptureAllowed(0xBA)
                && commandKeysCaptureAllowed(0xDF) && commandKeysCaptureAllowed(0xE2),
                "F24, OEM punctuation and JIS keys are captureable");
            require(commandKeysCaptureAllowed(0x25) && commandKeysCaptureAllowed(0x2D)
                && commandKeysCaptureAllowed(0x6B) && commandKeysCaptureAllowed(0x13),
                "arrows, Insert, numpad operators and Pause are captureable");
            require(!commandKeysCaptureAllowed(0x1B) && !commandKeysCaptureAllowed(0x5B)
                && !commandKeysCaptureAllowed(0x5C) && !commandKeysCaptureAllowed(0xA0)
                && !commandKeysCaptureAllowed(0x16) && !commandKeysCaptureAllowed(0x3C),
                "Esc, Windows keys, modifier keys and unnamed VKs stay excluded");
        }
        std::cout << checks << " CommandKeysConfig checks passed\n";
    } catch (std::exception const& e) {
        std::cerr << "CommandKeysConfig FAILED after " << checks << " checks: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
