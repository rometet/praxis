#include "core/LightOverlayPolicy.h"
#include <array>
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
        LightOverlayOptions options;
        require(options.range == 24 && options.spawnThreshold == 8
            && options.markerMode == static_cast<int>(LightMarkerMode::Square)
            && options.numberMode == static_cast<int>(LightNumberMode::Block),
            "Java MiniHUD defaults: range 24, threshold 8, square markers, block numbers");
        LightSample sample{-1, 64, -17, 15, 0};
        require(effectiveLight(sample, options) == 15, "sky contributes to effective light");
        require(displayLight(sample, options), "show all includes daylight");
        options.showAllLevels = false;
        require(!displayLight(sample, options), "threshold filters daylight");
        sample.block = 15;
        require(!displayLight(sample, options), "maximum block light filtered");
        options.spawnThreshold = 15;
        require(displayLight(sample, options), "maximum threshold includes 15");
        options.range = 16;
        require(lightInRange(sample, -1, 64, -17, options), "center retained");
        require(lightInRange(sample, 15, 68, -1, options), "inclusive range retained");
        require(!lightInRange(sample, 16, 64, -17, options), "horizontal range pruned");
        require(!lightInRange(sample, -1, 69, -17, options), "vertical range pruned");
        require(acceptLightSurface(true, false, true, false, options), "solid top surface accepted");
        require(!acceptLightSurface(false, false, true, false, options), "covered top surface rejected");
        require(!acceptLightSurface(true, true, false, false, options), "air floor rejected");
        require(!acceptLightSurface(true, false, true, true, options), "decorative floor rejected");
        options.onlyTopSurface = false;
        require(acceptLightSurface(true, true, false, true, options), "top surface filter can be disabled");
        int dx{}, dz{};
        require(lightColumnOffset(0, 1, dx, dz) && dx == 0 && dz == 0, "center first");
        constexpr std::array<std::array<int, 2>, 8> ring{{
            {-1,-1},{0,-1},{1,-1},{1,0},{1,1},{0,1},{-1,1},{-1,0}}};
        for (std::size_t i = 0; i < ring.size(); ++i)
            require(lightColumnOffset(i+1, 1, dx, dz) && dx == ring[i][0] && dz == ring[i][1],
                    "first ring sequence");
        require(!lightColumnOffset(9, 1, dx, dz), "scan ends after configured radius");
        require(lightVerticalOffsets.size() == 5 && lightVerticalOffsets[0] == -1,
                "legacy near-floor scan order");
        // Number source and filter range are independent settings.
        {
            LightOverlayOptions filtered;
            LightSample bright{0, 64, 0, 12, 4};
            require(labelLight(bright, filtered) == 4, "default number uses block light");
            filtered.numberMode = static_cast<int>(LightNumberMode::Sky);
            require(labelLight(bright, filtered) == 12, "sky number uses the measured sky light");
            filtered.numberMode = static_cast<int>(LightNumberMode::Both);
            require(labelLight(bright, filtered) == 12, "both mode still reports max for filtering");
            filtered.numberMode = static_cast<int>(LightNumberMode::None);
            require(validLightOverlayOptions(filtered), "numbers can be disabled independently");
            filtered.numberMode = static_cast<int>(LightNumberMode::Block);
            filtered.minLevel = 5;
            filtered.maxLevel = 10;
            require(validLightOverlayOptions(filtered), "bounded light filter valid");
            require(!displayLight(bright, filtered), "level above the configured maximum is hidden");
            LightSample dim{0, 64, 0, 8, 3};
            require(displayLight(dim, filtered), "level inside the configured range is shown");
            filtered.maxLevel = 4;
            require(!validLightOverlayOptions(filtered), "inverted light range rejected");
            require(!displayLight(dim, filtered), "invalid light options fail closed");
        }
        {
            require(lightLevelColor(0, true) != lightLevelColor(8, true),
                    "threshold colours distinguish spawnable and safe levels");
            require(lightLevelColor(15, false) == lightLevelColor(0, false),
                    "white fallback keeps one glyph colour");
            require(lightDensityAccepts(1, 2, 3, 1), "density step one keeps every surface");
            int accepted{};
            for (int x = 0; x < 64; ++x) accepted += lightDensityAccepts(x, 2, 3, 4) ? 1 : 0;
            require(accepted > 0 && accepted < 64, "density step thins the field spatially");
            LightOverlayOptions markerOptions;
            markerOptions.spawnThreshold = 3;
            LightSample spawnable{0, 64, 0, 0, 2};
            LightSample lit{1, 64, 0, 12, 3};
            LightSample darkSky{2, 64, 0, 0, 2};
            LightSample litSky{3, 64, 0, 12, 2};
            require(lightMarkerVisible(spawnable, markerOptions), "block light below threshold is marked");
            require(!lightMarkerVisible(lit, markerOptions), "lit surface is not marked");
            require(lightMarkerColor(litSky, markerOptions) == markerOptions.markerLit,
                "sky at/above threshold selects the lit marker colour");
            require(lightMarkerColor(darkSky, markerOptions) == markerOptions.markerDark,
                "dark sky selects the dark marker colour");
            require(lightNumberColor(spawnable, false, markerOptions) == markerOptions.blockNumberDark,
                "block number below threshold uses the Java dark colour");
            require(lightNumberColor(lit, false, markerOptions) == markerOptions.blockNumberLit,
                "block number at/above threshold uses the Java lit colour");
            require(lightNumberColor(lit, true, markerOptions) == markerOptions.skyNumberLit,
                "sky number uses its own lit colour when sky is at/above threshold");
            markerOptions.markerMode = static_cast<int>(LightMarkerMode::Cross);
            require(validLightOverlayOptions(markerOptions), "cross marker mode is a valid profile");
            markerOptions.numberMode = static_cast<int>(LightNumberMode::Both);
            require(validLightOverlayOptions(markerOptions), "both-number mode is a valid profile");
            markerOptions.range = 65;
            require(!validLightOverlayOptions(markerOptions), "radius above the Java maximum rejected");
        }
        std::cout << "Light overlay checks: " << checks << " PASS\n";
        return 0;
    } catch (std::exception const& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
