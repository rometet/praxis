#pragma once
#include "core/TabTpsLayoutSnapshot.h"
#include "core/TabTpsProtocol.h"
#include "core/TabTpsSourcePort.h"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <mutex>
#include <Windows.h>

namespace praxis::companion::tabtps {
struct LiveView {
    Status status{Status::Unavailable};
    double currentTps{};
    std::optional<double> currentMspt;
};
// Returns immutable values only; safe to call on the rendering thread.
LiveView liveView(std::uint64_t nowMs) noexcept;
// Server-authoritative source-based v2 snapshot. No interpolation or fake values.
std::optional<source::Snapshot> telemetryView(std::uint64_t nowMs) noexcept;
// A new connection/world must not inherit a prior server's telemetry.
void resetLiveView() noexcept;
inline std::mutex panelSnapshotMutex;
inline PanelSnapshotSet panelSnapshotValues{};
inline std::uint64_t panelSnapshotSequence{};
inline PanelSnapshotSet panelSnapshots() noexcept {
    std::lock_guard lock(panelSnapshotMutex);
    return panelSnapshotValues;
}
inline void publishPanelSnapshot(std::size_t panelIndex,PanelSnapshot const& snapshot) noexcept {
    if(panelIndex>=panelSnapshotValues.size())return;
    std::lock_guard lock(panelSnapshotMutex);
    auto published=snapshot;
    published.sequence=++panelSnapshotSequence;
    published.updatedMs=GetTickCount64();
    panelSnapshotValues[panelIndex]=published;
}
inline void clearPanelSnapshots() noexcept {
    std::lock_guard lock(panelSnapshotMutex);
    auto const now=GetTickCount64();
    for(auto& snapshot:panelSnapshotValues){
        snapshot=PanelSnapshot{};
        snapshot.sequence=++panelSnapshotSequence;
        snapshot.updatedMs=now;
    }
}
bool tabHudNeeded() noexcept;
bool suppressVanillaTabKey(int keyCode) noexcept;
void drawTabHud(void* imguiContext) noexcept;
void drawTabTpsSettingsPage() noexcept;
} // namespace praxis::companion::tabtps
