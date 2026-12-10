#pragma once
class LocalPlayer;
namespace praxis::companion {
void installFastClicks() noexcept;
void removeFastClicks() noexcept;
void resetFastClicks() noexcept;
void tickFastClicks(::LocalPlayer& player) noexcept;
// Called immediately before LocalPlayer::normalTick. The item-use/block-action
// transaction is assembled into PlayerAuthInput inside the tick, so the extra
// native action must exist before it; the old after-tick call was already too
// late on 26.60 (round-4 real-device no-effect finding).
void tickFastClicksBeforeSendInput(::LocalPlayer& player) noexcept;
// Left repeat remains after the native tick so vanilla hold-to-break progress
// is not reset; it is a separate path from the right-click transaction.
void tickFastClicksLeft(::LocalPlayer& player) noexcept;
}
