#pragma once
class LocalPlayer;
namespace praxis::companion {
void installFastBlockPlacement() noexcept;
void removeFastBlockPlacement() noexcept;
// The persisted master toggle is the only user-facing switch. A joined
// multiplayer world auto-arms the bounded trial; this helper exists for the
// session safety reset path and explicit diagnostics only.
void setFastBlockPlacementRemoteTrial(bool enabled) noexcept;
bool fastBlockPlacementRemoteTrial() noexcept;
bool fastBlockPlacementRemoteTrialTripped() noexcept;
// True when the bounded trial observed that the 26.60 native continuation does
// not honour the shortened delay (build clock + destination unchanged). The
// trial then falls back to vanilla timing for the current world; the UI must
// report this instead of implying that acceleration is active.
bool fastBlockPlacementNativeTimingRejected() noexcept;
// Clears the auto-stop/fence state for this world so the user can explicitly
// arm the session gate again. It never enables acceleration by itself.
void resetFastBlockPlacementRemoteSafety() noexcept;
void tickFastBlockPlacement(LocalPlayer& player) noexcept;
// Opt-in read-only packet sender probe: deferred install only after gameplay.
// Never clones, edits, drops or sends packets.
void setFastBlockPlacementWireProbe(bool enabled) noexcept;
bool fastBlockPlacementWireProbe() noexcept;
bool fastBlockPlacementWireProbeInstalled() noexcept;
bool fastBlockPlacementWireProbeFailed() noexcept;
}
