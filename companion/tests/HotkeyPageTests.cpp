// Dedicated key-assignment page (GUI -4): the single editor for every
// configurable binding. Production HudTools.cpp runs headless against a
// synthetic ImGui context and an owned LHolo ABI v1 double; no OS input, game
// host or real profile file is touched. The production HudTools.cpp is compiled
// directly into this translation unit so the page under test is the real one.
#include "gui/HudTools.cpp"
#include "core/InventoryActionPolicy.h"
#include "map/MapTypes.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <Windows.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>

namespace praxis::companion {
// Owned doubles for the consumers HudTools.cpp only reads through.
std::vector<std::array<int, 2>> mapActionWriteLog{};
std::array<int, map::mapActionCount> mapActionFixture{};
namespace gui {
// captureOwnerActive() requires exclusive GUI input focus; the owner double
// grants it, mirroring the real GuiBridge flag while the page is on screen.
bool guiInputCaptured() noexcept { return unifiedHotkeyTestOwner; }
} // namespace gui
bool setMapActionBinding(map::MapAction action, int key) noexcept {
    mapActionWriteLog.push_back(std::array<int, 2>{static_cast<int>(action), key});
    return true;
}
std::array<int, map::mapActionCount> mapActionBindings() noexcept { return mapActionFixture; }
} // namespace praxis::companion

namespace {
using namespace praxis::companion;
unsigned checks{};
void check(bool value, char const* message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}

// LHolo ABI v1 double: 18 persistent slots, native shortcut bits Ctrl1/Alt2/Shift4.
std::array<HudControlHotkeyV1, 18> foreignKeys{};
unsigned foreignWrites{}, foreignLastId{}, foreignLastKey{}, foreignLastModifiers{};
uint32_t __cdecl foreignCount() { return 18; }
uint32_t __cdecl foreignRead(uint32_t id, HudControlHotkeyV1* out) {
    if (id >= 18 || !out || out->size != sizeof(*out)) return 0;
    *out = foreignKeys[id];
    return 1;
}
uint32_t __cdecl foreignWrite(uint32_t id, uint32_t key, uint32_t modifiers, uint32_t operation) {
    if (id >= 18 || key > 255 || modifiers > 7 || operation > 2 || key == 0x79 || key == 0x7A) return 0;
    ++foreignWrites;
    foreignLastId = id;
    foreignLastKey = key;
    foreignLastModifiers = modifiers;
    foreignKeys[id].key = operation == 0 ? key : 0;
    foreignKeys[id].modifiers = operation == 0 ? modifiers : 0;
    return 1;
}
uint32_t __cdecl foreignReadLayout(uint32_t id, HudControlLayoutV1* out) {
    if (id > 1 || !out) return 0;
    *out = HudControlLayoutV1{sizeof(*out), id, 0, 0, 0, 0, 1};
    return 1;
}
uint32_t __cdecl foreignWriteLayout(HudControlLayoutV1 const*, uint32_t) { return 1; }

struct Page {
    ImGuiContext* context{};
    RuntimeConfig config{};
    bool changed{};
    std::uint32_t edits{};
    unsigned char* pixels{};
    int atlasWidth{}, atlasHeight{};

    void open() {
        context = ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.ConfigInputTrickleEventQueue = false; // one call per frame, like a host loop
        io.DisplaySize = {1280, 720};
        io.DeltaTime = 1.f / 60.f;
        io.Fonts->AddFontDefault();
        io.Fonts->GetTexDataAsRGBA32(&pixels, &atlasWidth, &atlasHeight);
        check(pixels && atlasWidth > 0 && atlasHeight > 0, "headless font atlas builds");
        io.Fonts->SetTexID(ImTextureID{1});
        unifiedHotkeyTestKeys = {};
        unifiedHotkeyTestOwner = true;
        unifiedHotkeyTestApi = {};
        mapActionFixture = {77, 187, 189, 67, 72, 78};
    }
    // The real page scrolls its row list in a child window; only a tall
    // viewport can assert every section at once during the row audit.
    std::string draw(bool log = true, bool tall = false) {
        changed = false;
        edits = 0;
        if(tall) ImGui::GetIO().DisplaySize = ImVec2{1400, 4200};
        ImGui::GetIO().DeltaTime = 1.f / 60.f;
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        ImGui::Begin("dedicated key page",nullptr,ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoSavedSettings);
        if (log) ImGui::LogToBuffer();
        drawUnifiedHotkeys(config, changed, edits);
        std::string text;
        if (log) {
            text = context->LogBuffer.c_str();
            ImGui::LogFinish();
        }
        auto* window = ImGui::GetCurrentWindow();
        bool const overflow = window->DC.CursorMaxPos.x > window->WorkRect.Max.x + 1.f;
        ImGui::End();
        check(context->ErrorCountCurrentFrame == 0, "dedicated key page has no ImGui errors");
        check(context->ColorStack.empty() && context->StyleVarStack.empty(),
              "dedicated key page restores borrowed stacks");
        check(!overflow, "dedicated key page stays inside its content column");
        ImGui::Render();
        return text;
    }
    UnifiedHotkeyUiProbe probe(int group, int id) const {
        for (auto const& p : unifiedHotkeyUiProbes)
            if (p.group == group && p.id == id && p.visible) return p;
        throw std::runtime_error("required dedicated-page row not visible");
    }
    void click(int group, int id, int action) {
        // Stabilize auto-sized tables before targeting a real ImGui item. The
        // existing full GUI usability test separately exercises mouse input.
        for(int i=0;i<6;++i) draw(false,true);
        auto const p=probe(group,id);
        auto const item=action==0?p.assignId:action==1?p.clearId:p.resetId;
        check(item!=0,"dedicated row exposes a real widget id");
        ImGuiWindow* child=nullptr;
        for(auto* window:context->Windows)
            if(window->Active && std::string_view(window->Name).find("##unified_hotkeys")!=std::string_view::npos) child=window;
        check(child!=nullptr,"actual hotkeys child exists");
        ImGui::FocusWindow(child);
        ImGui::SetFocusID(item,child);
        context->NavNextActivateId=item;
        context->NavNextActivateFlags=ImGuiActivateFlags_PreferInput;
        draw(false,true);
    }
    void destroy() { ImGui::DestroyContext(context); }
};
} // namespace

int main() {
    Page page;
    try {
        page.open();
        check(keyDisplayName(0x25)=="Left" && keyDisplayName(0x26)=="Up" &&
              keyDisplayName(0x27)=="Right" && keyDisplayName(0x28)=="Down",
              "arrow names use ASCII glyphs in every Japanese font");
        check(hotkeyDisplayName(0x25,1)=="Ctrl+Left" &&
              hotkeyDisplayName(0x26,2)=="Shift+Up" &&
              hotkeyDisplayName(0x28,4)=="Alt+Down", "LHolo default arrow chords remain readable");
        auto& config = page.config;
        config.keybinds.resize(32, 0);
        config.keybindModifiers.resize(32, 8);
        config.keybinds[1] = 'B';
        config.keybindModifiers[1] = 0;
        config.keybinds[31] = 'Z';          // unknown/future slot stays opaque
        config.keybindModifiers[31] = 4;
        config.zoomKey = 'C';
        config.mapToggleKey = 'M';
        config.pickBlockKey = 'V';
        config.pickBlockModifiers = 0;
        config.shapeOverlayToggleKey = 'K';
        config.fastBlockPlacementToggleKey = 'L';
        config.flexiblePlacementOptions.rotationKey = 'R';
        config.flexiblePlacementOptions.offsetKey = 'G';
        config.flexiblePlacementOptions.adjacentKey = 'H';
        config.accuratePlacementOptions.intoKey = 'I';
        config.accuratePlacementOptions.reverseKey = 'O';
        config.toggleSneakSprintOptions.sneakToggleKey = 'N';
        config.toggleSneakSprintOptions.sprintToggleKey = 'P';
        config.inventorySortOptions.actionKey = 'Q';
        config.inventoryTransferOptions.sameKey = 'W';
        config.inventoryTransferOptions.allKey = 'E';
        config.inventoryTransferOptions.cancelKey = 'X';
        config.commandKeys.names[0] = "割当済み";
        config.commandKeys.commands[0] = "/time set day";
        config.commandKeys.keys[0] = 'T';
        config.commandKeys.modifiers[0] = 0;
        // A macro saved while still unbound must be listed and assignable here.
        config.commandKeys.names[3] = "未割当マクロ";
        config.commandKeys.commands[3] = "/say hello";
        config.commandKeys.keys[3] = 0;
        config.commandKeys.modifiers[3] = 0;
        for (unsigned id = 0; id < 18; ++id) {
            auto& row = foreignKeys[id];
            row = {};
            row.size = sizeof(row);
            row.id = id;
            row.contexts = id == 0 || (id >= 12 && id <= 15) ? 3u : 1u;
            std::snprintf(row.label, sizeof(row.label), "LHolo input %u", id);
        }
        foreignKeys[12].key = 'K';
        foreignKeys[12].modifiers = 2; // native Alt -> canonical 4
        unifiedHotkeyTestApi = {sizeof(HudControlApiV1), 1, foreignCount, foreignRead, foreignWrite,
                                foreignReadLayout, foreignWriteLayout};

        // 1) Opening the page must not rewrite any stored binding.
        auto const stored = config;
        std::string text = page.draw();
        check(!page.changed && !page.edits, "opening the dedicated page writes nothing");
        check(config.keybinds == stored.keybinds && config.keybindModifiers == stored.keybindModifiers
              && config.commandKeys == stored.commandKeys && config.zoomKey == stored.zoomKey
              && config.mapToggleKey == stored.mapToggleKey && config.pickBlockKey == stored.pickBlockKey,
              "stored keys are unchanged by a page render");

        // 2) Every previously configurable binding is listed and editable.
        text = page.draw(true, true); // tall pass: whole row list
        check(std::abs(ImGui::GetIO().DisplaySize.y - 4200.f) < 1.f, "tall viewport is applied");
        check(!unifiedHotkeyUiProbes.empty(), "row probes are collected");
        for (unsigned feature = 0; feature < featureCount; ++feature) {
            if (!(ownedFeatureSlotMask & featureRegistryBit(feature))) continue;
            (void)page.probe(0, int(feature));
        }
        for (auto pair : {std::pair<int, int>{1, 0}, std::pair<int, int>{2, 0}, std::pair<int, int>{4, 0},
                          std::pair<int, int>{4, 5}, std::pair<int, int>{5, 0}, std::pair<int, int>{5, 3},
                          std::pair<int, int>{6, 0}, std::pair<int, int>{6, 1}, std::pair<int, int>{6, 2},
                          std::pair<int, int>{7, 0}, std::pair<int, int>{8, 0}, std::pair<int, int>{8, 1},
                          std::pair<int, int>{9, 0}, std::pair<int, int>{10, 0},
                          std::pair<int, int>{standaloneToggleGroupMiniHud, 0},
                          std::pair<int, int>{standaloneToggleGroupFastBlock, 0},
                          std::pair<int, int>{commandKeysMacroGroup, 0},
                          std::pair<int, int>{commandKeysMacroGroup, 3}, std::pair<int, int>{3, 12},
                          std::pair<int, int>{3, 17}})
            (void)page.probe(pair.first, pair.second);
        check(text.find("CommandKeys：未割当マクロ") != std::string::npos,
              "an unbound saved macro is listed so it can be assigned here");
        // Retired/unknown slot 23 is not offered, and reserved F10/F11 rows are fixed.
        for (auto const& p : unifiedHotkeyUiProbes)
            check(!(p.group == 0 && p.id == 23), "retired slot 23 is not editable");

        // 3) Every editable row accepts an assignment through the shared capture.
        //    Row by row: assign, verify the exact field, then restore the fixture.
        page.click(0, 1, 0);
        check(unifiedHotkeyTestCapturing(), "feature row Assign opens capture");
        unifiedHotkeyTestKeys['Y'] = true;
        page.draw(false, true);
        check(config.keybinds[1] == 'Y', "feature row assignment persists");
        check(page.edits == featureRegistryBit(1), "feature row marks only its own edit bit");
        unifiedHotkeyTestKeys = {};
        page.draw(false, true);
        page.draw(false, true);
        config.keybinds[1] = 'B';

        page.click(1, 0, 0);
        unifiedHotkeyTestKeys['Y'] = true;
        page.draw(false, true);
        check(config.zoomKey == 'Y', "zoom action row assignment persists");
        unifiedHotkeyTestKeys = {};
        page.draw(false, true);
        page.draw(false, true);

        page.click(4, 5, 0);
        unifiedHotkeyTestKeys['Y'] = true;
        page.draw(false, true);
        check(!mapActionWriteLog.empty() && mapActionWriteLog.back()[0] == 5 && mapActionWriteLog.back()[1] == 'Y',
              "map action row assignment reaches the map owner");
        unifiedHotkeyTestKeys = {};
        page.draw(false, true);
        page.draw(false, true);
        mapActionWriteLog.clear();

        page.click(5, 0, 0);
        unifiedHotkeyTestKeys['Y'] = true;
        page.draw(false, true);
        check(config.inventorySortOptions.actionKey == 'Y', "inventory sort row assignment persists");
        unifiedHotkeyTestKeys = {};
        page.draw(false, true);
        page.draw(false, true);
        page.click(5, 3, 1);
        check(config.inventoryTransferOptions.cancelKey == 0, "inventory action row clear persists");
        config.inventoryTransferOptions.cancelKey = 'X';

        page.click(3, 12, 0);
        unifiedHotkeyTestKeys[VK_CONTROL] = true;
        unifiedHotkeyTestKeys['Y'] = true;
        page.draw(false, true);
        check(foreignWrites == 1 && foreignLastId == 12 && foreignLastKey == 'Y' && foreignLastModifiers == 1,
              "LHolo row assignment writes the owner's id and native Ctrl bit");
        unifiedHotkeyTestKeys = {};
        page.draw(false, true);
        page.draw(false, true);
        check(config.keybinds[31] == 'Z' && config.keybindModifiers[31] == 4,
              "a foreign write never touches unknown local slots");

        page.click(commandKeysMacroGroup, 3, 0);
        unifiedHotkeyTestKeys['Y'] = true;
        page.draw(false, true);
        check(config.commandKeys.keys[3] == 'Y', "unbound macro becomes assignable and armed");
        check(config.commandKeys.names[3] == "未割当マクロ" && config.commandKeys.commands[3] == "/say hello",
              "assigning a macro chord keeps its name and payload");
        unifiedHotkeyTestKeys = {};
        page.draw(false, true);
        page.draw(false, true);

        page.click(standaloneToggleGroupFastBlock, 0, 0);
        unifiedHotkeyTestKeys[VK_SHIFT] = true;
        unifiedHotkeyTestKeys['Y'] = true;
        page.draw(false, true);
        check(config.fastBlockPlacementToggleKey == 'Y' && config.fastBlockPlacementToggleModifiers == 2,
              "standalone toggle row assignment persists with its modifier");
        unifiedHotkeyTestKeys = {};
        page.draw(false, true);
        page.draw(false, true);

        // 4) Modifier-only keys are refused, as in the baseline. A chord
        // carrying that modifier is still accepted by the same capture modal.
        page.click(7,0,0);
        unifiedHotkeyTestKeys[VK_CONTROL]=true;
        page.draw(false,true);
        check(config.pickBlockKey=='V' && unifiedHotkeyTestCapturing(),"bare Ctrl does not alter the binding");
        unifiedHotkeyTestKeys['Y']=true;
        page.draw(false,true);
        check(config.pickBlockKey=='Y' && config.pickBlockModifiers==1,"Ctrl+Y preserves exact modifier semantics");
        unifiedHotkeyTestKeys={};
        page.draw(false,true);page.draw(false,true);
        config.pickBlockKey='V';config.pickBlockModifiers=0;

        // 5) Reserved keys, cancellation and ownership.
        page.click(0, 1, 0);
        for (unsigned reserved : {unsigned(VK_F10), unsigned(VK_F11)}) {
            unifiedHotkeyTestKeys[reserved] = true;
            page.draw();
            check(unifiedHotkeyTestCapturing() && config.keybinds[1] == 'B',
                  "reserved F10/F11 cannot be captured onto a row");
            unifiedHotkeyTestKeys[reserved] = false;
            page.draw();
        }
        unifiedHotkeyTestKeys[VK_ESCAPE] = true;
        page.draw(false, true);
        unifiedHotkeyTestKeys = {};
        page.draw(false, true);
        page.draw(false, true);
        check(!unifiedHotkeyTestCapturing() && config.keybinds[1] == 'B', "Esc cancels without a write");

        page.click(2, 0, 0);
        unifiedHotkeyTestOwner = false;
        unifiedHotkeyTestKeys['Y'] = true;
        page.draw(false, true);
        check(config.mapToggleKey == 'M' && !unifiedHotkeyTestCapturing(),
              "capture ownership loss cannot write a binding");
        unifiedHotkeyTestOwner = true;
        unifiedHotkeyTestKeys = {};
        page.draw(false, true);
        page.draw(false, true);

        page.click(2, 0, 0);
        cancelUnifiedHotkeyCapture();
        unifiedHotkeyTestKeys['Y'] = true;
        page.draw(false, true);
        check(config.mapToggleKey == 'M' && !unifiedHotkeyTestCapturing(),
              "a cancelled generation defeats a stale key edge");
        unifiedHotkeyTestKeys = {};
        page.draw(false, true);
        page.draw(false, true);

        // 6) Reset semantics stay exact for every kind of row.
        RuntimeConfig const defaults;
        config.keybinds[1] = 'J';
        page.click(0, 1, 2);
        check(config.keybinds[1] == defaults.keybinds[1], "feature row reset restores its default");
        check(config.keybindModifiers[1] == 8, "feature row reset restores the default mask");
        config.zoomKey = 'J';
        page.click(1, 0, 2);
        check(config.zoomKey == defaults.zoomKey, "zoom row reset restores its default");
        config.pickBlockKey = 'J';
        page.click(7, 0, 2);
        check(config.pickBlockKey == 0 && config.pickBlockModifiers == 8,
              "pick block reset keeps its unbound default");
        config.flexiblePlacementOptions.rotationKey = 'J';
        page.click(6, 0, 2);
        check(config.flexiblePlacementOptions.rotationKey == defaults.flexiblePlacementOptions.rotationKey,
              "placement row reset restores its default");
        config.commandKeys.keys[0] = 'J';
        page.click(commandKeysMacroGroup, 0, 2);
        check(config.commandKeys.keys[0] == 0 && config.commandKeys.modifiers[0] == 0,
              "macro reset unbinds the chord without touching name or payload");
        check(config.commandKeys.names[0] == "割当済み" && config.commandKeys.commands[0] == "/time set day",
              "macro reset keeps its saved name and command");
        config.commandKeys.keys[0] = 'T';

        // 7) Conflicts are projected from the same registry as before.
        config.zoomKey='Q';
        config.zoomModifiers=0;
        config.keybinds[0] = 'Q';              // Fullbright vs Zoom, same game context
        config.keybindModifiers[0] = 0;
        page.draw(false, true);
        check(page.probe(0, 0).conflictTop >= 0, "the dedicated page reports a real chord conflict");
        config.keybinds[0] = 0;

        // 8) Narrow screens keep every control reachable without clipping.
        for (auto viewport : {ImVec2{480, 800}, ImVec2{640, 480}, ImVec2{1024, 600}}) {
            ImGui::GetIO().DisplaySize = viewport;
            for (auto* window : page.context->Windows)
                if (std::string_view(window->Name) == "dedicated key page")
                    window->Size = {viewport.x - 24.f, viewport.y - 24.f};
            page.draw();
            page.draw();
            for (auto const& p : unifiedHotkeyUiProbes) {
                check(!p.visible||p.withinClip, "every visible narrow-screen control fits the content column");
                check(p.assignX != 0.f && p.assignY != 0.f, "narrow row still exposes Assign");
                check(p.clearX != 0.f && p.resetX != 0.f, "narrow row still exposes Clear/Reset");
            }
        }
        ImGui::GetIO().DisplaySize = {1280, 720};

        // 9) Leaving the page cancels any pending capture without a write.
        page.draw(false, true);
        page.click(0, 1, 0);
        check(unifiedHotkeyTestCapturing(), "capture active before leaving the page");
        unifiedHotkeyTestKeys['Y'] = true;
        cancelUnifiedHotkeyCapture();
        page.draw(false, true);
        check(!unifiedHotkeyTestCapturing() && config.keybinds[1] == defaults.keybinds[1],
              "page change cancels capture before the next key edge");
        unifiedHotkeyTestKeys = {};

        page.destroy();
        std::printf("Dedicated key page: %u checks PASS; all editable rows, assignment/clear/reset, "
                    "exact modifier capture, reserved keys, conflicts, narrow screens and cancellation; "
                    "synthetic ImGui only, Minecraft NOT_RUN\n", checks);
        return 0;
    } catch (std::exception const& error) {
        std::fprintf(stderr, "Dedicated key page FAILED after %u checks: %s\n", checks, error.what());
        page.destroy();
        return 1;
    }
}
