#include "gui/CommandKeysPage.h"
#include "core/RuntimePolicy.h"
#include <Windows.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <iostream>
#include <stdexcept>
#include <string>

namespace praxis::companion {
// The page only queries this status string; no scheduler is linked here.
std::string commandKeysStatus() { return "CommandKeys: テスト"; }
void commandKeysTestRemoveSlot(int slot);
} // namespace praxis::companion

namespace {
using namespace praxis::companion;
unsigned checks{};
void check(bool yes, char const* why) {
    ++checks;
    if (!yes) throw std::runtime_error(why);
}

struct Harness {
    ImGuiContext* context{};
    RuntimeConfig config{};
    bool changed{};
    ImGuiID add{}, enable{}, clearAll{}, confirmClear{}, cancelClear{};
    bool overflow{};
    std::string log;
};

ImGuiWindow* pageWindow() {
    return ImGui::FindWindowByName("CommandKeys UI test");
}
void frame(Harness& h, bool captureLog = false) {
    h.changed = false;
    ImGui::NewFrame();
    if (captureLog) ImGui::LogToBuffer();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::Begin("CommandKeys UI test");
    h.add = ImGui::GetID("マクロを追加");
    h.enable = ImGui::GetID("CommandKeysを有効にする（保存）");
    h.clearAll = ImGui::GetID("全マクロを削除");
    h.confirmClear = ImGui::GetID("削除を確定");
    h.cancelClear = ImGui::GetID("キャンセル");
    drawCommandKeysPage(h.config, h.changed);
    auto* window = ImGui::GetCurrentWindow();
    h.overflow = window->DC.CursorMaxPos.x > window->WorkRect.Max.x + 1.0f;
    ImGui::End();
    if (captureLog) {
        h.log = h.context->LogBuffer.c_str();
        ImGui::LogFinish();
    }
    check(h.context->ErrorCountCurrentFrame == 0, "CommandKeys page has no ImGui errors");
    check(h.context->FontStack.empty() && h.context->ColorStack.empty()
          && h.context->StyleVarStack.empty(), "CommandKeys page restores borrowed stacks");
    ImGui::Render();
}
void click(Harness& h, ImGuiID id) {
    auto* window = pageWindow();
    check(window && id, "click target exists");
    ImGui::FocusWindow(window);
    ImGui::ActivateItemByID(id);
    frame(h);
}
} // namespace

int main() {
    try {
        Harness h;
        h.context = ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.DisplaySize = {900, 800};
        io.DeltaTime = 1.0f / 60.0f;
        io.ConfigErrorRecoveryEnableAssert = false;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.Fonts->AddFontDefault();
        unsigned char* pixels{};
        int atlasWidth{}, atlasHeight{};
        io.Fonts->GetTexDataAsRGBA32(&pixels, &atlasWidth, &atlasHeight);
        check(pixels && atlasWidth > 0 && atlasHeight > 0, "headless font atlas builds");
        io.Fonts->SetTexID(ImTextureID{1});

        frame(h, true);
        check(h.log.find("CommandKeysを有効にする（保存）") != std::string::npos,
              "Japanese persisted enable toggle is visible");
        check(h.log.find("session-only") == std::string::npos
              && h.log.find("Apply and ENABLE") == std::string::npos,
              "old session-only/English apply text is gone");
        check(!h.overflow, "CommandKeys page fits the normal content width");
        // Negative contract: this page owns macro creation/editing only. Chord
        // assignment lives on the dedicated key page, so no press-to-bind,
        // clear or modifier control may exist here.
        check(h.log.find("キーを押して割当") == std::string::npos
              && h.log.find("キーを解除") == std::string::npos
              && h.log.find("修飾キーを問わない (Any)") == std::string::npos
              && h.log.find("キー入力待ち") == std::string::npos,
              "CommandKeys page exposes no page-local key assignment control");
        check(h.log.find("キー割当") != std::string::npos,
              "help text points at the dedicated key assignment page");

        // A new macro can be created and persisted while it is still unbound.
        click(h, h.add);
        check(h.changed, "creating a macro still uses the normal save path");
        frame(h, true);
        check(h.config.commandKeys.keys[0] == 0, "new macro is saved unbound");
        check(!h.config.commandKeys.names[0].empty() && !h.config.commandKeys.commands[0].empty(),
              "a created macro keeps its name and command payload");
        check(h.log.find("未割当") != std::string::npos,
              "unbound macro reports its state as read-only text");
        check(h.log.find("キーを押して割当") == std::string::npos,
              "unbound macro still exposes no assigning button here");

        // Existing saved chord stays untouched while the payload/timing draft
        // is edited, and the page never writes a stale chord over it.
        h.config.commandKeys.keys[0] = 'H';
        h.config.commandKeys.modifiers[0] = 0;
        frame(h); // page adopts the externally saved chord (draft was clean)
        frame(h, true);
        check(h.config.commandKeys.keys[0] == 'H', "saved chord survives a redraw");
        check(h.log.find("H") != std::string::npos, "saved chord is reported read-only");

        click(h, h.enable);
        check(h.config.commandKeys.enableOnStart, "persisted enable toggle is saved");
        check(h.changed, "enable toggle uses the same runtime save path");
        check(h.config.commandKeys.keys[0] == 'H',
              "enable toggle never rewrites the stored chord");

        io.DisplaySize = {480, 800};
        frame(h, true);
        check(!h.overflow, "CommandKeys page remains inside a narrow content column");
        check(h.log.find("CommandKeysを有効にする（保存）") != std::string::npos,
              "narrow layout keeps the persisted enable toggle");
        check(h.log.find("割当キー") != std::string::npos,
              "narrow layout keeps the read-only chord report");

        // Audit: the persisted enable switch saves even while the draft holds
        // an empty name that would fail full validation.
        bool const enabledBefore = h.config.commandKeys.enableOnStart;
        h.config.commandKeys.names[0].clear();
        frame(h);
        click(h, h.enable);
        check(h.config.commandKeys.enableOnStart == !enabledBefore,
              "enable switch saves while the macro draft is invalid");
        check(h.changed, "enable save during an invalid draft uses the runtime save path");
        check(h.config.commandKeys.keys[0] == 'H' && h.config.commandKeys.names[0].empty(),
              "enable save does not persist the invalid draft");
        h.config.commandKeys.names[0] = "マクロ 1";
        frame(h);

        // Audit: destructive clear-all requires an explicit confirmation.
        click(h, h.clearAll);
        check(!h.config.commandKeys.names[0].empty(),
              "clear-all first click only arms a confirmation");
        click(h, h.cancelClear);
        check(!h.config.commandKeys.names[0].empty(), "clear-all confirmation can be cancelled");
        click(h, h.clearAll);
        click(h, h.confirmClear);
        check(h.config.commandKeys.names[0].empty() && h.config.commandKeys.keys[0] == 0,
              "confirmed clear-all deletes every macro through the save path");

        // Audit: deleting during any page state never re-targets another macro.
        click(h, h.add);
        click(h, h.add);
        commandKeysTestRemoveSlot(0);
        frame(h);
        check(!h.config.commandKeys.names[0].empty() && h.config.commandKeys.names[1].empty(),
              "removing an earlier macro keeps the remaining macro in place");

        ImGui::DestroyContext(h.context);
        std::cout << "CommandKeys page macro editing/localization/read-only chord: " << checks
                  << " checks PASS; key assignment covered by the dedicated page; real Minecraft input NOT_RUN\n";
        return 0;
    } catch (std::exception const& error) {
        std::cerr << "CommandKeys UI FAILED after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
}
