#include "core/BlockInfoPolicy.h"
#include "core/InformationPolicy.h"
#include <iostream>
#include <stdexcept>
#include <string>
using namespace praxis::companion;
namespace {
BlockInfoInput block(std::string name, std::string display, std::vector<std::string> states = {},
                     std::optional<int> hardness = std::nullopt) {
    BlockInfoInput in;
    in.name = std::move(name);
    in.displayName = std::move(display);
    in.states = std::move(states);
    in.hardness = hardness;
    return in;
}
}
int main() {
    unsigned checks = 0;
    auto require = [&](bool good, char const* why) {
        ++checks;
        if (!good) throw std::runtime_error(why);
    };
    try {
        // 1) default: display name wins, nothing invented
        {
            BlockInfoOptions o;
            require(validBlockInfoOptions(o), "default options valid");
            auto in = block("minecraft:stone", "Stone", {}, 15);
            require(blockInfoTitle(in, o) == "Stone", "display name used");
            require(blockInfoLine(in, o) == "Stone (1.5)", "hardness formatted");
        }
        // 2) raw name when no display name
        {
            BlockInfoOptions o;
            auto in = block("minecraft:oak_stairs", "", {}, std::nullopt);
            require(blockInfoTitle(in, o) == "minecraft:oak_stairs", "raw name kept");
            require(blockInfoLine(in, o) == "minecraft:oak_stairs", "no hardness when unknown");
        }
        // 2b) the observer title and ordinary/long registry names survive the
        // data path intact; the panel, not the title extractor, owns rendering
        // width. This is the exact string the live client reported as ending in
        // "observe".
        {
            BlockInfoOptions o;
            auto observer = block("minecraft:observer", "");
            require(blockInfoTitle(observer, o) == "minecraft:observer",
                "observer identifier keeps its final character");
            require(blockInfoLineWithDistance(observer, o, 2.34, true)
                    == "minecraft:observer 2.3m",
                "observer line with distance is complete");
            auto localized = block("minecraft:observer", "\xe8\xa6\xb3\xe5\xaf\x9f\xe8\x80\x85");
            require(blockInfoTitle(localized, o) == "\xe8\xa6\xb3\xe5\xaf\x9f\xe8\x80\x85",
                "localized observer title is preserved");
            auto longName = block("example:very_long_custom_registry_observer_name", "");
            require(blockInfoTitle(longName, o).size()
                    == std::string("example:very_long_custom_registry_observer_name").size(),
                "a longer registry identifier is not shortened by title extraction");
        }
        // 3) states are appended up to maxParts, control characters dropped
        {
            BlockInfoOptions o;
            o.maxParts = 2;
            auto in = block("minecraft:oak_stairs", "Oak Stairs",
                            {"facing=north", "half=bottom", "waterlogged=false"}, std::nullopt);
            auto line = blockInfoLine(in, o);
            require(line.find("facing=north") != std::string::npos, "first state kept");
            require(line.find("half=bottom") != std::string::npos, "second state kept");
            require(line.find("waterlogged") == std::string::npos, "maxParts respected");
        }
        {
            BlockInfoOptions o;
            auto in = block("minecraft:stone", "Stone", {"bad\nstate", "ok=1"});
            auto line = blockInfoLine(in, o);
            require(line.find('\n') == std::string::npos, "newline never injected");
            require(line.find("ok=1") != std::string::npos, "valid state kept");
        }
        // 4) air is never shown; unknown everything still yields a safe title
        {
            BlockInfoOptions o;
            BlockInfoInput air;
            air.air = true;
            require(!blockInfoVisible(air, o), "air not visible");
            BlockInfoInput nothing;
            require(!blockInfoVisible(nothing, o), "nameless block not visible");
            require(blockInfoTitle(nothing, o) == "?", "fallback title");
        }
        // 5) the line is bounded on a UTF-8 boundary, never mid-code-point
        {
            BlockInfoOptions o;
            o.maxParts = 4;
            auto in = block("minecraft:x", std::string(200, 'n'),
                            {std::string(40, 'a'), std::string(40, 'b')});
            require(blockInfoLine(in, o).size() <= blockInfoMaxLine, "line bounded");
            std::string japaneseName;
            for (int i = 0; i < 40; ++i) japaneseName += "\xe8\xa6\xb3";
            auto validUtf8 = [](std::string const& value) {
                for (std::size_t i = 0; i < value.size();) {
                    unsigned char const lead = static_cast<unsigned char>(value[i]);
                    std::size_t length = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2
                        : (lead >> 4) == 0xe ? 3 : (lead >> 3) == 0x1e ? 4 : 0;
                    if (!length || i + length > value.size()) return false;
                    for (std::size_t n = 1; n < length; ++n)
                        if ((static_cast<unsigned char>(value[i + n]) & 0xc0) != 0x80) return false;
                    i += length;
                }
                return true;
            };
            auto japanese = block("minecraft:x", japaneseName);
            auto truncated = blockInfoLine(japanese, o);
            require(truncated.size() <= blockInfoMaxLine, "multibyte line bounded by bytes");
            require(validUtf8(truncated),
                "multibyte truncation ends on a complete UTF-8 code point");
            auto entity = blockInfoEntityLine(japaneseName, true, 1, 2, 1.0, false, true);
            require(entity.size() <= blockInfoMaxLine && validUtf8(entity),
                "entity line truncation is UTF-8 safe");
        }
        // 6) invalid options fail closed
        {
            BlockInfoOptions o;
            o.maxParts = 0;
            require(!validBlockInfoOptions(o), "zero maxParts rejected");
            o.maxParts = blockInfoMaxParts + 1;
            require(!validBlockInfoOptions(o), "too many parts rejected");
            BlockInfoInput in = block("minecraft:stone", "Stone");
            require(!blockInfoVisible(in, o), "invalid options hide the overlay");
        }
        // 7) entity lines use only measured fields
        {
            require(blockInfoEntityLine("Zombie", true, 12, 20, 3.24, true, true) == "Zombie HP 12/20 3.2m",
                    "entity name, health and distance formatted");
            require(blockInfoEntityLine("Cow", true, 10, 0, -1.0, true, true) == "Cow",
                    "unknown maximum health and distance are omitted");
            require(blockInfoEntityLine("", false, 0, 0, 1.0, true, false) == "? (dead)",
                    "nameless dead entity stays explicit and bounded");
            require(blockInfoEntityLine(std::string(200, 'e'), true, 1, 2, 1.0, false, true).size() <= blockInfoMaxLine,
                    "entity line is bounded");
        }
        // 8) the new presentation options stay in the validated range
        {
            InformationOptions info;
            require(validInformationOptions(info), "default crosshair presentation valid");
            info.blockInfoMaxParts = 0;
            require(!validInformationOptions(info), "zero crosshair state limit rejected");
            info.blockInfoMaxParts = 7;
            require(!validInformationOptions(info), "oversized crosshair state limit rejected");
            info.blockInfoMaxParts = 4;
            require(!info.blockInfoShowId,
                    "registry id display defaults off like upstream Jade");
            require(!info.blockInfoShowStates,
                    "raw block properties default off like Jade debug provider");
        }
        // 9) client-thread snapshot invalidation: same world, recent only
        {
            require(blockInfoSnapshotFresh(7, 7, 1000, 1400),
                    "recent snapshot in the current world is usable");
            require(!blockInfoSnapshotFresh(7, 8, 1000, 1100),
                    "snapshot from a previous world is rejected");
            require(!blockInfoSnapshotFresh(0, 0, 1000, 1100),
                    "unpublished generation zero is rejected");
            require(!blockInfoSnapshotFresh(7, 7, 1000, 1501),
                    "stale snapshot is rejected");
            require(!blockInfoSnapshotFresh(7, 7, 1000, 900),
                    "future timestamp is rejected");
        }
        std::cout << checks << " BlockInfoPolicy checks passed\n";
    } catch (std::exception const& e) {
        std::cerr << "BlockInfoPolicy FAILED after " << checks << " checks: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
