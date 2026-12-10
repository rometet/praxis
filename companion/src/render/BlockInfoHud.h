#pragma once
namespace ll::event::inline render { class AfterUIRenderEvent; }
namespace praxis::companion {
// Jade-style compact top-centre panel. It reads only the owned
// BlockInfoHudSnapshot produced on the client tick.
void drawNativeBlockInfoHud(ll::event::AfterUIRenderEvent& event) noexcept;
} // namespace praxis::companion
