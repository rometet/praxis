#include "core/SlimeChunk.h"
#include "core/TechnicalOverlayPolicy.h"
#include "core/FastBlockPlacementPolicy.h"
#include "core/ShapeOverlayGeometry.h"
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace praxis::companion;

int main() {
    int checks = 0;
    auto require = [&](bool value, char const* message) {
        ++checks;
        if (!value) throw std::runtime_error(message);
    };

    try {
        // Published slime-finder-pe golden fixtures (MCPE algorithm).
        require(isBedrockSlimeChunk(-1, 0), "slime fixture (-1,0)");
        require(isBedrockSlimeChunk(109, 3), "slime fixture (109,3)");
        require(!isBedrockSlimeChunk(0, 0), "non-slime fixture (0,0)");
        require(!isBedrockSlimeChunk(110, 3), "non-slime fixture (110,3)");
        require(!isBedrockSlimeChunk(0, 0) && !isBedrockSlimeChunk(0, 0),
            "slime predicate is deterministic");
        require(bedrockSlimeChunkSeed(-1, 0) == 0xE0E0E0E1u,
            "negative chunk coordinate wraps to uint32 before multiply");
        require(bedrockSlimeChunkSeed(1, 0) != bedrockSlimeChunkSeed(-1, 0),
            "sign matters: (-1,0) and (1,0) are different seeds");

        // Roughly one chunk in ten, and no crash for far negative coordinates.
        std::size_t slime = 0, total = 0;
        for (int x = -64; x < 64; ++x) {
            for (int z = -64; z < 64; ++z) {
                slime += isBedrockSlimeChunk(x, z) ? 1u : 0u;
                ++total;
            }
        }
        require(total == 16384, "slime density sample size");
        require(slime > 1400 && slime < 1900, "slime density stays near ten percent");
        require(isBedrockSlimeChunk(-30000000, 30000000) == isBedrockSlimeChunk(-30000000, 30000000),
            "extreme coordinates remain deterministic");

        // Heightmap colour ramp semantics: low is blue, high is warm.
        auto const low = heightmapRampColor(0, 0, 100);
        auto const high = heightmapRampColor(100, 0, 100);
        auto const channel = [](std::uint32_t c, int shift) { return (c >> shift) & 0xffu; };
        require(channel(low, 16) > channel(high, 16), "height ramp: low has more blue");
        require(channel(high, 0) > channel(low, 0), "height ramp: high has more red");
        HeightmapOverlayOptions hmap;
        hmap.opacity = 0.5f;
        require(((heightmapColor(50, 0, 100, hmap) >> 24) & 0xffu) == 128,
            "heightmap alpha comes from configured opacity");
        hmap.colorMode = 1;
        hmap.flatColor = 0x00112233u;
        require((heightmapColor(50, 0, 100, hmap) & 0x00ffffffu) == 0x00112233u,
            "flat heightmap colour is preserved");

        // Bedrock simulation-distance table.
        auto const sim4 = bedrockSpawnRanges(4);
        require(sim4.maxSpawn == 44.0 && sim4.immediateDespawn == 44.0
            && !sim4.taxicabLimited, "simulation 4 uses the 44-block sphere");
        auto const sim6 = bedrockSpawnRanges(6);
        require(sim6.maxSpawn == 128.0 && sim6.immediateDespawn == 128.0
            && sim6.taxicabLimited && sim6.taxicabChunkLimit == 5,
            "simulation 6 adds the n-1 taxicab cap");
        auto const sim12 = bedrockSpawnRanges(12);
        require(sim12.taxicabChunkLimit == 11, "simulation 12 taxicab cap");
        require(bedrockSpawnRanges(2).maxSpawn == 44.0, "simulation distance clamps at 4");

        std::vector<BorderLine> lines;
        appendTaxicabDiamond(lines, 100, 0.5, 64.0, 0.5, 80.0, 0xFF00FF00u);
        require(lines.size() == 4, "taxicab boundary is four edges");
        require(lines[0].x1 == 0.5f && lines[0].z1 == 80.5f, "taxicab corner coordinates");
        lines.clear();
        appendSimulationChunkGrid(lines, 1000, 0, 0, 1, 64.0f, 0xFFFFFFFFu);
        require(lines.size() == 20, "taxicab chunk grid: 5 chunks * 4 lines");

        lines.clear();
        appendSlimeChunkBox(lines, 1000, -1, -2, -64, 320, true, 0xFF00FF00u, 0x8000FF00u);
        require(lines.size() == 14, "slime chunk box with volume mid-line");
        require(lines[0].x0 == -16.0f && lines[0].z0 == -32.0f, "negative slime chunk origin");
        require(lines[0].y0 == -64.0f && lines[0].y1 == 320.0f, "slime chunk vertical extent");

        lines.clear();
        appendStructureBox(lines, 1000, 10, 20, 30, 20, 30, 40, 0.01f, 0xFFFFFFFFu);
        require(lines.size() == 12, "structure box wireframe");
        require(lines[0].x0 == 9.99f, "structure box expansion");

        // BlockGrid ALL: 3 * (2r+1)^2 lattice lines for a cube.
        auto isAirFlat = [](int, int y, int) { return y != 0; };
        lines.clear();
        auto stats = appendBlockGrid3D(lines, 100000, 0, 0, 0, 2, 1,
            BlockGridMode::All, 0.0f, 0xFFFFFFFFu, isAirFlat);
        require(lines.size() == 55, "ALL grid lattice line count");
        require(!stats.truncated, "ALL grid not truncated");

        // NON_AIR: the fake floor is 5x5 blocks at y=0.
        lines.clear();
        stats = appendBlockGrid3D(lines, 100000, 0, 0, 0, 2, 1,
            BlockGridMode::NonAir, 0.0f, 0xFFFFFFFFu, isAirFlat);
        require(stats.blocks == 25 && lines.size() == 300,
            "NON_AIR outlines every non-air block");
        require(stats.cellsRead == 75, "NON_AIR reads the whole bounded cube");

        // ADJACENT: the air layers directly above and below the floor qualify,
        // but the floor itself does not.
        lines.clear();
        stats = appendBlockGrid3D(lines, 100000, 0, 0, 0, 2, 1,
            BlockGridMode::Adjacent, 0.0f, 0xFFFFFFFFu, isAirFlat);
        require(stats.blocks == 50 && lines.size() == 600,
            "ADJACENT outlines air cells touching non-air");
        require(stats.cellsRead == 75, "ADJACENT reads the whole bounded cube");

        // Budget is explicit, never a silent partial shape.
        lines.clear();
        stats = appendBlockGrid3D(lines, 100, 0, 0, 0, 2, 1,
            BlockGridMode::NonAir, 0.0f, 0xFFFFFFFFu, isAirFlat);
        require(stats.truncated, "tight block-grid budget reports truncation");
        require(lines.size() <= 100, "tight block-grid budget is respected");

        // Multiplayer per-target fence: movement to a new target re-arms after
        // the cadence, duplicate pending targets are rejected, and expiry does
        // not permanently disable the feature.
        {
            FastPlacementPendingFence fence;
            require(!fence.admit(0, 10, 0, 0, 0, 1), "fence requires a world");
            require(fence.admit(7, 10, 10, 0, 10, 1, 3), "first target admitted");
            require(!fence.admit(7, 11, 11, 0, 10, 1, 3), "cadence floor rejects 1 tick later");
            require(fence.admit(7, 13, 20, 0, 20, 1, 3), "new target admitted after moving");
            require(!fence.admit(7, 16, 20, 0, 20, 1, 3), "same pending target is a duplicate");
            require(fence.admit(7, 80, 20, 0, 20, 1, 3), "expired target can be re-armed");
            FastPlacementPendingFence reset;
            require(reset.admit(9, 1, 1, 2, 3, 0, 3), "fresh world admits after reset");
        }

        // MiniHUD face budget: an ordinary radius-16 sphere/cylinder must not
        // be clipped by the old 1024-face default. Auto mode derives the exact
        // requirement; manual mode still honours the user's cap.
        {
            ShapeOverlayOptions options;
            options.enabled = true;
            options.shapes.clear();
            ShapeDefinition sphere;
            sphere.name = "r16"; sphere.kind = static_cast<int>(ShapeKind::Sphere);
            sphere.radius = 16.f; sphere.height = 16.f; sphere.followPlayer = true;
            options.shapes.push_back(sphere);
            auto const autoSphere = makeShapeGeometry(0.f, 64.f, 0.f, options);
            require(autoSphere.requestedFaces > 1024, "radius-16 sphere needs more than 1024 faces");
            require(autoSphere.faces == autoSphere.requestedFaces,
                "automatic budget draws the complete radius-16 sphere");
            require(!autoSphere.faceLimitReached, "automatic sphere is not reported as truncated");

            options.shapes[0].kind = static_cast<int>(ShapeKind::Cylinder);
            auto const autoCylinder = makeShapeGeometry(0.f, 64.f, 0.f, options);
            require(autoCylinder.faces == autoCylinder.requestedFaces
                && autoCylinder.requestedFaces > 1024,
                "automatic budget draws the complete radius-16 cylinder");

            options.autoFaceBudget = false;
            options.lineBudget = 1024;
            auto const manual = makeShapeGeometry(0.f, 64.f, 0.f, options);
            require(manual.faces == 1024 && manual.requestedFaces > 1024
                && manual.faceLimitReached,
                "manual face cap still truncates and reports the exact request");

            options.autoFaceBudget = true;
            options.shapes[0].kind = static_cast<int>(ShapeKind::Sphere);
            options.shapes[0].radius = 64.f;
            auto const huge = makeShapeGeometry(0.f, 64.f, 0.f, options);
            require(huge.faces == maxAutoShapeFaces && huge.faceLimitReached,
                "shapes beyond the hard cap are LOD-clipped and warned");

            ShapeOverlayOptions disabled;
            disabled.enabled = false;
            auto const off = makeShapeGeometry(0.f, 64.f, 0.f, disabled);
            require(off.faces == 0 && off.requestedFaces == 0,
                "disabled MiniHUD draws no shape faces");
        }

        std::cout << "TechnicalOverlayTests: " << checks << " checks passed\n";        return 0;
    } catch (std::exception const& error) {
        std::cerr << "TechnicalOverlayTests failed: " << error.what() << "\n";
        return 1;
    }
}
