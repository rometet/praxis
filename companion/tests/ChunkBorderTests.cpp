#include "core/ChunkBorderGeometry.h"
#include "core/ShapeOverlayGeometry.h"
#include <algorithm>
#include <cmath>
#include <array>
#include <iostream>
#include <stdexcept>

using namespace praxis::companion;

int main() {
    int checks = 0;
    auto require = [&](bool value, char const* message) {
        ++checks;
        if (!value) throw std::runtime_error(message);
    };

    try {
        constexpr std::array positions{-17.0f, -16.0f, -1.0f, 0.0f, 15.0f, 16.0f};
        constexpr std::array expectedChunks{-2, -1, -1, 0, 0, 1};
        for (std::size_t index = 0; index < positions.size(); ++index)
            require(chunkAt(positions[index]) == expectedChunks[index], "signed chunk coordinate");
        ChunkBorderOptions options;
        require(makeChunkBorderLines(-1, 64, -17, options).empty(), "disabled draws nothing");

        options.enabled = true;
        options.lineBudget = 2048;
        auto lines = makeChunkBorderLines(-1, 64, -17, options);

        require(lines.size() == 832, "legacy Praxis geometry has exact line count");
        require(std::all_of(lines.begin(), lines.end(), [](BorderLine const& line) {
            return line.y0 >= kLegacyChunkMinY && line.y0 <= kLegacyChunkMaxY
                && line.y1 >= kLegacyChunkMinY && line.y1 <= kLegacyChunkMaxY;
        }), "legacy world-height span is bounded");
        require(std::any_of(lines.begin(), lines.end(), [](BorderLine const& line) {
            return line.x0 == -16 && line.z0 == -32
                && line.y0 == kLegacyChunkMinY && line.y1 == kLegacyChunkMaxY
                && line.color == kLegacyChunkBlue;
        }), "current chunk corner is legacy blue");

        require(std::any_of(lines.begin(), lines.end(), [](BorderLine const& line) {
            return line.x0 == -16 && line.x1 == 0
                && line.z0 == -32 && line.z1 == -32
                && line.y0 == -62 && line.y1 == -62
                && line.color == kLegacyChunkYellow;
        }), "two-block horizontal grid is legacy yellow");
        require(std::any_of(lines.begin(), lines.end(), [](BorderLine const& line) {
            return line.x0 == -16 && line.x1 == 0
                && line.z0 == -32 && line.z1 == -32
                && line.y0 == -48 && line.y1 == -48
                && line.color == kLegacyChunkBlue;
        }), "sixteen-block horizontal grid is legacy blue");

        require(std::any_of(lines.begin(), lines.end(), [](BorderLine const& line) {
            return line.x0 == -14 && line.x1 == -14
                && line.z0 == -32 && line.z1 == -32
                && line.y0 == kLegacyChunkMinY && line.y1 == kLegacyChunkMaxY
                && line.color == kLegacyChunkYellow;
        }), "two-block face subdivision is legacy yellow");
        require(std::any_of(lines.begin(), lines.end(), [](BorderLine const& line) {
            return line.x0 == -32 && line.z0 == -48
                && line.y0 == kLegacyChunkMinY && line.y1 == kLegacyChunkMaxY
                && line.color == kLegacyChunkRed;
        }), "surrounding chunk corner is legacy red");

        options.lineBudget = 3;
        require(makeChunkBorderLines(0, 64, 0, options).size() == 3,
                "tight line budget remains bounded");

        // MiniHUD block-aligned shapes. Expected coordinates were derived from
        // the upstream ShapeCircleBase ring walk (r=5, block-centre snap) and
        // are asserted explicitly so a smooth-polyline regression fails.
        {
            ShapeOverlayOptions shape;
            require(validShapeOverlayOptions(shape), "default shape options are valid even while disabled");
            require(makeShapeLines(0, 64, 0, shape).empty(), "disabled shape draws nothing");
            shape.enabled = true;
            auto& circle = shape.shapes[0];
            circle.name = "circle";
            circle.kind = static_cast<int>(ShapeKind::Circle);
            circle.followPlayer = false;
            circle.x = 0.0f; circle.y = 64.0f; circle.z = 0.0f;
            circle.snap = static_cast<int>(ShapeBlockSnap::Center);
            circle.mode = static_cast<int>(ShapeRenderMode::OuterEdge);
            circle.radius = 5.0f;
            auto geometry = makeShapeGeometry(999.f, 200.f, 999.f, shape);
            require(geometry.blocks.size() == 24, "circle r5 has the upstream block count");
            require(std::all_of(geometry.blocks.begin(), geometry.blocks.end(),
                [](ShapeBlock const& block) { return block.y == 64; }),
                "circle sits on one block layer");
            auto hasBlock = [&](ShapeGeometry const& g, int x, int y, int z) {
                return std::any_of(g.blocks.begin(), g.blocks.end(),
                    [&](ShapeBlock const& block) { return block.x == x && block.y == y && block.z == z; });
            };
            require(hasBlock(geometry, -4, 64, -2), "circle west edge cell");
            require(hasBlock(geometry, 0, 64, -4), "circle north edge cell");
            require(hasBlock(geometry, 4, 64, 2), "circle east/south edge cell");
            require(geometry.faces == 36, "circle outer-edge face count");
            require(geometry.lines.size() == 144, "each emitted face contributes four edges");
            require(geometry.triangles.size() == 72, "each emitted face contributes two triangles");

            circle.mode = static_cast<int>(ShapeRenderMode::InnerEdge);
            geometry = makeShapeGeometry(0, 64, 0, shape);
            require(geometry.faces == 76, "circle inner-edge face count differs from outer edge");

            circle.mode = static_cast<int>(ShapeRenderMode::FullBlock);
            geometry = makeShapeGeometry(0, 64, 0, shape);
            require(geometry.faces == 112, "circle full-block face count");

            // Axis handling: an east-axis circle lies in the YZ plane.
            circle.mode = static_cast<int>(ShapeRenderMode::OuterEdge);
            circle.axis = static_cast<int>(ShapeAxis::East);
            geometry = makeShapeGeometry(0, 64, 0, shape);
            require(geometry.blocks.size() == 26, "east-axis circle block count");
            require(std::all_of(geometry.blocks.begin(), geometry.blocks.end(),
                [](ShapeBlock const& block) { return block.x == 0; }),
                "east-axis circle keeps a fixed X plane");
            circle.axis = static_cast<int>(ShapeAxis::Up);

            // Block-centre and block-corner snapping affect the effective
            // centre even when the block coordinate is unchanged.
            ShapeDefinition snapped = circle;
            snapped.followPlayer = false;
            snapped.snap = static_cast<int>(ShapeBlockSnap::Center);
            snapped.x = 1.9f; snapped.y = 64.9f; snapped.z = -2.1f;
            auto centre = shape_detail::snappedCenter(snapped, 0, 0, 0);
            require(std::abs(centre[0] - 1.5) < 1e-6 && std::abs(centre[1] - 64.0) < 1e-6
                && std::abs(centre[2] + 2.5) < 1e-6, "block-centre snap");
            snapped.snap = static_cast<int>(ShapeBlockSnap::Corner);
            centre = shape_detail::snappedCenter(snapped, 0, 0, 0);
            require(std::abs(centre[0] - 1.0) < 1e-6 && std::abs(centre[1] - 64.0) < 1e-6
                && std::abs(centre[2] + 3.0) < 1e-6, "block-corner snap");
            snapped.snap = static_cast<int>(ShapeBlockSnap::None);
            centre = shape_detail::snappedCenter(snapped, 0, 0, 0);
            require(std::abs(centre[0] - 1.9) < 1e-3 && std::abs(centre[1] - 64.9) < 1e-3,
                "no snap keeps the double centre");

            // Sphere blocky: 218 block positions, 450 outer / 298 inner / 748
            // full exposed faces at r=5 (upstream ring topology).
            ShapeOverlayOptions sphereOptions;
            sphereOptions.enabled = true;
            auto& sphere = sphereOptions.shapes[0];
            sphere.name = "sphere";
            sphere.kind = static_cast<int>(ShapeKind::Sphere);
            sphere.followPlayer = false;
            sphere.x = 0.0f; sphere.y = 64.0f; sphere.z = 0.0f;
            sphere.radius = 5.0f;
            sphere.mode = static_cast<int>(ShapeRenderMode::OuterEdge);
            geometry = makeShapeGeometry(0, 64, 0, sphereOptions);
            require(geometry.blocks.size() == 218, "sphere r5 block count");
            require(geometry.faces == 450, "sphere outer-edge faces");
            require(hasBlock(geometry, 0, 59, -2), "sphere north pole ring cell");
            sphere.mode = static_cast<int>(ShapeRenderMode::InnerEdge);
            require(makeShapeGeometry(0, 64, 0, sphereOptions).faces == 298, "sphere inner-edge faces");
            sphere.mode = static_cast<int>(ShapeRenderMode::FullBlock);
            require(makeShapeGeometry(0, 64, 0, sphereOptions).faces == 748, "sphere full-block faces");

            // Cylinder = ShapeCircle height layers; 3 layers of the r3 ring.
            ShapeOverlayOptions cylinderOptions;
            cylinderOptions.enabled = true;
            auto& cylinder = cylinderOptions.shapes[0];
            cylinder.name = "cylinder";
            cylinder.kind = static_cast<int>(ShapeKind::Cylinder);
            cylinder.followPlayer = false;
            cylinder.x = 0.0f; cylinder.y = 64.0f; cylinder.z = 0.0f;
            cylinder.radius = 3.0f; cylinder.height = 3.0f;
            geometry = makeShapeGeometry(0, 64, 0, cylinderOptions);
            require(geometry.blocks.size() == 48, "cylinder r3 height3 block count");
            require(std::all_of(geometry.blocks.begin(), geometry.blocks.end(),
                [](ShapeBlock const& block) { return block.y >= 64 && block.y <= 66; }),
                "cylinder layers stay inside the requested height");

            // Hollow block shell box (5 x 3 x 4).
            ShapeOverlayOptions boxOptions;
            boxOptions.enabled = true;
            auto& box = boxOptions.shapes[0];
            box.name = "box";
            box.kind = static_cast<int>(ShapeKind::Box);
            box.followPlayer = false;
            box.x = 0.0f; box.y = 64.0f; box.z = 0.0f;
            box.width = 5.0f; box.depth = 3.0f; box.height = 4.0f;
            geometry = makeShapeGeometry(0, 64, 0, boxOptions);
            require(geometry.blocks.size() == 54, "box shell block count");
            require(geometry.faces == 116, "box shell exposed faces");
            require(std::none_of(geometry.blocks.begin(), geometry.blocks.end(),
                [](ShapeBlock const& block) {
                    return block.x == 0 && block.z == 0 && block.y > 64 && block.y < 67;
                }), "box keeps an empty interior");

            // The block grid moved to the dedicated 3D technical overlay, so
            // the shape geometry must not also emit the old feet-plane grid.
            ShapeOverlayOptions grid;
            grid.blockGridEnabled = true;
            grid.blockGridRadius = 2;
            geometry = makeShapeGeometry(10, 64, 10, grid);
            require(geometry.lines.empty(), "block grid is not duplicated in shape geometry");

            ShapeOverlayOptions budget;
            budget.enabled = true;
            // This assertion covers the explicit manual face budget. The
            // automatic MiniHUD budget (the current default) intentionally
            // derives its allowance from the shape, so the test must select the
            // manual mode it is actually asserting.
            budget.autoFaceBudget = false;
            budget.lineBudget = 100;
            budget.shapes[0].name = "a";
            budget.shapes[0].kind = static_cast<int>(ShapeKind::Sphere);
            budget.shapes[0].radius = 16.f;
            budget.shapes.push_back(budget.shapes[0]);
            budget.shapes[1].name = "b";
            geometry = makeShapeGeometry(0, 64, 0, budget);
            require(geometry.faces <= 100, "multiple shapes share one face budget");
            require(geometry.faceLimitReached, "face-budget truncation is reported");
            require(geometry.blocks.size() < 1000, "budgeted shapes keep a bounded block list");

            // Large radius must stay bounded and report truncation instead of
            // silently emitting a partial shape.
            ShapeOverlayOptions large;
            large.enabled = true;
            large.autoFaceBudget = false; // explicit manual bound under test
            large.lineBudget = 512;
            large.shapes[0].name = "large sphere";
            large.shapes[0].kind = static_cast<int>(ShapeKind::Sphere);
            large.shapes[0].radius = 64.f;
            large.shapes[0].followPlayer = false;
            large.shapes[0].x = 0.f;
            large.shapes[0].y = 64.f;
            large.shapes[0].z = 0.f;
            geometry = makeShapeGeometry(0, 64, 0, large);
            require(geometry.faces <= 512, "large shape obeys the face budget");
            require(geometry.faceLimitReached, "large shape reports face truncation");
            require(!geometry.blocks.empty(), "large shape still emits nearby blocks");

            // Legacy single-shape migration still renders the old fields.
            ShapeOverlayOptions legacy;
            legacy.enabled = true;
            legacy.legacySingleShape = true;
            legacy.kind = static_cast<int>(ShapeKind::Circle);
            legacy.radius = 5.f;
            legacy.segments = 32;
            geometry = makeShapeGeometry(0, 64, 0, legacy);
            require(geometry.blocks.size() == 24, "legacy single circle is converted to block geometry");

            shape.lineBudget = 64;
            circle.radius = 0.5f;
            require(!validShapeOverlayOptions(shape), "too-small radius rejected");
            shape.radius = 5.f;
            circle.axis = 6;
            require(!validShapeOverlayOptions(shape), "invalid axis rejected");
        }
        std::cout << "Chunk border legacy parity checks: " << checks << " PASS\n";
        return 0;
    } catch (std::exception const& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
