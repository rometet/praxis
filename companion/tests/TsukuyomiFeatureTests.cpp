#include "core/AutoToolPolicy.h"
#include "core/EffectTimerPolicy.h"
#include "core/AngleSnapPolicy.h"
#include "core/ToggleSneakSprintPolicy.h"
#include "core/DebugScreenPolicy.h"
#include "core/PlayerHudPolicy.h"
#include "core/FoodOutlinePolicy.h"
#include "core/RuntimePolicy.h"
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace praxis::companion;

int main() {
    int checks = 0;
    auto check = [&](bool value, char const* message) {
        ++checks;
        if (!value) throw std::runtime_error(message);
    };
    try {
        check(static_cast<unsigned>(Feature::AutoTool) == 15, "AutoTool uses appended persisted slot 15");
        check(static_cast<unsigned>(Feature::EffectTimer) == 16, "EffectTimer slot 16");
        check(static_cast<unsigned>(Feature::AngleSnap) == 17, "AngleSnap slot 17");
        check(static_cast<unsigned>(Feature::ToggleSneakSprint) == 18, "ToggleSneakSprint slot 18");
        check(static_cast<unsigned>(Feature::DebugScreen) == 19, "DebugScreen slot 19");
        check(static_cast<unsigned>(Feature::InventoryHUD) == 23, "retired InventoryHUD slot 23 untouched");
        check(!(ownedFeatureSlotMask & featureRegistryBit(23)), "retired 23 is never owned");
        for (unsigned slot : {15u, 16u, 17u, 18u, 19u})
            check((ownedFeatureSlotMask & featureRegistryBit(slot)) != 0, "new feature slot is owned");
        check(std::string_view(featureNames[15]) == "AutoTool", "stable persisted feature name");

        AutoToolOptions autoOptions;
        // Regression: every non-empty stack reports a positive hand-equivalent
        // destroy speed (1.0), so a speed-only policy treats dirt, torches and
        // other unrelated items as eligible "tools" and force-selects the first
        // one. With no suitable tool the decision must be -1, not slot 0.
        {
            std::array<MiningCandidate, 9> unrelated{};
            unrelated[0] = {1.0f, 100, 100, false, false, false};
            check(chooseMiningTool(unrelated, 4, autoOptions) == -1,
                "no suitable tool never force-selects an unrelated slot 0");
            unrelated[8] = {1.0f, 100, 100, false, false, false};
            for (int current = 0; current < 9; ++current)
                check(chooseMiningTool(unrelated, current, autoOptions) == -1,
                    "unrelated items cannot create a switch from any of the nine slots");
            std::array<MiningCandidate, 9> emptyHand{};
            check(chooseMiningTool(emptyHand, 4, autoOptions) == -1,
                "all-empty hotbar leaves the current selection unchanged");
            check(!miningShouldSelect(-1, 4) && !miningShouldSelect(4, 4)
                && !miningShouldSelect(9, 4) && miningShouldSelect(0, 4)
                && miningShouldSelect(8, 0),
                "only a real in-range slot change is applied");
            MiningSwitchState untouched;
            check(untouched.observe({0, 64, 0, 0, 1}, 1000, 250),
                "no-tool observation is admitted once");
            int const noChoice = chooseMiningTool(unrelated, 4, autoOptions);
            if (miningShouldSelect(noChoice, 4)) {
                untouched.selectedSlot = noChoice;
                untouched.lastSwitchMs = 1000;
            }
            check(untouched.selectedSlot == -1 && untouched.previousSlot == -1
                && untouched.lastSwitchMs == 0,
                "a no-op selection records no ownership and no cooldown");
        }
        std::array<MiningCandidate, 9> tools{};
        tools[0] = {1.0f, 100, 100, false, true, false};
        tools[1] = {8.0f, 80, 100, false, true, false};
        tools[2] = {8.0f, 10, 100, true, true, false};
        check(chooseMiningTool(tools, 0, autoOptions) == 1, "fastest non-protected tool chosen");
        autoOptions.requireImprovement = false;
        check(chooseMiningTool(tools, 1, autoOptions) == 1, "current best tool retained");
        autoOptions.skipLowDurability = false;
        check(chooseMiningTool(tools, 0, autoOptions) == 1, "tie prefers remaining durability over slot 2");
        autoOptions.skipLowDurability = true;
        tools[1].protectedItem = true;
        check(chooseMiningTool(tools, 0, autoOptions) == 0, "no eligible better tool keeps current slot");
        // Legitimate slot 0 stays distinguishable from the no-tool fallback.
        // Use the default improvement rule for these cases.
        autoOptions.requireImprovement = true;
        {
            std::array<MiningCandidate, 9> validZero{};
            validZero[0] = {8.0f, 100, 100, false, true, false};
            validZero[5] = {2.0f, 100, 100, false, true, false};
            check(chooseMiningTool(validZero, 4, autoOptions) == 0,
                "a genuine best tool in slot 0 is still selected");
            std::array<MiningCandidate, 9> validEight{};
            validEight[8] = {8.0f, 100, 100, false, true, false};
            check(chooseMiningTool(validEight, 4, autoOptions) == 8,
                "the ninth hotbar slot is considered like every other slot");
            std::array<MiningCandidate, 9> equalSpeed{};
            equalSpeed[0] = {4.0f, 90, 100, false, true, false};
            equalSpeed[4] = {4.0f, 100, 100, false, true, false};
            check(chooseMiningTool(equalSpeed, 4, autoOptions) == 4,
                "an equal-speed current tool is not replaced needlessly");
            std::array<MiningCandidate, 9> currentUnsuitable{};
            currentUnsuitable[0] = {2.0f, 100, 100, false, true, false};
            currentUnsuitable[4] = {1.0f, 100, 100, false, false, false};
            check(chooseMiningTool(currentUnsuitable, 4, autoOptions) == 0,
                "a suitable tool replaces an unrelated held item");
            std::array<MiningCandidate, 9> onlyProtected{};
            onlyProtected[3] = {8.0f, 1, 100, true, true, false};
            check(chooseMiningTool(onlyProtected, 4, autoOptions) == -1,
                "a low-durability correct tool is not force-selected");
            auto relaxed = autoOptions;
            relaxed.skipLowDurability = false;
            check(chooseMiningTool(onlyProtected, 4, relaxed) == 3,
                "disabling the durability guard permits the correct low-durability tool");
            std::array<MiningCandidate, 9> invalid{};
            invalid[0] = {std::numeric_limits<float>::quiet_NaN(), 100, 100, false, true, false};
            invalid[2] = {std::numeric_limits<float>::infinity(), 100, 100, false, true, false};
            check(chooseMiningTool(invalid, 4, autoOptions) == -1,
                "non-finite destroy speeds are never eligible");
        }
        autoOptions.cooldownMs = 5000;
        check(!validAutoToolOptions(autoOptions), "out-of-range cooldown rejected");
        MiningSwitchState mining;
        MiningTargetKey target{1, 64, 2, 0, 1};
        check(mining.observe(target, 100, 250), "first target observation is a switch edge");
        check(!mining.observe(target, 200, 250), "same target never turns into repeated switching");
        check(mining.observe({1, 64, 3, 0, 1}, 1000, 250), "new target after cooldown is a new edge");
        // Round-8 regression: a target change inside the cooldown window must
        // not be forgotten. The old code returned false and then treated the
        // same block as "already handled", so the tool was never switched.
        {
            MiningSwitchState gated;
            check(gated.observe({0, 64, 0, 0, 1}, 1000, 250), "initial target admitted");
            gated.lastSwitchMs = 1000; // simulate a confirmed selection
            check(gated.observe({0, 64, 1, 0, 1}, 1100, 250) == false,
                  "target change inside the cooldown is deferred");
            check(gated.observe({0, 64, 1, 0, 1}, 1300, 250),
                  "the deferred target is still performed once the cooldown elapses");
            check(!gated.observe({0, 64, 1, 0, 1}, 1400, 250),
                  "an admitted target is not re-decided on the next tick");
            check(gated.lastSwitchMs == 1000,
                  "observing later targets without a slot change does not advance the cooldown");
            MiningSwitchState noSwitch;
            check(noSwitch.observe({0, 64, 0, 0, 1}, 1000, 250),
                  "a target without a switch is admitted");
            check(noSwitch.lastSwitchMs == 0
                && noSwitch.observe({0, 64, 1, 0, 1}, 1010, 250),
                  "a no-switch target does not delay the next target");
            gated.lastSwitchMs = 1400; // recorded only after successful selectSlot
            check(!gated.observe({0, 64, 2, 0, 1}, 1500, 250),
                  "a real switch throttles a new block");
            check(gated.observe({0, 64, 2, 0, 1}, 1650, 250),
                  "deferred block is admitted after a real switch cooldown");
        }
        // Round-8 regression: a selection that another callback overwrote must
        // be retried instead of waiting for a brand-new crosshair hit.
        {
            MiningSwitchState retried;
            check(retried.observe({2, 32, 2, 0, 1}, 1000, 0), "retry case target admitted");
            retried.retry();
            check(retried.observe({2, 32, 2, 0, 1}, 1010, 0),
                  "a failed selection application is retried on the next tick");
            retried.previousSlot = 1;
            retried.selectedSlot = 3;
            retried.generation = 1;
            retried.release();
            check(!retried.hasTarget && !retried.pending, "release clears the pending retry");
            check(retried.selectedSlot == 3 && retried.previousSlot == 1,
                  "release preserves the owned selection until restore is verified");
        }
        check(miningSelectionApplied(3, 3) && !miningSelectionApplied(3, 4)
            && !miningSelectionApplied(-1, -1) && !miningSelectionApplied(9, 9),
            "selection is only applied when the inventory reports the requested slot");
        check(miningSwitchBackAllowed(4, 4, 2, 7, 7)
            && !miningSwitchBackAllowed(5, 4, 2, 7, 7)
            && !miningSwitchBackAllowed(4, 4, 2, 6, 7)
            && !miningSwitchBackAllowed(4, 4, -1, 7, 7),
            "switch-back restores only an automated selection this feature still owns");

        check(effectDurationText(1200) == "1:00", "effect duration uses real ticks");
        check(effectDurationText(-1) == "∞", "infinite effect duration retained");
        EffectTimerOptions effectOptions;
        std::vector<EffectEntry> effects{{"Speed", 0, 200, false}, {"Poison", 1, 100, false}, {"Bad", 0, 0, false}};
        auto lines = effectTimerLines(effects, effectOptions);
        check(lines.size() == 2 && lines[0] == "Poison 2: 0:05" && lines[1] == "Speed: 0:10",
            "sorted newest-first by remaining ticks and amplifier shown");
        effectOptions.compact = true;
        effectOptions.showAmplifier = false;
        lines = effectTimerLines(effects, effectOptions);
        check(lines[0] == "Poison 0:05", "compact format omits extra label");
        effectOptions.x = -1;
        check(!validEffectTimerOptions(effectOptions), "negative effect HUD position rejected");

        AngleSnapOptions angle;
        check(validAngleSnapOptions(angle), "default angle options valid");
        short dx = 5, dy = 7;
        angle.lockYaw = true;
        applyAngleLocks(dx, dy, angle);
        check(dx == 0 && dy == 7, "public writable mouse channel locks yaw only");
        angle.lockYaw = false;
        angle.lockPitch = true;
        dx = 5; dy = 7;
        applyAngleLocks(dx, dy, angle);
        check(dx == 5 && dy == 0, "pitch lock only");
        angle.yawStep = 0;
        check(!validAngleSnapOptions(angle), "zero snap step rejected");
        AngleSnapOptions snap;
        snap.snapYaw = true;
        snap.snapPitch = false;
        snap.yawStep = 15.f;
        auto snapped = snapLookAngles({12.f, 44.f}, snap);
        check(std::abs(snapped.yaw - 45.f) < 0.001f && std::abs(snapped.pitch - 12.f) < 0.001f,
              "yaw-only snap rounds to the nearest increment and leaves pitch alone");
        snap.snapPitch = true;
        snap.pitchStep = 10.f;
        snapped = snapLookAngles({-86.f, 359.6f}, snap);
        check(std::abs(snapped.pitch + 89.f) < 0.001f && std::abs(snapped.yaw) < 0.001f,
              "pitch snap clamps at the vanilla limit and normalizes a full yaw turn to zero");
        snap.yawStep = 0.f;
        snapped = snapLookAngles({12.f, 44.f}, snap);
        check(std::abs(snapped.yaw - 44.f) < 0.001f && std::abs(snapped.pitch - 12.f) < 0.001f,
              "invalid increments never move the view");
        AngleSnapOptions defaults;
        check(defaults.snapYaw && defaults.snapPitch && !defaults.lockYaw && !defaults.lockPitch,
              "new profiles default to step snapping rather than lock-at-enable");
        check(!defaults.yawTargetSet && !defaults.pitchTargetSet,
              "explicit fixed targets are opt-in and legacy-safe");
        AngleSnapOptions fixed;
        fixed.lockYaw = true; fixed.lockPitch = true;
        fixed.yawTargetSet = true; fixed.pitchTargetSet = true;
        fixed.yawTarget = 90.f; fixed.pitchTarget = -30.f;
        auto targeted = applyAngleTargets({12.f, 44.f}, fixed);
        check(std::abs(targeted.yaw - 90.f) < 0.001f && std::abs(targeted.pitch + 30.f) < 0.001f,
              "explicit fixed angles replace the captured-at-enable direction");
        fixed.snapYaw = true; fixed.snapPitch = false;
        targeted = applyAngleTargets({12.f, 44.f}, fixed);
        check(std::abs(snapLookAngles(targeted, fixed).yaw - 90.f) < 0.001f,
              "fixed angle remains on its grid after snapping");
        fixed.yawTarget = 359.f;
        check(std::abs(applyAngleTargets({0.f, -2.f}, fixed).yaw + 1.f) < 0.001f,
              "fixed yaw chooses the nearest signed representation");
        fixed.yawTarget = 400.f;
        check(!validAngleSnapOptions(fixed), "out-of-range fixed yaw rejected");
        fixed.yawTarget = 90.f; fixed.pitchTarget = 91.f;
        check(!validAngleSnapOptions(fixed), "out-of-range fixed pitch rejected");
        fixed.pitchTarget = 89.f;
        check(validAngleSnapOptions(fixed), "bounded fixed targets accepted");
        AngleSnapOptions targetOnly;
        targetOnly.lockYaw = true; targetOnly.yawTargetSet = true; targetOnly.yawTarget = 45.f;
        check(angleSnapUsesExplicitTarget(targetOnly), "explicit target mode is queryable for UI status");
        check(!angleSnapUsesExplicitTarget(AngleSnapOptions{}), "default snap mode is not a fixed target");
        check(angleSnapActive(AngleSnapOptions{}), "default step snapping is an active mode");
        targetOnly.snapYaw = targetOnly.snapPitch = false;
        check(angleSnapActive(targetOnly) && angleSnapUsesExplicitTarget(targetOnly),
              "a lock with an explicit target is active without any snap");

        // Round-4 rotation regression: the accumulator must keep unsnapped
        // mouse movement so several small deltas can cross one bin instead of
        // being rounded back to the same angle every tick.
        {
            AngleSnapOptions step;
            step.snapYaw = step.snapPitch = true;
            step.yawStep = 15.f; step.pitchStep = 15.f;
            AngleSnapRuntimeState state;
            auto first = angleSnapAdvance(state, {0.f, 0.f}, step);
            check(std::abs(first.yaw) < 0.001f && std::abs(first.pitch) < 0.001f,
                  "snap starts on the current grid intersection");
            auto atTwo = angleSnapAdvance(state, {2.f, 2.f}, step);
            check(std::abs(atTwo.yaw) < 0.001f && std::abs(atTwo.pitch) < 0.001f,
                  "a 2-degree movement stays in the current bin without losing the accumulator");
            auto atFour = angleSnapAdvance(state, {4.f, 4.f}, step);
            check(std::abs(atFour.yaw) < 0.001f && std::abs(atFour.pitch) < 0.001f,
                  "cumulative 4 degrees is still inside the first bin");
            auto atEight = angleSnapAdvance(state, {8.f, 8.f}, step);
            check(std::abs(atEight.yaw - 15.f) < 0.001f && std::abs(atEight.pitch - 15.f) < 0.001f,
                  "cumulative movement crosses the 7.5-degree threshold into the next bin");
            AngleSnapOptions fixedYaw;
            fixedYaw.lockYaw = true; fixedYaw.yawTargetSet = true; fixedYaw.yawTarget = 66.5f;
            fixedYaw.snapYaw = true; fixedYaw.yawStep = 15.f;
            AngleSnapRuntimeState fixedState;
            auto applied = angleSnapAdvance(fixedState, {0.f, 0.f}, fixedYaw);
            check(std::abs(applied.yaw - 60.f) < 0.001f,
                  "explicit 66.5-degree target is applied and snapped to its 15-degree bin");
            auto reApplied = angleSnapAdvance(fixedState, {0.f, applied.yaw}, fixedYaw);
            check(std::abs(reApplied.yaw - 60.f) < 0.001f,
                  "fixed target remains stable across frames");
            AngleSnapOptions wrapping;
            wrapping.snapYaw = true; wrapping.yawStep = 15.f;
            AngleSnapRuntimeState wrapState;
            auto near = angleSnapAdvance(wrapState, {0.f, 179.f}, wrapping);
            auto crossed = angleSnapAdvance(wrapState, {0.f, -179.f}, wrapping);
            check(std::abs(shortestAngleDelta(crossed.yaw, near.yaw)) <= 30.f,
                  "snapping across the 180-degree seam chooses the nearest representation");
            AngleSnapRuntimeState resetState;
            (void)angleSnapAdvance(resetState, {10.f, 20.f}, step);
            resetState.reset();
            auto restarted = angleSnapAdvance(resetState, {-45.f, 120.f}, step);
            check(std::abs(restarted.yaw - 120.f) < 0.001f && std::abs(restarted.pitch + 45.f) < 0.001f,
                  "re-enable resets the accumulator to the current view instead of an old target");
        }

        ToggleSneakSprintOptions toggle;
        check(validToggleSneakSprintOptions(toggle), "default toggle keys valid");
        toggle.sprintToggleKey = toggle.sneakToggleKey;
        toggle.sprintModifiers = toggle.sneakModifiers;
        check(!validToggleSneakSprintOptions(toggle), "identical toggle chords rejected");
        check(toggleChordAllowed(modifierBits(false,false,false)),
            "unmodified toggle chord remains available");
        check(toggleChordAllowed(modifierBits(false,false,true)),
            "Alt toggle chord remains available");
        check(!toggleChordAllowed(modifierBits(false,true,false)),
            "Shift chord cannot toggle and manually override together");
        check(!toggleChordAllowed(modifierBits(true,false,false)),
            "Ctrl chord cannot toggle and manually override together");
        check(!toggleChordAllowed(modifierBits(true,true,false)),
            "Ctrl+Shift chord is rejected");
        ToggleStates states;
        states.sneak = states.sprint = true;
        states.manualOverride(true, false);
        check(!states.sneak && states.sprint, "manual sneak press returns sneak control to player");
        ToggleSneakSprintOptions shared;
        shared.sprintToggleKey=shared.sneakToggleKey;
        shared.sneakModifiers=0;shared.sprintModifiers=modifierBits(false,false,true);
        check(validToggleSneakSprintOptions(shared)&&toggleAction(shared,'V',shared.sprintModifiers)==ToggleAction::Sprint
            &&toggleAction(shared,'V',0)==ToggleAction::Sneak,"shared key routes exact chord before edge consumption");
        shared.sneakModifiers=anyModifiers;
        check(toggleAction(shared,'V',shared.sprintModifiers)==ToggleAction::Sprint,"specific chord takes precedence over wildcard");
        check(states.consumeKeyEdge('V', true, 1000), "first Down toggles on");
        check(!states.consumeKeyEdge('V', true, 1100), "repeated Down is ignored");
        check(!states.consumeKeyEdge('V', false, 1120), "KeyUp is not a toggle");
        check(!states.consumeKeyEdge('V', true, 1140), "spurious early Down is debounced");
        check(!states.consumeKeyEdge('V', false, 1180), "second KeyUp releases the latch");
        check(states.consumeKeyEdge('V', true, 1400), "next physical press toggles");
        states.releaseIfPhysicallyUp('V', false);
        check(states.consumeKeyEdge('V', true, 1700), "physical key-up recovers missed KeyUp");
        states.clear();
        check(states.consumeKeyEdge('V', true, 2000), "world/GUI reset clears key latch");

        FoodSnapshot food;
        food.hunger = {10.0f, FoodSource::ClientAttribute};
        food.saturation = {2.0f, FoodSource::ClientAttribute};
        food.held = {true, "Bread", 5, 0.6f, false};
        // The gold border must match the vanilla drumstick's silhouette.
        check(foodshape::units(13.8f,0)==foodshape::Unit::Full
            && foodshape::units(13.8f,6)==foodshape::Unit::Half
            && foodshape::units(0.8f,0)==foodshape::Unit::None,
            "Lamium-style saturation discards fractional units");
        // 5x5 opaque box with transparent corners; edge count 8.
        std::array<std::uint8_t,5*5*4> pixel{};
        for(int y=1;y<=3;++y)for(int x=1;x<=3;++x)
            pixel[(y*5+x)*4+3]=255;
        auto border=foodshape::contour(pixel,5,5,{242,194,58,255},
                                        foodshape::Portion::Full);
        int colored=0;
        for(std::size_t i=3;i<border.size();i+=4)
            if(border[i]) ++colored;
        check(colored==8,"outlined drumstick uses silhouette boundary, not rectangle");
        check(border[(2*5+2)*4+3]==0,"saturation border keeps center transparent");
        auto right=foodshape::contour(pixel,5,5,{242,194,58,255},
                                      foodshape::Portion::RightHalf);
        auto left=foodshape::contour(pixel,5,5,{255,241,184,255},
                                     foodshape::Portion::LeftHalf);
        check(right[(2*5+1)*4+3]==0&&right[(1*5+3)*4+3]==255,
              "partial outline colors only the right half");
        check(left[(2*5+3)*4+3]==0&&left[(1*5+1)*4+3]==255,
              "missing half saturation uses left-side-only pale outline");
        check(foodshape::contour({},0,0,{255,255,255,255},
                                 foodshape::Portion::Full).empty(),
              "invalid pack pixels fail closed");

        auto restoration = heldFoodRestoration(food, food.held);
        check(restoration && restoration->hunger == 5, "held food hunger restoration from SDK nutrition");
        check(restoration && std::abs(restoration->saturation - 5.0f) < 0.001f, "saturation restoration bounded by hunger gain");
        food.held.present = false;
        check(!heldFoodRestoration(food, food.held), "unknown held food never invents restoration");
        auto foodLines = foodHudLines(food);
        check(foodLines[2] == "Exhaustion: Unknown", "unknown exhaustion stays explicit");

        DebugSnapshot debug;
        debug.serverRateKnown = false;
        debug.serverMetricsAvailable = false;
        DebugScreenOptions debugOptions;
        auto debugLines = debugScreenLines(debug, debugOptions);
        bool sawUnavailable = false;
        for (auto const& line : debugLines) if (line.find("Unavailable") != std::string::npos) sawUnavailable = true;
        check(sawUnavailable, "unavailable debug metrics are explicit");
        debug.serverRateKnown = true;
        debug.observedServerTps = 19.5;
        debug.observedServerMspt = 1000.0 / 19.5;
        debug.serverMetricsAvailable = true;
        debugLines = debugScreenLines(debug, debugOptions);
        bool sawRate = false;
        for (auto const& line : debugLines) if (line.starts_with("Observed server rate: 19.5")) sawRate = true;
        check(sawRate, "sampled server rate is shown as observed");
        auto columns=javaDebugColumns(debug,debugOptions,"10, 64, 20","South (0, 0)",144.0);
        check(!columns.left.empty() && columns.left.front().starts_with("Minecraft Bedrock"),
              "F3 left panel carries Minecraft heading");
        check(!columns.right.empty() && columns.right.front().starts_with("Praxis"),
              "F3 right panel carries diagnostics heading");
        bool worldCoords=false, honestTickInterval=false, unknownServerMspt=false;
        for(auto const& line:columns.left)
            if(line.starts_with("XYZ: 10, 64, 20")) worldCoords=true;
        for(auto const& line:columns.right) {
            if(line.starts_with("Observed tick interval:")) honestTickInterval=true;
            if(line=="Actual server MSPT: Unavailable") unknownServerMspt=true;
        }
        check(worldCoords, "F3 left panel shows SDK-backed world coordinates");
        check(honestTickInterval, "observed tick latency is not mislabelled as actual MSPT");
        check(unknownServerMspt, "unavailable real server MSPT is explicit");
        debugOptions.serverPerformance=false;
        columns=javaDebugColumns(debug,debugOptions,"","",0.0);
        bool hiddenServerRows=true;
        for(auto const& line:columns.right)if(line.starts_with("Server tick:"))hiddenServerRows=false;
        check(hiddenServerRows,"F3 server section can be disabled");

        RuntimeConfig config;
        check(validRuntimeConfig(config), "default config with new options valid");
        config.autoTool = true; config.effectTimer = true; config.angleSnap = true;
        config.toggleSneakSprint = true; config.debugScreen = true;
        config.experimentalFeaturesEnabled = true; // round-5 AngleSnap opt-in
        auto settings = runtimeSettings(config, 0, ownedFeatureSlotMask);
        check(settings.on(Feature::AutoTool) && settings.on(Feature::EffectTimer)
            && settings.on(Feature::AngleSnap) && settings.on(Feature::ToggleSneakSprint)
            && settings.on(Feature::DebugScreen), "available feature slots publish enabled modules");
        check(!settings.on(Feature::InventoryHUD), "retired slot never publishes enabled state");
        config.toggleSneakSprintOptions.sneakToggleKey = config.toggleSneakSprintOptions.sprintToggleKey;
        check(!validRuntimeConfig(config), "invalid toggle chord rejected by config validation");
        std::cout << "Tsukuyomi feature policies: " << checks << " checks PASS; game runtime NOT_RUN\n";
        return 0;
    } catch (std::exception const& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
