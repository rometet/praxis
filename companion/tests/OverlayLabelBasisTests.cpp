#include "core/OverlayLabelBasis.h"
#include <iostream>
#include <stdexcept>

using namespace praxis::companion;

int main() {
    int checks{};
    auto require = [&](bool condition, char const* message) {
        ++checks;
        if (!condition) throw std::runtime_error(message);
    };
    try {
        OverlayLabelVec3 firstRight{}, firstDown{};
        fixedOverlayLabelBasis({0.0f, 64.0f, 0.0f}, firstRight, firstDown);
        require(firstRight == (OverlayLabelVec3{1.0f, 0.0f, 0.0f}), "east is right");
        require(firstDown == (OverlayLabelVec3{0.0f, 0.0f, 1.0f}), "south is down");
        // Moving the camera around the label must not rotate the digits.
        OverlayLabelVec3 const cameras[]{
            {0.0f, 64.0f, 0.0f}, {12.5f, 70.0f, -3.25f}, {-80.0f, 4.0f, 90.0f},
            {1e6f, -1e6f, 1e6f}};
        for (auto const& camera : cameras) {
            OverlayLabelVec3 right{}, down{};
            fixedOverlayLabelBasis(camera, right, down);
            require(right == firstRight, "camera x/z cannot rotate the right axis");
            require(down == firstDown, "camera x/z cannot rotate the down axis");
        }
        require(overlayLabelGlyphHeight(1.2f) > 0.5f, "default glyph height is readable");
        require(overlayLabelGlyphHeight(0.0f) == overlayLabelGlyphHeight(0.6f),
                "too-small scale is clamped");
        require(overlayLabelGlyphHeight(9.0f) == overlayLabelGlyphHeight(2.0f),
                "too-large scale is clamped");
        require(overlayLabelGlyphHeight(INFINITY) == 0.56f,
                "non-finite scale falls back to the readable default");
        require(overlayLabelGlyphHeight(-5.0f) == overlayLabelGlyphHeight(0.6f),
                "negative scale is clamped");
        std::cout << "Overlay label basis checks: " << checks << " PASS\n";
        return 0;
    } catch (std::exception const& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
