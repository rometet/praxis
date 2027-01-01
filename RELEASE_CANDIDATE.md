## PraxisCompanion v0.1.7-rc.5

Windows x64 · Minecraft Bedrock 1.26.60.05 · LeviLamina Client 26.60.8

[Altematica](https://github.com/rometet/Altematica) の新しい DLL 名と Mod 名に対応しました。旧 LHolo と Altematica v26.60.0 も認識します。設計図 Mod は一つだけ導入してください。ゲーム終了後に設定をバックアップし、ZIP 内の PraxisCompanion を mods に配置してください。メニューは F10 です。

Praxis now checks for Altematica first and falls back to LHolo for the GUI, HUD and placement bridge. Install one schematic mod at a time. Existing lholo_* exports are supported. Live resource-pack application remains unavailable on this 26.60 route.

This build also includes the font, TabTPS layout and legacy server browser changes already on main. No in-game smoke test was performed for this build.

---

# PraxisCompanion — 26.60 source candidate

Status: **v0.1.7-rc.4 release candidate; binary publication pending CI and provenance review**. Windows x64 / Minecraft Bedrock 1.26.60.05 / LeviLamina Client 26.60.8. This is not a 26.70 port.

## Changes

- Redesigned the two-pane interface, with a dedicated key assignment page and centralized macro key editing.
- Feature browsing: task-based categories, search and state/favorite filtering, short descriptions and clear detail navigation.
- HUD configuration and per-panel layout editing, profile deletion confirmation, resource-pack search and settings organization.
- Includes prior Jade-style crosshair information, AutoTool fixes, technical overlays, MiniHUD, and command-key development. Existing experimental opt-in boundaries remain; retired ItemScroller/BEI functions are not advertised as available.

## Build

Use VS 2022 Build Tools, Windows SDK, clang-cl compatible with the pinned SDK, xmake and Python. See dependency declarations in xmake.lua (or companion/xmake.lua). The local development build used clang-cl 23.1.4. Clean public dependency resolution and hosted CI still require verification.

```powershell
cd companion
xmake f -p windows -a x64 -m release --target_type=client -y
xmake b -j 4 PraxisCompanion PraxisCompanionGuiRenderTests PraxisCompanionHotkeyPageTests
```

The client uses bedrockdata v26.60.5-client.16; the separate TabTPS server project currently pins LeviLamina 26.60.0. This candidate does not certify a new server release.

## Publication gates

- Preserve LICENSE, third-party notices, attribution and source obligations. Historical dependency archive metadata refers to previous releases. The public 26.60.8 source tag is recorded in THIRD_PARTY_NOTICES.md; verify local SDK correspondence and complete license/source inventory before binary distribution.
- Run candidate build/tests and independent review. Do not claim exhaustive live validation from headless tests.
- Publish reviewed corresponding source before distributing binaries; assign a new version/tag and record source SHA, binary SHA-256, dependency versions and build options.
- Do not include private PDBs, raw development logs, local configuration, world data or private development history.
- Native hot reload is unsupported; fully exit Minecraft before replacing the mod.

## Final local audit (2026-12-10)

- Local candidate client build and selected regression tests passed. Public GitHub main was unchanged from the candidate parent at audit time.
- PE x64 debug directory contains a filename-only PDB reference; targeted source and binary scans found no matching private workspace paths, account name, tunnel addresses or common credential patterns. This is a scoped scan, not a guarantee of secret absence.
- LeviLamina GPL/LGPL texts match the exact upstream v26.60.8 tag. LevelDB and Snappy texts were checked against upstream versions 1.23 and 1.2.2.
- **New version v0.1.7-rc.4 is reserved for the current candidate.** Rebuild from the final tagged source, and include full notices and corresponding-source metadata. Hosted CI, binary/source correspondence for all linked dependencies, and real-game verification of the exact release build remain required.

User accepted the redesigned feature browser in-game. This is targeted user acceptance, not comprehensive validation of every module.

The official LeviLamina v26.60.8 client release archive was downloaded and verified against GitHub release asset SHA-256 `0c616bc19f739358bc4554115519ee21e701d8c7cbfa1d6e3a685ddd82afb423`. Its runtime DLL SHA-256 is `ce9788675dca20ac3c1416517676529addc4c8bca7acc2bca930a71989c0839a`, matching the Praxis runtime guard. The local xmake SDK import library was compiled separately; the local SDK runtime binary is not claimed to be the official distributed runtime. Do not redistribute either SDK binary as part of these client packages.
