## PraxisCompanion v0.1.7-rc.5

Windows x64 · Minecraft Bedrock 1.26.60.05 · LeviLamina Client 26.60.8

[Altematica](https://github.com/rometet/Altematica) の新しい DLL 名と Mod 名に対応しました。旧 LHolo と Altematica v26.60.0 も認識します。設計図 Mod は一つだけ導入してください。ゲーム終了後に設定をバックアップし、ZIP 内の PraxisCompanion を mods に配置してください。メニューは F10 です。

Praxis now checks for Altematica first and falls back to LHolo for the GUI, HUD and placement bridge. Install one schematic mod at a time. Existing lholo_* exports are supported. Live resource-pack application remains unavailable on this 26.60 route.

This build also includes the font, TabTPS layout and legacy server browser changes already on main. No in-game smoke test was performed for this build.

---

# Changelog

## v0.1.7-rc.4 (release candidate) — 26.60 candidate (2026-12-10)

- Redesigned the two-pane interface, with a dedicated key assignment page and centralized macro key editing.
- Feature browsing: task-based categories, search and state/favorite filtering, short descriptions and clear detail navigation.
- HUD configuration and per-panel layout editing, profile deletion confirmation, resource-pack search and settings organization.
- Includes prior Jade-style crosshair information, AutoTool fixes, technical overlays, MiniHUD, and command-key development. Existing experimental opt-in boundaries remain; retired ItemScroller/BEI functions are not advertised as available.

This is an unreleased source candidate; offline tests do not establish full gameplay acceptance.

## Unreleased (2026-11-27) — second real-device QA implementation

- Removed ItemScroller production UI, runtime, recipe/trade automation and key/config
  registration. Old `itemScrollerOptions` keys are tolerated and ignored; InventorySort
  and InventoryTransfer remain independent.
- AccurateBlockPlacement now aims the native view along the requested piston/observer
  facing, uses typed block-state prediction, accepts one rotation prime instead of two,
  skips the prime when no rotation is needed and returns failed transforms to vanilla
  rather than dropping the click.
- Reworked crosshair BlockInfo into a native Jade-style top-centre panel with a real
  item/block icon from the client-tick snapshot, localized name, properties, entity
  health and compact scale/offset settings.
- LightOverlay gains threshold colours, spawnability markers, density, surface offset
  and depth control. RedstoneOverlay gains power colours, density, offset, depth and
  modern repeater/comparator recognition.
- FastBlockPlacement separates the persistent enable from the per-world multiplayer
  safety gate, exposes tripped state/reset and keeps accelerating after movement in
  offline worlds without reusing a stale hit.
- MiniHUD replaces the single follower shape with up to eight named, independently
  toggled player-following or fixed-anchor shapes with outline/surface/filled modes.
- Local LL 26.60.8 client DLL built; offline policy/headless-UI tests pass. No live
  Minecraft/BDS validation is claimed.

## v0.1.7-rc.3 (2026-11-13) — License, source and build privacy maintenance

- Correct the pinned LeviLamina dependency notice to Client 26.60.0 and its
  exact source commit, replacing the stale dependency source hashes with
  verified snapshots; attach the matching source archive and 13 third-party
  pinned source snapshots.
- Clarify public corresponding-source and third-party dependency source
  locations, removing the false claim that a separate full dependency-source
  archive was attached to the previous prerelease.
- Keep copyright/license/provenance notices for reused GPL/MPL/MIT/LGPL/OFL
  components, including ChiyanMap and other attributed work.
- Use a relative CodeView PDB reference in the release DLL to avoid exposing
  the build account's Windows username and workspace path.
- Do not publish full private build PDB symbols.
- No gameplay or client UI behavior changes from v0.1.7-rc.2.

## v0.1.7-rc.2 (2026-11-13) — Tsukuyomi-inspired utilities

- Added AutoTool, EffectTimer, AngleSnap yaw/pitch axis locks,
  ToggleSneakSprint (V/B key toggles), graphical AppleSkin, Java-style
  DebugScreen, and persistent/session DeathLogger.
- Added a limited ItemScroller recipe-favorites and trade-favorites
  experience. Automatic villager-trade execution is **not** implemented.
- Reworked ToggleSneakSprint input from per-tick actor state writes to a
  transient raw-input intent through Praxis's **existing** input-extraction
  hook. No additional native hook was registered.
- Reworked AppleSkin to render resource-pack-derived meat-sprite saturation
  contours: gold for current saturation, pale gold for projected gain and
  correct partial-icon fills.
- Implemented an F3-inspired two-column DebugScreen which temporarily hides
  the minimap, returning it automatically on exit.
- Tested final ToggleSneakSprint and AppleSkin behavior in-game on the pinned
  1.26.60.05 client; prior feedback also confirmed working AngleSnap axis
  lock and F3-style DebugScreen. Offline tests cover additional policy/UI logic.
- **Limitations:** 15-degree true AngleSnap rotation, MaterialCollector via LHolo,
  and full ItemScroller auto-trading are not available. Other additions are
  not claimed fully in-game tested. The upstream LeviLamina CI build remains
  broken on GitHub-hosted Windows; the local client DLL was built and tested.
- Windows x64 / Minecraft 1.26.60.05 / LeviLamina Client 26.60.0 prerelease.

## v0.1.7-rc.1 (2026-11-05) — Minecraft 1.26.60.05 verified client update

- Repaired TimeChanger daytime sky and WeatherChanger/NoRender Weather visuals; validated these in-game.
- Completed the tested in-world resource-pack selection and visible texture-refresh route.
- Fixed 26.60 FreeCamera frame updates, HandRestock first HUD controller handling and the enable-time native RTTI crash.
- Fixed FlexiblePlacement 26.60 first-press suppression, vertical orientation pitch delivery and LHolo bridge behavior.
- Updated NoRender world-actor admission for the current rendering pipeline.
- Preserved advanced placement UI restrictions and the requirement to restart Minecraft when upgrading.
- Kept public release history separate from local development and diagnostic branches.
## v0.1.5-rc.1 (2026-11-05) 窶・Minecraft Bedrock 1.26.60.05 preview

- Experimental Windows x64 port for Minecraft 1.26.60.05 / LeviLamina Client 26.60.0.
- Preserved GUI and existing utility modules, with runtime parity still subject to per-feature acceptance tests.
- Kept FlexibleBlockPlacement visible. Hid AccurateBlockPlacement and FastBlockPlacement and disabled their runtime execution even when older profiles requested them. FastRightClick retains normal item-use but its advanced block-placement switch is not available.
- Marked in-world Global resource-pack hot-reload as **NOT WORKING**; disabled Praxis's in-world Apply/Reload buttons. See [mcapi-requests #288](https://github.com/LiteLDev/mcapi-requests/issues/288).
- This is a **prerelease**, not a claim of 26.51 complete feature parity.

## Previous line

[v0.1.4-rc.1](https://github.com/rometet/praxis/releases/tag/v0.1.4-rc.1) was a separate 26.51 prerelease.
