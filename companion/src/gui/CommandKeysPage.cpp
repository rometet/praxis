#include "gui/CommandKeysPage.h"
#include "platform/CommandKeysRuntime.h"
#include "core/RuntimePolicy.h"
#include "gui/KeyText.h"
#include <Windows.h>
#include <imgui.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <vector>

namespace praxis::companion {
namespace {
std::vector<CommandKeyMacro> editing;
bool draftEnable{};
bool initialized{};
bool dirty{};
bool externalChange{};
bool clearAllArmed{};
CommandKeysConfig lastObserved{};
std::string message;

void adopt(CommandKeysConfig const& config) {
    editing = commandKeysUiFromConfig(config);
    draftEnable = config.enableOnStart;
    lastObserved = config;
    dirty = false;
    externalChange = false;
    clearAllArmed = false;
    message.clear();
    initialized = true;
}
bool profileDraftValid() {
    std::vector<CommandKeyMacro> active;
    for (auto const& macro : editing) {
        if (macro.name.empty() || macro.payloads.empty()) return false;
        if (macro.mode == CommandKeyMode::Type) return false;
        if (macro.hotkey.key == 0) continue;  // persisted inactive draft
        if (!commandKeysCaptureAllowed(macro.hotkey.key)) return false;
        active.push_back(macro);
    }
    return validCommandKeyProfile(active);
}
void removeMacroAt(int index) {
    if (index < 0 || index >= static_cast<int>(editing.size())) return;
    editing.erase(editing.begin() + index);
    dirty = true;
    message = "マクロを削除しました。保存されます。";
}
std::string conflictText(std::size_t index) {
    std::string out;
    for (std::size_t other = 0; other < editing.size(); ++other) {
        if (other == index) continue;
        if (!hotkeyConflict(editing[index].hotkey, editing[other].hotkey)) continue;
        if (!out.empty()) out += " / ";
        out += editing[other].name.empty() ? "(名称未設定)" : editing[other].name;
    }
    return out;
}
unsigned actionBudget(CommandKeyMacro const& macro) noexcept {
    unsigned const repeats = macro.mode == CommandKeyMode::Repeat ? macro.repeats : 1u;
    return static_cast<unsigned>(macro.payloads.size()) * repeats;
}
} // namespace

void cancelCommandKeysCapture() noexcept {
    // Key capture lives on the dedicated hotkey page; this page keeps the
    // hook so its existing callers stay valid.
}

void drawCommandKeysPage(RuntimeConfig& config, bool& changed) {
    if (!initialized) adopt(config.commandKeys);
    else if (config.commandKeys != lastObserved) {
        if (!dirty) adopt(config.commandKeys);
        else externalChange = true;
    }

    ImGui::TextUnformatted("CommandKeys");
    ImGui::TextDisabled("実行キーは「キー割当」で設定します。");

    bool enable = draftEnable;
    if (ImGui::Checkbox("CommandKeysを有効にする（保存）", &enable)) {
        draftEnable = enable;
        // The ON/OFF switch persists immediately, independent of any invalid
        // draft: an unfinished macro list must never block arming or disarming
        // the runtime. The saved enable state rides on the last observed
        // profile; the (possibly invalid) draft keeps its own unsaved badge.
        CommandKeysConfig savedEnable = lastObserved;
        savedEnable.enableOnStart = enable;
        if (config.commandKeys != savedEnable) {
            config.commandKeys = savedEnable;
            changed = true;
        }
        lastObserved = savedEnable;
    }
    ImGui::SameLine();
    if (dirty) ImGui::TextColored({1.f, .72f, .28f, 1.f}, "未保存");
    else ImGui::TextColored({.34f, .84f, .55f, 1.f}, "保存済み");
    if (!draftEnable)
        ImGui::TextDisabled("現在OFF: マクロは実行されません。上のチェックでONにできます。");

    if (externalChange) {
        ImGui::TextColored({1.f, .72f, .28f, 1.f},
            "設定が別の画面またはプロファイルで変更されました。保存するとこの画面の下書きで上書きします。");
        if (ImGui::Button("変更を破棄して再読込")) {
            adopt(config.commandKeys);
            message = "保存済みの設定を読み直しました。";
        }
        ImGui::SameLine();
        if (ImGui::Button("この下書きで上書き保存")) externalChange = false;
        ImGui::SameLine();
    }
    if (ImGui::Button("マクロを追加") && editing.size() < commandKeyMacroMax) {
        CommandKeyMacro macro;
        macro.name = "マクロ " + std::to_string(editing.size() + 1);
        macro.hotkey = HotkeyChord{};
        macro.hotkey.contexts = 1;
        macro.mode = CommandKeyMode::Send;
        macro.conflict = CommandKeyConflictPolicy::Ignore;
        macro.payloads = {"/say hello"};
        macro.delayMs = 250;
        macro.repeats = 1;
        editing.push_back(std::move(macro));
        dirty = true;
        message = "マクロを追加しました。キー未割当のまま保存でき、「キー割当」画面で実行キーを割り当てられます。";
    }
    if (!editing.empty()) {
        ImGui::SameLine();
        if (clearAllArmed) {
            ImGui::TextColored({1.f, .55f, .35f, 1.f}, "すべてのマクロを削除しますか？");
            ImGui::SameLine();
            if (ImGui::Button("削除を確定")) {
                editing.clear();
                clearAllArmed = false;
                dirty = true;
                message = "すべてのマクロを削除しました。保存されます。";
            }
            ImGui::SameLine();
            if (ImGui::Button("キャンセル")) {
                clearAllArmed = false;
                message = "全マクロ削除をキャンセルしました。";
            }
        } else if (ImGui::Button("全マクロを削除")) {
            clearAllArmed = true;
            message = "もう一度「削除を確定」を押すと、すべてのマクロを削除します。";
        }
    }
    if (dirty && ImGui::Button("編集を取り消して再読込")) {
        adopt(config.commandKeys);
        message = "保存済みの設定を読み直しました。";
    }

    ImGui::SeparatorText("マクロ");
    int remove = -1;
    for (std::size_t i = 0; i < editing.size(); ++i) {
        auto& macro = editing[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::SeparatorText(macro.name.empty() ? "(名称未設定)" : macro.name.c_str());

        char name[commandKeyNameLengthMax + 1]{};
        std::snprintf(name, sizeof(name), "%s", macro.name.c_str());
        ImGui::SetNextItemWidth(-1.f);
        if (ImGui::InputTextWithHint("##name", "マクロ名", name, sizeof(name))) {
            macro.name = name;
            dirty = true;
        }

        // Read-only chord report: the dedicated hotkey page is the only place
        // that assigns, clears or resets a macro key.
        ImGui::TextWrapped("割当キー: %s", macro.hotkey.key == 0 ? "未割当（「キー割当」で設定）"
            : hotkeyDisplayName(macro.hotkey.key, macro.hotkey.modifiers).c_str());

        int mode = static_cast<int>(macro.mode);
        if (ImGui::Combo("動作", &mode, "1回送信\0順番に送信\0繰り返し送信\0")) {
            macro.mode = static_cast<CommandKeyMode>(mode);
            if (macro.mode != CommandKeyMode::Repeat) macro.repeats = 1;
            dirty = true;
        }
        ImGui::SetNextItemWidth(180.f);
        int delay = static_cast<int>(macro.delayMs);
        if (ImGui::SliderInt("送信間隔 (ms)", &delay,
                static_cast<int>(commandKeyDelayMinMs), static_cast<int>(commandKeyDelayMaxMs))) {
            macro.delayMs = static_cast<unsigned>(delay);
            dirty = true;
        }
        if (macro.mode == CommandKeyMode::Repeat) {
            ImGui::SetNextItemWidth(180.f);
            int repeats = static_cast<int>(macro.repeats);
            if (ImGui::SliderInt("繰り返し回数", &repeats, 1, static_cast<int>(commandKeyRepeatMax))) {
                macro.repeats = static_cast<unsigned>(repeats);
                dirty = true;
            }
            if (ImGui::Checkbox("キーを離すまで繰り返す", &macro.repeatWhileHeld)) dirty = true;
        }

        for (std::size_t line = 0; line < macro.payloads.size(); ++line) {
            ImGui::PushID(static_cast<int>(line));
            char payload[commandKeyPayloadLengthMax + 1]{};
            std::snprintf(payload, sizeof(payload), "%s", macro.payloads[line].c_str());
            ImGui::SetNextItemWidth(-1.f);
            if (ImGui::InputTextWithHint("##payload", "コマンドまたはチャット (1行)", payload, sizeof(payload))) {
                macro.payloads[line] = payload;
                dirty = true;
            }
            ImGui::PopID();
        }
        if (macro.payloads.size() < commandKeyPayloadsMax && ImGui::SmallButton("行を追加")) {
            macro.payloads.emplace_back("/say hello");
            dirty = true;
        }
        ImGui::SameLine();
        if (macro.payloads.size() > 1 && ImGui::SmallButton("最後の行を削除")) {
            macro.payloads.pop_back();
            dirty = true;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("このマクロを削除")) remove = static_cast<int>(i);

        auto const conflicts = conflictText(i);
        if (!conflicts.empty()) {
            bool const both = macro.conflict == CommandKeyConflictPolicy::Both;
            ImGui::TextColored(both ? ImVec4{.95f, .78f, .35f, 1.f} : ImVec4{1.f, .55f, .35f, 1.f},
                both ? "同じキーのマクロ（同時実行を許可）: %s" : "キーの重複（保存できますが実行されません）: %s",
                conflicts.c_str());
        }
        ImGui::TextDisabled("1回の押下で送る操作数: %u / 上限256", actionBudget(macro));
        ImGui::PopID();
    }
    if (remove >= 0) removeMacroAt(remove);

    if (editing.empty()) ImGui::TextDisabled("マクロはまだありません。");
    if (!externalChange && dirty) {
        bool const valid = profileDraftValid();
        if (valid) {
            CommandKeysConfig next;
            if (commandKeysConfigFromMacros(editing, draftEnable, next)) {
                if (config.commandKeys != next) {
                    config.commandKeys = next;
                    changed = true;
                }
                lastObserved = next;
                dirty = false;
            }
        } else {
            ImGui::TextColored({1.f, .55f, .35f, 1.f},
                "未保存: 名前・キー・コマンド行・回数を確認してください。未割当のキー、重複、未対応キーがある間は保存しません。");
        }
    }

    ImGui::Separator();
    ImGui::TextWrapped("保存したマクロを、ゲーム操作中に指定キーの新しい押下で実行します。設定は設定ファイルへ保存され、再起動・ワールド移動後も維持されます。");
    ImGui::TextWrapped("開始・参加時に自動実行はしません。サーバーでの実行可否と権限はサーバー側の判定に従います。");
    ImGui::TextDisabled("初期値はOFFです。OFFでもマクロ設定は保持されます。入力欄は1行ずつ保存されます。");
    ImGui::PushStyleColor(ImGuiCol_Text,ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("割当キーと修飾キーは「キー割当」画面で設定します。キー未割当のマクロもここで保存でき、"
        "「キー割当」に自動で並ぶので、あとから実行キーを割り当てられます。");
    ImGui::PopStyleColor();

    ImGui::TextWrapped("実行状態: %s", commandKeysStatus().c_str());
    if (!message.empty()) ImGui::TextWrapped("%s", message.c_str());
    ImGui::TextDisabled("対応する動作: 1回送信 / 順番に送信 / 繰り返し送信。Type（チャット入力）は未対応です。");
    ImGui::TextDisabled("マクロはセッション限りではありません。ON/OFFと全設定は設定ファイルに保存されます。");
}
#ifdef PRAXIS_COMMANDKEYS_UI_TEST
void commandKeysTestRemoveSlot(int slot) {
    removeMacroAt(slot);
}
#endif
} // namespace praxis::companion
