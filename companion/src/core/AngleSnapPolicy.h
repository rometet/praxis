#pragma once
#include <cmath>
namespace praxis::companion {
// Two deliberately separate behaviours, matching Tweakeroo's angle-lock idea
// without the "enable = freeze whatever angle you happened to hold" trap:
//   * step snap: rotate mouse movement to a multiple of yawStep/pitchStep,
//   * fixed angle: hold one explicit yaw/pitch, optionally the angle captured
//     when the user enables the lock.
// New profiles start with step snapping enabled and no lock. Existing profiles
// keep their stored booleans; the extra target fields default to "not set",
// which preserves the legacy lock-at-enable behaviour until the user either
// enters an angle or presses "現在の角度を使用".
struct AngleSnapOptions {
    bool lockYaw = false;
    bool lockPitch = false;
    bool snapYaw = true;
    bool snapPitch = true;
    float yawStep = 15.0f;
    float pitchStep = 15.0f;
    // Explicit fixed angle. Only used when the matching lock and *Set flag are
    // true; the flag keeps old profiles on the capture-at-enable path.
    bool yawTargetSet = false;
    bool pitchTargetSet = false;
    float yawTarget = 0.0f;
    float pitchTarget = 0.0f;
    bool snapWhileCameraFeature = false;
    bool operator==(AngleSnapOptions const&) const = default;
};
inline bool validAngleSnapOptions(AngleSnapOptions const& o) noexcept {
    auto step = [](float v) { return std::isfinite(v) && v >= 1.0f && v <= 90.0f; };
    auto yaw = [](float v) { return std::isfinite(v) && v >= -360.0f && v <= 360.0f; };
    auto pitch = [](float v) { return std::isfinite(v) && v >= -90.0f && v <= 90.0f; };
    return step(o.yawStep) && step(o.pitchStep)
        && (!o.yawTargetSet || yaw(o.yawTarget))
        && (!o.pitchTargetSet || pitch(o.pitchTarget));
}
struct LookAngles { float pitch{}, yaw{}; };
inline double normalizeDegrees(double value) noexcept {
    double v = std::fmod(value, 360.0);
    if (v < 0) v += 360.0;
    return v;
}
// Convert to Minecraft's signed yaw range (-180, 180] while keeping the
// representation closest to `reference` so 359.9 -> 0 does not spin the view.
inline float signedYawClosestTo(float value, float reference) noexcept {
    double yaw = normalizeDegrees(value);
    if (!std::isfinite(reference)) return static_cast<float>(yaw);
    double referenceNormalized = std::fmod(static_cast<double>(reference), 360.0);
    if (referenceNormalized < -180.0) referenceNormalized += 360.0;
    if (referenceNormalized > 180.0) referenceNormalized -= 360.0;
    while (yaw - referenceNormalized > 180.0) yaw -= 360.0;
    while (yaw - referenceNormalized < -180.0) yaw += 360.0;
    return static_cast<float>(yaw);
}
inline double snapDegrees(double value, double step) noexcept {
    if (!std::isfinite(value) || !std::isfinite(step) || step < 1.0 || step > 90.0) return value;
    return std::round(value / step) * step;
}
// Minecraft pitch is clamped by the game; only publish a bounded snap.
inline LookAngles snapLookAngles(LookAngles current, AngleSnapOptions const& o) noexcept {
    LookAngles result = current;
    if (!validAngleSnapOptions(o)) return result;
    if (o.snapYaw && std::isfinite(current.yaw)) {
        double yaw = normalizeDegrees(static_cast<double>(snapDegrees(current.yaw, o.yawStep)));
        result.yaw = signedYawClosestTo(static_cast<float>(yaw), current.yaw);
    }
    if (o.snapPitch && std::isfinite(current.pitch)) {
        double pitch = snapDegrees(current.pitch, o.pitchStep);
        result.pitch = static_cast<float>(pitch < -89.0 ? -89.0 : pitch > 89.0 ? 89.0 : pitch);
    }
    return result;
}
// Explicit target angles replace the passive "freeze at enable" behaviour.
// Applied before snapping so a fixed angle can still be rounded to the grid.
inline LookAngles applyAngleTargets(LookAngles current, AngleSnapOptions const& o) noexcept {
    LookAngles result = current;
    if (!validAngleSnapOptions(o)) return result;
    if (o.lockYaw && o.yawTargetSet && std::isfinite(o.yawTarget))
        result.yaw = signedYawClosestTo(o.yawTarget, current.yaw);
    if (o.lockPitch && o.pitchTargetSet && std::isfinite(o.pitchTarget)) {
        float pitch = o.pitchTarget;
        result.pitch = pitch < -89.0f ? -89.0f : pitch > 89.0f ? 89.0f : pitch;
    }
    return result;
}
inline bool angleSnapUsesExplicitTarget(AngleSnapOptions const& o) noexcept {
    return (o.lockYaw && o.yawTargetSet) || (o.lockPitch && o.pitchTargetSet);
}
inline bool angleSnapActive(AngleSnapOptions const& o) noexcept {
    return o.lockYaw || o.lockPitch || o.snapYaw || o.snapPitch;
}
// MouseInputEvent is a public writable input channel. Axis locks zero the
// relative delta before Minecraft consumes it; no rotation state is hooked.
// An explicit fixed target is enforced in the tick path instead, but the delta
// is still suppressed so vanilla interpolation cannot fight the target.
inline void applyAngleLocks(short& dx, short& dy, AngleSnapOptions const& o) noexcept {
    if (!validAngleSnapOptions(o)) return;
    if (o.lockYaw) dx = 0;
    if (o.lockPitch) dy = 0;
}
// Shortest signed difference from `from` to `to` in degrees. Used both for
// applying a delta through the native turn API and for accumulating unsnapped
// mouse movement across the 180-degree seam.
inline float shortestAngleDelta(float to, float from) noexcept {
    if (!std::isfinite(to) || !std::isfinite(from)) return 0.0f;
    double delta = std::fmod(static_cast<double>(to) - static_cast<double>(from), 360.0);
    if (delta > 180.0) delta -= 360.0;
    if (delta < -180.0) delta += 360.0;
    return static_cast<float>(delta);
}
// Per-world accumulator for step snapping. The important property is that the
// *unsnapped* angle, not the last published snapped angle, is what receives
// mouse movement. Snapping the already-snapped value every tick would round a
// 2-degree movement back to the same bin forever, so small movements could
// never cross the 7.5-degree threshold (the round-4 AngleSnap symptom).
// `applied` is the angle the runtime asked the native turn API to hold last
// tick; `current` is what the game reports now. Their difference is the mouse
// movement vanilla actually applied, including sensitivity/smoothing.
struct AngleSnapRuntimeState {
    bool initialized{};
    float rawPitch{};
    float rawYaw{};
    float appliedPitch{};
    float appliedYaw{};
    void reset() noexcept { *this = AngleSnapRuntimeState{}; }
};
inline LookAngles angleSnapAdvance(
    AngleSnapRuntimeState& state, LookAngles current, AngleSnapOptions const& o) noexcept {
    if (!validAngleSnapOptions(o)) return current;
    if (!state.initialized) {
        state.rawPitch = current.pitch;
        state.rawYaw = current.yaw;
        state.appliedPitch = current.pitch;
        state.appliedYaw = current.yaw;
        state.initialized = true;
    }
    // Locked axes are not accumulated: their mouse delta is suppressed before
    // vanilla consumes it, and a fixed target owns the value.
    if (!o.lockPitch) state.rawPitch += current.pitch - state.appliedPitch;
    if (!o.lockYaw) state.rawYaw += shortestAngleDelta(current.yaw, state.appliedYaw);
    if (o.lockPitch && o.pitchTargetSet) state.rawPitch = o.pitchTarget;
    if (o.lockYaw && o.yawTargetSet) state.rawYaw = o.yawTarget;
    // Clamp the accumulator itself, not only the published angle. Otherwise a
    // long upward drag would store 120 degrees and require a large downward
    // drag before the view starts moving again after the 89-degree limit.
    state.rawPitch = state.rawPitch < -89.0f ? -89.0f
        : state.rawPitch > 89.0f ? 89.0f : state.rawPitch;
    LookAngles target{state.rawPitch, state.rawYaw};
    target = snapLookAngles(target, o);
    if (!std::isfinite(target.pitch)) target.pitch = current.pitch;
    if (!std::isfinite(target.yaw)) target.yaw = current.yaw;
    target.pitch = target.pitch < -89.0f ? -89.0f : target.pitch > 89.0f ? 89.0f : target.pitch;
    target.yaw = signedYawClosestTo(target.yaw, current.yaw);
    state.appliedPitch = target.pitch;
    state.appliedYaw = target.yaw;
    return target;
}
} // namespace praxis::companion
