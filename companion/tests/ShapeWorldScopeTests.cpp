#include "core/ShapeWorldScope.h"
#include <iostream>
#include <stdexcept>
#include <string>

using namespace praxis::companion;

int main() {
    int checks = 0;
    auto require = [&](bool value, char const* message) {
        ++checks;
        if (!value) throw std::runtime_error(message);
    };

    try {
        require(makeShapeWorldKey("", "", 0).empty(), "no identity means no bucket");
        auto keyA = makeShapeWorldKey("level-a", "Alpha", 0);
        auto keyANether = makeShapeWorldKey("level-a", "Alpha", 1);
        auto keyB = makeShapeWorldKey("level-b", "Beta", 0);
        require(keyA == "level-a|0", "level id is the canonical identity");
        require(keyANether == "level-a|1", "dimension is part of the key");
        require(keyA != keyANether && keyA != keyB, "world and dimension keys are isolated");
        require(makeShapeWorldKey("", "OnlyName", 2) == "OnlyName|2",
            "level name is the fallback identity");
        require(makeShapeWorldKey("a|b/c", "x", 0) == "a_b_c|0",
            "separator characters are sanitised");
        require(makeShapeWorldKey(std::string(400, 'x'), "", 0).empty(),
            "overlong identity is rejected rather than truncated into a collision");
        require(shapeDimensionName(0) == "オーバーワールド"
            && shapeDimensionName(1) == "ネザー" && shapeDimensionName(2) == "エンド",
            "dimension labels");
        require(makeShapeWorldLabel("Alpha", 1).find("ネザー") != std::string::npos,
            "bucket label names the dimension");

        ShapeOverlayOptions options;
        options.enabled = true;
        options.shapes[0].name = "circle";
        options.shapes[0].radius = 7.0f;

        ShapeWorldRegistry registry;
        require(registry.size() == 0, "registry starts empty");
        require(registry.put(keyA, "Alpha / Overworld", 0, options), "first bucket accepted");
        require(registry.put(keyANether, "Alpha / Nether", 1, options), "second bucket accepted");
        require(registry.size() == 2, "buckets are counted independently");

        auto loaded = registry.find(keyA);
        require(loaded && loaded->shapes[0].radius == 7.0f, "bucket round-trip");
        require(!registry.find(keyB), "unknown world is not fabricated");

        // Overwriting one bucket must not touch the other world/dimension.
        ShapeOverlayOptions changed = options;
        changed.shapes[0].radius = 12.0f;
        require(registry.put(keyA, "Alpha / Overworld", 0, changed), "overwrite accepted");
        require(registry.find(keyA)->shapes[0].radius == 12.0f, "overwritten value visible");
        require(registry.find(keyANether)->shapes[0].radius == 7.0f,
            "sibling dimension keeps its own value");

        // A world reset persists an explicit empty list instead of erasing the
        // bucket (which a later profile flush would immediately repopulate).
        ShapeOverlayOptions empty;
        require(registry.put(keyA, "Alpha / Overworld", 0, empty), "empty reset persists");
        require(registry.find(keyA).has_value() && registry.find(keyA)->shapes[0].name.empty(),
            "reset bucket is still isolated and readable");
        registry.put(keyA, "Alpha / Overworld", 0, changed);

        ShapeOverlayOptions invalid = options;
        invalid.shapes[0].radius = 0.0f;
        require(!registry.put(keyB, "Beta / Overworld", 0, invalid),
            "invalid options are refused at the boundary");
        require(!registry.put("noseparator", "Bad", 0, options), "malformed key is refused");

        require(registry.erase(keyA), "erase existing bucket");
        require(!registry.find(keyA) && registry.find(keyANether), "erase is scoped");
        require(!registry.erase(keyA), "erasing twice is a no-op");

        // Capacity is a defensible resource bound, not an unbounded map.
        ShapeWorldRegistry full;
        for (std::size_t i = 0; i < maxShapeWorldBuckets; ++i)
            require(full.put("world-" + std::to_string(i) + "|0", "World", 0, options),
                "capacity fill accepted");
        require(full.size() == maxShapeWorldBuckets, "capacity reached");
        require(!full.put("overflow|0", "Overflow", 0, options), "capacity overflow refused");

        // Lifecycle: save A/0, switch to A/1, switch back and read A/0.
        ShapeWorldRegistry lifecycle;
        ShapeOverlayOptions a = options;
        a.shapes[0].name = "a";
        ShapeOverlayOptions nether = options;
        nether.shapes[0].name = "nether";
        lifecycle.put(keyA, "Alpha", 0, a);
        lifecycle.put(keyANether, "Alpha", 1, nether);
        require(lifecycle.find(keyANether)->shapes[0].name == "nether",
            "dimension switch reads the destination bucket");
        require(lifecycle.find(keyA)->shapes[0].name == "a",
            "returning to the first dimension restores its own list");

        std::cout << "MiniHUD world/dimension scope checks: " << checks << " PASS\n";
        return 0;
    } catch (std::exception const& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
