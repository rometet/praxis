# Praxis Client / PraxisCompanion

> **v0.1.7-rc.4 release candidate (2026-12-10).** The source on this branch is an unreleased Windows x64 client candidate for Minecraft 1.26.60.05, using LeviLamina 26.60.8. See [candidate changes](RELEASE_CANDIDATE.md). Historical release instructions below refer to previously published packages, not a new download.

**Previous published prerelease: v0.1.7-rc.3** — Minecraft Bedrock for Windows **1.26.60.05**, Windows x64, pinned **LeviLamina Client 26.60.0** (build f28a4b5d).

Praxis is an independent client-side utility mod. The GUI opens with **F10**. LHolo is installed separately and is required for FlexiblePlacement's native placement bridge (ABI v2).

## 26.60 updates verified in-game

The current client was tested after the fixes below on a 1.26.60.05 world:

- **TimeChanger:** sun position and daytime sky/atmosphere rendering.
- **WeatherChanger / NoRender Weather:** weather display control and precipitation suppression.
- **World resource packs:** in-world switching and visible texture refresh on the tested path.
- **FlexiblePlacement:** R rotation and transformed block placement through LHolo, including the first-click fix.
- **FreeCamera:** activation/restoration and camera movement; **HandRestock:** safe HUD activation and replenishment behavior.
- **NoRender and supporting utilities:** latest 26.60 updates to render suppression, input and placement compatibility.

This release contains the updated GUI, overlays, map, inventory utilities and other source modules. These are user-observed functional checks, **not exhaustive coverage** of every block, world, server, graphics mode or 26.51 feature.

## v0.1.7-rc.3: release provenance and privacy fixes

This maintenance prerelease preserves the tested v0.1.7-rc.2 gameplay
features and corrects dependency provenance, source-access instructions and
the DLL's embedded CodeView debug-symbol path. Full local PDBs are no longer
distributed. See SOURCE_DEPENDENCIES.md and the release's BUILD_INFO.json.

## 0.1.7-rc.2: additional client utilities

This prerelease adds AutoTool, EffectTimer, ToggleSneakSprint, AngleSnap's
yaw/pitch *axis locks*, AppleSkin-style food preview, Java F3-style DebugScreen,
session/persistent DeathLogger, and (historically) limited ItemScroller
recipe/trade favorites. ItemScroller was removed in the 2026-11-27 QA cycle.
ToggleSneakSprint and the saturation overlay were specifically re-tested in game
on 1.26.60.05 after their final fixes; AngleSnap's axis lock and the DebugScreen
layout/map hiding were also reported working. Full acceptance of every added
feature is **not** claimed.

**Known limitations:** true angle-increment snapping and LHolo MaterialCollector
are not implemented. ItemScroller was removed (2026-11-27) and is no longer a
feature. The AppleSkin overlay needs readable client-side hunger
attributes and the active pack's vanilla hunger sprite. ToggleSneakSprint uses
Praxis's **existing** native input-extraction hook; no *new* hook is registered.
The upstream pinned LeviLamina dependency has an existing GitHub Actions build
failure; the released binary is the locally tested Windows x64 build. Source and
checksums are provided with each release.

## Known limitations

- **AccurateBlockPlacement** and experimental **FastBlockPlacement** remain
  best-effort. Accurate placement sends a native use transaction with a rotated look;
  arbitrary server-side facing was not validated and may be rejected or normalized by
  a server. FastBlockPlacement's per-world multiplayer safety gate is separate from its
  persistent enable.
- **ItemScroller was removed** at the user's request (2026-11-27). Its sidebar page,
  recipe/trade automation and runtime registration are gone; old `itemScrollerOptions`
  keys are tolerated and ignored. InventorySort/InventoryTransfer are independent and
  remain.
- **Jade-style BlockInfo** uses the client-tick snapshot and a real block icon. Entity
  targets show name/health without a synthetic icon. Item-entity icons are not
  implemented.
- **MiniHUD shapes** are named and independently anchored, but filled mode is a bounded
  surface shell with slice rings, not a volumetric fill.
- World resource-pack hot reload was verified in a local gameplay path; other screens, servers and pack combinations may behave differently. Do not replace world or pack backups with this feature.
- Native hot-unload/re-enable is unsupported. Fully restart Minecraft after upgrading or replacing the DLL.
- Only the pinned Minecraft and compatible LeviLamina Client builds are supported. LHolo is **not bundled**.

## Installation

The v0.1.7-rc.4 tree is an unreleased source candidate; these source changes do not publish a new ZIP. Follow [Source build](SOURCE_BUILD.md) to produce the package locally.

1. Fully exit Minecraft. Back up the existing PraxisCompanion folder, especially its settings.
2. Install Minecraft Bedrock for Windows 1.26.60.05 with the exact compatible LeviLamina Client 26.60.8 runtime required by the candidate.
3. Build the candidate and install the generated `companion/bin/PraxisCompanion` folder into the corresponding version's mods directory. Preserve your existing `config/config.json`, worlds and packs.
4. Start Minecraft and press **F10**. Install a compatible LHolo separately to use FlexiblePlacement.

The previously published v0.1.7-rc.3 package uses LeviLamina Client 26.60.0. Do not mix that package or its runtime with the rc.4 candidate. Published releases must identify the binary SHA-256, immutable source commit and source tag in BUILD_INFO.json and the packaged README.

[Source build](SOURCE_BUILD.md) · [Release policy](RELEASE_POLICY.md) · [Changelog](CHANGELOG.md) · [Third-party notices](THIRD_PARTY_NOTICES.md)

The project combines GPL-3.0- and MPL-2.0-covered components and third-party code. Preserve LICENSE, companion/LICENSE_COMBINED.txt, licenses/ and THIRD_PARTY_NOTICES.md.

Praxis is not affiliated with Mojang or Microsoft.
