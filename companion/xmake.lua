add_rules("mode.debug", "mode.release")
option("levimc_repo")
    set_default("https://github.com/LiteLDev/xmake-repo.git")
    set_showmenu(true)
option_end()
add_repositories("levimc-repo " .. (get_config("levimc_repo") or "https://github.com/LiteLDev/xmake-repo.git"))

-- The prelink rule reads this project option, independently of the SDK config.
option("target_type")
    set_default("client")
    set_values("client")
    set_showmenu(true)
option_end()

-- Use the LL v26.60.8 client SDK and the exact matching
-- Minecraft 26.60.05 client runtime data declared by LeviLamina lip.toml.
add_requires("levilamina 26.60.8", {configs = {target_type = "client"}})
add_requires("bedrockdata v26.60.5-client.16")
add_requireconfs("**.bedrockdata", {version = "v26.60.5-client.16", override = true})
add_requires("levibuildscript 0.6.1")
add_requires("nlohmann_json 3.12.0")
add_requires("imgui v1.91.9", {configs = {shared = false, win32 = true, dx11 = true, no_demo_windows = true}})
-- Toolchain is overridable for host-only tests on QA boxes without clang-cl
-- (configure with --toolchain=msvc); production DLL builds keep the clang-cl default.
option("toolchain")
    set_default("clang-cl")
    set_showmenu(true)
option_end()
set_toolchains(get_config("toolchain"))
set_runtimes("MD")
set_languages("c++20")
add_defines("NOMINMAX", "UNICODE", "PRAXIS_LL2660_PORT")
add_cxflags("/utf-8", "/EHs", "-Wno-invalid-offsetof", "-Wno-microsoft-cast", "-Wno-microsoft-include", {tools={"clang_cl"}})

local integrated_sources = {"src/map/chiyan/TerrainPalette.cpp", "src/map/chiyan/NativeTerrain.cpp", "src/map/TerrainBaker.cpp", "src/map/MapCore.cpp", "src/map/MapPersistence.cpp", "src/map/MapDataSource.cpp",
    "src/map/MapRenderer.cpp", "src/map/MapGraphics.cpp", "src/map/MapRuntime.cpp", "src/runtime/InformationRuntime.cpp",
    "src/runtime/GameplayRuntime.cpp", "src/runtime/DeathLog.cpp",
    "src/render/InformationHud.cpp", "src/render/BlockInfoHud.cpp", "src/render/NativeDurabilityHud.cpp", "src/render/PlayerHud.cpp", "src/gui/HudTools.cpp", "src/runtime/ConfigStorage.cpp", "src/runtime/LegacyOreUiService.cpp",
    "src/runtime/ShapeWorldStore.cpp"}

table.insert(integrated_sources, "src/render/InventoryHud.cpp")
table.insert(integrated_sources, "src/platform/CameraCandidate.cpp")
table.insert(integrated_sources, "src/platform/ToolProtection.cpp")
table.insert(integrated_sources, "src/platform/WeaponSwitch.cpp")
table.insert(integrated_sources, "src/platform/InventoryRequest.cpp")
table.insert(integrated_sources, "src/platform/InventorySnapshot.cpp")
table.insert(integrated_sources, "src/platform/HandRestock.cpp")
table.insert(integrated_sources, "src/platform/InventoryActions.cpp")
-- QuickTrade was removed from production at the user's request (2026-11-26).
-- The old config field is tolerated; the runtime source is retained only for
-- its standalone native probe, not the production DLL.
table.insert(integrated_sources, "src/platform/PickBlockRuntime.cpp")
table.insert(integrated_sources, "src/platform/BlockInfoRuntime.cpp")
table.insert(integrated_sources, "src/core/BlockRaycast.cpp")
table.insert(integrated_sources, "src/platform/FastClick.cpp")
table.insert(integrated_sources, "src/platform/FastBlockPlacement.cpp")
table.insert(integrated_sources, "src/platform/TabTpsClient.cpp")
table.insert(integrated_sources, "src/render/TabTpsHud.cpp")
table.insert(integrated_sources, "src/platform/CommandKeysRuntime.cpp")
table.insert(integrated_sources, "src/gui/CommandKeysPage.cpp")
-- BEI canceled by user directive (USER-QA-20261125): no BEI UI/runtime is built or
-- registered. Pure core sources remain in src/core/bei for history only; the old
-- config keys (beiItemCatalog/beiRecipeBrowser/beiBookmarksJson) are tolerated and
-- ignored.

-- Existing local page plus optional fresh-title normal application route.
table.insert(integrated_sources, "src/resourcepacks/PackCatalog.cpp")
table.insert(integrated_sources, "src/resourcepacks/PackBrowser.cpp")
table.insert(integrated_sources, "src/gui/ResourcePackPage.cpp")
-- 26.60 lacks the native RP apply imports; original implementation retained as source
table.insert(integrated_sources, "src/resourcepacks/TitlePackSwitch.cpp")
table.insert(integrated_sources, "src/resourcepacks/WorldPackSwitch.cpp")
table.insert(integrated_sources, "src/resourcepacks/WorldPackParticipant.cpp")

target("PraxisCompanionResourcePackTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/ResourcePackTests.cpp", "src/resourcepacks/PackCatalog.cpp", "src/resourcepacks/PackBrowser.cpp")
    add_packages("levilamina")
target_end()
target("PraxisCompanionPackPlanTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/PackPlanTests.cpp", "src/resourcepacks/PackCatalog.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionWorld2660SelectionPlanTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/World2660SelectionPlanTests.cpp", "src/resourcepacks/PackCatalog.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionInventoryExtensionTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/InventoryExtensionTests.cpp")
target_end()

target("PraxisCompanionReloadReadinessFileTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/ReloadReadinessFileTests.cpp")
target_end()

target("PraxisCompanionPassiveReloadStopNoticeTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/PassiveReloadStopNoticeTests.cpp")
target_end()

target("PraxisCompanionInventoryTransferTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/InventoryTransferTests.cpp")
target_end()

-- Transfer safety ported from BEI (LGPL-3.0-or-later); see licenses/BarelyEnoughItems/.
target("PraxisCompanionInventoryTransferSafetyTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/InventoryTransferSafetyTests.cpp")
target_end()

target("PraxisCompanionInventorySortTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/InventorySortTests.cpp")
target_end()

-- LaminaSort (MIT) merge/stacking semantics: same slot states as its own
-- SortPlannerTest.cpp, driven through Praxis's StackValue/MoveStep.
target("PraxisCompanionLaminaSortPlannerTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/LaminaSortPlannerTests.cpp")
target_end()

target("PraxisCompanionHandRestockTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/HandRestockTests.cpp")
target_end()

target("PraxisCompanionWeaponSwitchTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/WeaponSwitchTests.cpp")
target_end()

target("PraxisCompanionToolProtectionTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/ToolProtectionTests.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionGuiRenderTests")
    add_defines("PRAXIS_HUD_TOOLS_HEADLESS")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("src/gui/HudTools.cpp", "tests/GuiRenderTests.cpp", "src/gui/LegacyUiFont.cpp", "src/resources/praxis_companion.rc")
    add_files("src/gui/ResourcePackPage.cpp", "src/resourcepacks/PackCatalog.cpp", "src/resourcepacks/PackBrowser.cpp")
    add_packages("imgui")
    add_packages("levilamina")
    add_syslinks("user32", "d3d11", "dxgi", "d3dcompiler")
target_end()

target("PraxisCompanionMapSettingsUiTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("src/gui/LegacyUiFont.cpp", "src/resources/praxis_companion.rc", "tests/map/MapSettingsUiTests.cpp", "tests/map/MapUiFontMocks.cpp", "src/map/MapCore.cpp", "src/map/MapPersistence.cpp", "src/map/TerrainBaker.cpp", "src/map/chiyan/TerrainPalette.cpp", "src/map/MapRenderer.cpp", "src/map/MapGraphics.cpp")
    add_packages("imgui")
    add_syslinks("user32", "d3d11", "dxgi", "d3dcompiler")
target_end()

for _, test in ipairs({"InformationPolicy", "ContainerPreview"}) do
    target("PraxisCompanion" .. test .. "Tests")
        set_kind("binary")
        set_default(false)
        add_includedirs("src")
        add_files("tests/" .. test .. "Tests.cpp")
    target_end()
end
target("PraxisCompanionMapTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/map/MapTests.cpp", "src/map/TerrainBaker.cpp", "src/map/chiyan/TerrainPalette.cpp", "src/map/MapCore.cpp", "src/map/MapPersistence.cpp")
target_end()
target("PraxisCompanionMapRendererTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/map/MapRendererTests.cpp", "src/map/chiyan/TerrainPalette.cpp", "src/map/MapCore.cpp", "src/map/MapRenderer.cpp", "src/map/MapGraphics.cpp")
    add_packages("imgui")
    add_syslinks("user32", "d3d11")
target_end()

target("PraxisCompanionInformationHudTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/InformationHudTests.cpp", "src/render/InformationHud.cpp")
    add_packages("imgui")
    add_syslinks("user32")
target_end()

target("PraxisCompanionConfigStorageTests")
    set_kind("binary")
    set_default(false)
    add_defines("PRAXIS_CONFIG_STORAGE_TEST")
    add_includedirs("src", "tests")
    add_files("tests/ConfigStorageTests.cpp", "src/runtime/ConfigStorage.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionLegacyOreUiServiceTests")
    set_kind("binary")
    set_default(false)
    add_defines("PRAXIS_CONFIG_STORAGE_TEST")
    add_includedirs("src", "tests")
    add_files("tests/LegacyOreUiServiceTests.cpp", "src/runtime/LegacyOreUiService.cpp", "src/runtime/ConfigStorage.cpp")
    add_packages("levilamina")
    add_syslinks("bcrypt", "user32")
target_end()

-- Keep the compile-only gate and its original translation units independent.
target("PraxisCompanionNativeProbe")
    set_kind("object")
    set_default(false)
    add_includedirs("src", "../src/vendor/kiero")
    add_files("src/platform/Native.cpp", "src/platform/FlexiblePlacement.cpp", "src/platform/TimeChanger.cpp", "src/platform/WeatherChanger.cpp", "src/platform/EffectPatches.cpp", "src/render/WorldOverlays.cpp", "src/render/LightOverlay.cpp", "src/render/RedstoneOverlay.cpp", "src/render/TechnicalOverlays.cpp", "src/render/HeightmapOverlay.cpp", "src/render/ShulkerPreview.cpp", "src/gui/GuiBridge.cpp", "src/gui/GuiBackendCoordinator.cpp", "src/gui/StandaloneGuiHost.cpp", "src/gui/LegacyUiFont.cpp", "src/font/CorporateLogoFont.cpp", "../src/vendor/kiero/kiero.cpp")
    add_files(table.unpack(integrated_sources))
    add_packages("levilamina", "imgui")
target_end()

target("PraxisCompanionLogicTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/RenderPolicyTests.cpp")
target_end()

target("PraxisCompanionRuntimeTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/RuntimePolicyTests.cpp")
target_end()

target("PraxisCompanionFastClickTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/FastClickTests.cpp")
target_end()

target("PraxisCompanionAccuratePlacementTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/AccuratePlacementTests.cpp")
target_end()

target("PraxisCompanionFlexiblePlacementTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/FlexiblePlacementTests.cpp")
target_end()

target("PraxisCompanionLholoFlexiblePlacementAbiTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/LholoFlexiblePlacementAbiTests.cpp")
target_end()

target("PraxisCompanionTimeChangerTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/TimeChangerTests.cpp")
target_end()

target("PraxisCompanionWeatherChangerTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/WeatherChangerTests.cpp")
target_end()

target("PraxisCompanionWeatherDiagnosticTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/WeatherDiagnosticTests.cpp")
target_end()

target("PraxisCompanionWeatherLifetimeTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/WeatherLifetimeTests.cpp")
target_end()

target("PraxisCompanionWeatherRenderTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/WeatherRenderTests.cpp")
target_end()

target("PraxisCompanionWeatherSunnyTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/WeatherSunnyTests.cpp")
target_end()

target("PraxisCompanionWeatherSunnyTypedProbe")
    set_kind("object")
    set_default(false)
    add_includedirs("src")
    add_files("tests/WeatherSunnyTypedProbe.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionWeatherSunnyTransactionTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/WeatherSunnyTransactionTests.cpp")

target_end()

target("PraxisCompanionWeatherSunnyIsolationTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/WeatherSunnyIsolationTests.cpp")
target_end()

-- Shared production startup verifier, read-only owned PE fixtures and fault injection.
target("PraxisCompanionWeatherStartupTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/WeatherStartupTests.cpp")
target_end()

target("PraxisCompanionWeatherSkySymbolTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/WeatherSkySymbolTests.cpp")
target_end()

target("PraxisCompanionConfigMigrationTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/ConfigMigrationTests.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionGuiBackendTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/GuiBackendTests.cpp")
target_end()

target("PraxisCompanionChunkBorderTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src", "../src/vendor/kiero")
    add_files("tests/ChunkBorderTests.cpp")
target_end()

-- Bedrock slime chunks, heightmap colours, 3D block grid, simulation ranges.
target("PraxisCompanionTechnicalOverlayTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/TechnicalOverlayTests.cpp")
target_end()

-- MiniHUD per-world/dimension lifecycle and key isolation (pure policy).
target("PraxisCompanionShapeWorldScopeTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/ShapeWorldScopeTests.cpp")
target_end()

-- Real pinned SDK reflection round-trip for newly persisted shape/overlay
-- fields. Header-only; no game process or native runtime required.
target("PraxisCompanionShapeConfigReflectionTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/ShapeConfigReflectionTests.cpp")
    add_packages("levilamina", "nlohmann_json")
target_end()

target("PraxisCompanionZoomTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/ZoomTests.cpp")
target_end()

target("PraxisCompanionLightOverlayTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/LightOverlayTests.cpp")
target_end()

target("PraxisCompanionRedstoneOverlayTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/RedstoneOverlayTests.cpp")
target_end()

target("PraxisCompanionOverlayLabelBasisTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/OverlayLabelBasisTests.cpp")
target_end()

target("PraxisCompanionShulkerPreviewTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/ShulkerPreviewTests.cpp")
target_end()

target("PraxisCompanion")
    set_kind("shared")
    set_basename("PraxisCompanion")
    -- Never enable the disposable-world automatic reload canary in end-user builds.
    set_symbols("debug")
    -- Privacy: the PE CodeView debug directory must name only the PDB, not
    -- the build machine's absolute Windows username/workspace path.
    -- A full local PDB is retained privately, never published with this release.
    add_shflags("/PDBALTPATH:PraxisCompanion.pdb", {force = true})
    add_rules("@levibuildscript/linkrule")
    add_rules("@levibuildscript/modpacker", {modVersion = "0.1.7-rc.4", modPlatform = "client"})
    add_includedirs("src", "../src/vendor/kiero")
    add_files("src/Mod.cpp", "src/runtime/Runtime.cpp", "src/MemoryOperators.cpp")
    add_files("src/platform/Native.cpp", "src/platform/FlexiblePlacement.cpp", "src/platform/TimeChanger.cpp", "src/platform/WeatherChanger.cpp", "src/platform/EffectPatches.cpp")
    add_files("src/render/WorldOverlays.cpp", "src/render/LightOverlay.cpp", "src/render/RedstoneOverlay.cpp", "src/render/TechnicalOverlays.cpp", "src/render/HeightmapOverlay.cpp", "src/render/ShulkerPreview.cpp")
    add_files("src/gui/GuiBridge.cpp", "src/gui/GuiBackendCoordinator.cpp", "src/gui/StandaloneGuiHost.cpp", "src/gui/LegacyUiFont.cpp", "src/font/CorporateLogoFont.cpp", "../src/vendor/kiero/kiero.cpp")
    add_files("src/resources/praxis_companion.rc")
    add_files(table.unpack(integrated_sources))
    -- BEI canceled by user directive (USER-QA-20261125): no BEI core in
    -- production. Pure core sources stay under src/core/bei for history only.
    add_packages("levilamina", "imgui")
    add_syslinks("user32", "dxgi", "d3d11", "d3d12", "delayimp")
    add_syslinks("bcrypt", "psapi")
    -- Bedrock 26.60's published native runtime exports these two exact SDK
    -- compatibility thunks, but fresh levibuildscript prelink omits both import
    -- records. Build an import-only library: no game code or addresses are
    -- distributed, and the compiler/runtime hooks remain byte-for-byte the
    -- ones used in the verified client.
    add_linkdirs("build/.compat/imports")
    add_links("bedrock_runtime_extra_2660")
    on_config(function (target)
        import("core.project.config")
        import("lib.detect.find_tool")
        assert(target:is_plat("windows") and target:is_arch("x64"), "PraxisCompanion requires Windows x64")
        assert(config.get("target_type") == "client", "PraxisCompanion is a client-only mod")
        local dlltool = find_tool("llvm-dlltool")
        assert(dlltool, "LLVM llvm-dlltool is required to generate 26.60 runtime import metadata")
        local def = path.join(os.projectdir(), "src/resourcepacks/BedrockRuntimeImports2660.def")
        local folder = path.join(os.projectdir(), "build/.compat/imports")
        local lib = path.join(folder, "bedrock_runtime_extra_2660.lib")
        os.mkdir(folder)
        os.vrunv(dlltool.program, {"-m", "i386:x86-64", "-d", def, "-l", lib})
        assert(os.isfile(lib), "26.60 runtime import library was not generated")
    end)
    after_build(function (target)
        local package_dir = path.join(os.projectdir(), "bin", target:name())
        os.mkdir(package_dir)
        for _, name in ipairs({"README.md", "config.example.json", "LICENSE_COMBINED.txt"}) do
            os.cp(path.join(os.projectdir(), name), path.join(package_dir, name))
        end
        os.cp(path.join(os.projectdir(), "src", "map", "chiyan", "LICENSE"), path.join(package_dir, "GPL-3.0.txt"))
        for _, name in ipairs({"LICENSE", "THIRD_PARTY_NOTICES.md"}) do
            os.cp(path.join(os.projectdir(), "..", name), path.join(package_dir, name))
        end
    end)
target_end()

target("PraxisCompanionDeathHistoryTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/map/DeathHistoryTests.cpp")
target_end()

target("PraxisCompanionDeathLogTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/DeathLogTests.cpp")
target_end()

target("PraxisCompanionTsukuyomiFeatureTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/TsukuyomiFeatureTests.cpp")
target_end()

target("PraxisCompanionPlayerHudTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/PlayerHudTests.cpp")
target_end()

for _, test in ipairs({"HudLayoutHotkey"}) do
    target("PraxisCompanion" .. test .. "Tests")
        set_kind("binary")
        set_default(false)
        add_includedirs("src")
        add_files("tests/" .. test .. "Tests.cpp")
    target_end()
end

-- Shared physical/UI/native-owner modifier contract; no engine calls.
target("PraxisCompanionHotkeyModifierTests")
    set_kind("binary")
    set_languages("c++20")
    add_includedirs("src")
    set_default(false)
    add_files("tests/HotkeyModifierTests.cpp")
target_end()

-- Dedicated key page: the single owner of every configurable binding. The test
-- compiles the production HudTools.cpp directly (PRAXIS_HUD_TOOLS_HEADLESS)
-- against an owned LHolo ABI double; no game host or OS input is used.
target("PraxisCompanionHotkeyPageTests")
    set_kind("binary")
    set_default(false)
    add_defines("PRAXIS_HUD_TOOLS_HEADLESS")
    add_includedirs("src")
    add_files("tests/HotkeyPageTests.cpp")
    add_packages("imgui")
    add_packages("levilamina")
    add_syslinks("user32")
    -- Dear ImGui is compiled without a background input thread here, so it does
    -- not drain the EventQueue by itself; the test frame calls UpdateInputEvents.
target_end()

-- Production worker, actual pinned SDK serializer/deserializer, owned file I/O.
target("PraxisCompanionRealConfigStorageTests")
    set_kind("binary")
    set_default(false)
    add_defines("PRAXIS_CONFIG_STORAGE_REAL_CODEC_TEST")
    add_includedirs("src", "tests")
    add_files("tests/ConfigStorageTests.cpp", "src/runtime/ConfigStorage.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionProfileOwnershipTests")
    set_kind("binary")
    set_default(false)
    add_defines("PRAXIS_CONFIG_STORAGE_TEST")
    add_includedirs("src", "tests")
    add_files("tests/ProfileOwnershipTests.cpp", "src/runtime/ConfigStorage.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionCameraIntegrationConfigTests")
    set_kind("binary")
    set_default(false)
    add_defines("PRAXIS_CONFIG_STORAGE_REAL_CODEC_TEST")
    add_includedirs("src", "tests")
    add_files("tests/CameraIntegrationConfigTests.cpp", "src/runtime/ConfigStorage.cpp")
    add_packages("levilamina")
target_end()

-- Exact SDK getter/field contracts; compile-only, no fake Minecraft actor.
target("PraxisCompanionSaturationTypedProbe")
    set_kind("object")
    set_default(false)
    add_includedirs("src")
    add_files("tests/SaturationTypedProbe.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionSaturationTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/SaturationTests.cpp")
target_end()

target("PraxisCompanionSaturationUiTests")
    set_kind("binary")
    set_default(false)
    add_defines("PRAXIS_FOOD_HUD_TEST")
    add_includedirs("src")
    add_files("tests/SaturationUiTests.cpp", "src/render/PlayerHud.cpp", "src/render/InformationHud.cpp", "src/gui/LegacyUiFont.cpp", "src/resources/praxis_companion.rc")
    add_packages("imgui")
    add_syslinks("user32")
target_end()

target("PraxisCompanionInventoryHudTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/InventoryHudTests.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionInspectorTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/InspectorTests.cpp")
    add_packages("levilamina")
target_end()

-- Crosshair block line config: proves the flat scalar survives the real SDK codec.
target("PraxisCompanionBlockInfoHudConfigTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/BlockInfoHudConfigTests.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionUniqueFeaturePolicyTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/UniqueFeaturePolicyTests.cpp")
target_end()

target("PraxisCompanionAntiEffectTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/AntiEffectTests.cpp")
    add_packages("levilamina")
target_end()

-- Exact CPU journal/lineage/outcome contracts; ordinary SDK headers only.
for _, test in ipairs({"TaskLineage", "TaskOutcome", "PassiveReloadTrace"}) do
    target("PraxisCompanion" .. test .. "Tests")
        set_kind("binary")
        set_default(false)
        add_includedirs("src")
        add_files("tests/" .. test .. "Tests.cpp")
        add_packages("levilamina")
    target_end()
end

-- Formal identity getter/type contract only; no live reads or native calls.
target("PraxisCompanionResourcePackSnapshotTypedProbe")
    set_kind("object")
    set_default(false)
    add_includedirs("src")
    add_files("tests/ResourcePackSnapshotTypedProbe.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionTitlePackSwitchTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/TitlePackSwitchTests.cpp", "src/resourcepacks/PackCatalog.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionTitlePackNativeProbe")
    set_kind("object")
    set_default(false)
    add_includedirs("src")
    add_files("src/resourcepacks/TitlePackSwitch.cpp", "tests/WorldPackWindowsApiProbe.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionTitleNativeAdapterTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/TitleNativeAdapterTests.cpp", "src/resourcepacks/PackCatalog.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionWorldPackTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/WorldPackTests.cpp", "src/resourcepacks/PackCatalog.cpp", "src/resourcepacks/WorldPackParticipant.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionWorldNativeTaskReceiptTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/WorldNativeTaskReceiptTests.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionWorldPackNativeProbe")
    set_kind("object")
    set_default(false)
    add_includedirs("src")
    add_files("src/resourcepacks/WorldPackSwitch.cpp", "tests/WorldPackWindowsApiProbe.cpp")
    add_packages("levilamina")
target_end()

-- Actual LHolo v3 state/export fixtures are isolated from the product DLL.
target("PraxisCompanionWorldPeerCompatibilityTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("tests/lholo-peer", "src")
    add_files("tests/WorldPeerCompatibilityTests.cpp", "tests/lholo-peer/resourcepacks/WorldPackReloadExport.cpp", "src/resourcepacks/WorldPackParticipant.cpp")
target_end()

target("PraxisCompanionFreeCameraOffsetTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/FreeCameraOffsetTests.cpp")
    add_packages("levilamina")
target_end()

-- Native Settings scope and existing participant transitions, offline only.
target("PraxisCompanionNativeSettingsPackScopeTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/NativeSettingsPackScopeTests.cpp")
target_end()


-- R23 native terrain atlas completion/timeout regression policy.
target("PraxisCompanionLocalNativeAtlasApplyTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/LocalNativeAtlasApplyTests.cpp")
target_end()

-- R24 strictly scoped world-plus-native owner admission tests.
target("PraxisCompanionR24CloneNativeAdmissionTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/R24CloneNativeAdmissionTests.cpp")
target_end()

-- R25 completion admission observability and idempotent Recovery Stop.
target("PraxisCompanionR25NativeEntryAuditTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/R25NativeEntryAuditTests.cpp")
target_end()

-- R26 regression checks: native pre-arm before LHolo's icon atlas mutation.
target("PraxisCompanionR26NativeActiveReceiptTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/R26NativeActiveReceiptTests.cpp")
target_end()

-- This target compiles the *exact* LHolo source named by installed LHolo.pdb.
target("PraxisCompanionR26LHoloNativeOrderTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("tests/lholo-peer", "src")
    add_files("tests/R26LHoloNativeOrderTests.cpp")
target_end()

-- Strict ON/OFF of only one registered local RP in the disposable test world.
target("PraxisCompanionR27OnOffTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/R27OnOffTests.cpp", "src/resourcepacks/PackCatalog.cpp")
    add_packages("levilamina")
target_end()

-- R28: normal block, item, entity and resource-pack catalog classification.
target("PraxisCompanionR28GeneralTextureCatalogTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/R28GeneralTextureCatalogTests.cpp", "src/resourcepacks/PackCatalog.cpp")
    add_packages("levilamina")
target_end()

target("PraxisCompanionR29VanillaSettingsTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/R29VanillaSettingsTests.cpp")

-- R30: run against the EXACT Glass R5+resource-v4 State implementation
-- installed with Praxis, not an invented mock of the participant API.
target("PraxisCompanionR30VanillaPrearmTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("tests/lholo-peer", "src")
    add_files("tests/R30VanillaPrearmTests.cpp")
target_end()

-- R31 scoped and one-shot client player actor renderer reload policy.
target("PraxisCompanionR31AvatarRebindTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/R31AvatarRebindTests.cpp")
target_end()

-- Same-held-click protection for asynchronously placed interactive blocks.
target("PraxisCompanionFlexibleClickFenceTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/FlexibleClickFenceTests.cpp")
target_end()


target("PraxisCompanionFlexibleFloorStairTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/FlexibleFloorStairTests.cpp")
target_end()

-- TabTPS's pure protocol/state tests are standalone, independent of LL or BDS.
target("PraxisCompanionTabTpsSourcePortTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/TabTpsSourcePortTests.cpp")
target_end()

target("PraxisCompanionTabTpsDisplayPolicyTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/TabTpsDisplayPolicyTests.cpp")
target_end()

target("PraxisCompanionTabTpsLayoutSnapshotTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/TabTpsLayoutSnapshotTests.cpp")
target_end()

target("PraxisCompanionTabTpsProtocolTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/TabTpsProtocolTests.cpp")
target_end()

-- Server-side pure measurement policy tests; no BDS process required.
target("PraxisCompanionTabTpsServerSamplerTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/TabTpsServerSamplerTests.cpp")
target_end()

-- Build-only native integration probe: catches pinned LL packet/ImGui API drift.
target("PraxisCompanionTabTpsNativeProbe")
    set_kind("object")
    set_default(false)
    add_includedirs("src")
    add_files("src/platform/TabTpsClient.cpp", "src/render/TabTpsHud.cpp")
    add_packages("levilamina", "imgui")
target_end()

-- CommandKeys policy tests are independent of LL/BDS runtime.
target("PraxisCompanionCommandKeysPolicyTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/CommandKeysPolicyTests.cpp")
target_end()

-- CommandKeys native event and vanilla command sender compile probe.
target("PraxisCompanionCommandKeysNativeProbe")
    set_kind("object")
    set_default(false)
    add_includedirs("src")
    add_files("src/platform/CommandKeysRuntime.cpp")
    add_packages("levilamina")
target_end()

-- Pure QuickTrade policy tests (no game process / no network required).
target("PraxisCompanionQuickTradePolicyTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/QuickTradePolicyTests.cpp")
target_end()

-- Crosshair block information (JADE/WAILA-style) formatting policy, no game process.
target("PraxisCompanionBlockInfoPolicyTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/BlockInfoPolicyTests.cpp")
target_end()
-- CommandKeys persisted profile (startup opt-in) policy tests, no game process.
target("PraxisCompanionCommandKeysConfigTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/CommandKeysConfigTests.cpp")
target_end()
-- CommandKeys page: actual ImGui widgets, press-to-bind capture, clear/cancel,
-- conflicts and Japanese labels. The window is driven by a test key array, not
-- OS input.
target("PraxisCompanionCommandKeysUiTests")
    set_kind("binary")
    set_default(false)
    add_defines("PRAXIS_COMMANDKEYS_UI_TEST")
    add_includedirs("src")
    add_files("tests/CommandKeysUiTests.cpp", "src/gui/CommandKeysPage.cpp")
    add_packages("imgui")
    add_syslinks("user32")
target_end()
-- Pick Block (Java pick-block equivalent): pure policy tests, no game process.
target("PraxisCompanionPickBlockPolicyTests")
    set_kind("binary")
    set_default(false)
    add_includedirs("src")
    add_files("tests/PickBlockPolicyTests.cpp")
target_end()
-- QuickTrade native UI/controller integration compile probe.
target("PraxisCompanionQuickTradeNativeProbe")
    set_kind("object")
    set_default(false)
    add_includedirs("src")
    add_files("src/platform/QuickTradeRuntime.cpp")
    add_packages("levilamina")
target_end()

-- BEI (BarelyEnoughItems, LGPL-3.0-or-later) was canceled by user directive
-- (USER-QA-20261125, LATEST USER PRIORITY): all BEI tasks are DROPPED BY USER.
-- No BEI test or probe target is built; pure core sources remain under
-- src/core/bei for history only, and old config keys are tolerated/ignored.
-- Upstream provenance: MiracleForest/BarelyEnoughItems @
-- 410ecfdeb794dd1b7d7844c0e3ea256091b069c8, license bundle in
-- licenses/BarelyEnoughItems/.
