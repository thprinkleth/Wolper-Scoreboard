#include "GameScoreboardCommands.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <cwctype>
#include <string>
#include <string_view>
#include <utility>

#include "SDK.hpp"
#include "src/Game/GameContext.h"
#include "src/Input/InputBinding.h"

namespace {
    // UE3 FUNC_Exec. Key bindings and console input only run functions that
    // carry it; script calls, such as the end-of-match screen, ignore it.
    constexpr unsigned long kFuncExec = 0x200;
    constexpr ULONGLONG kLookupRetryMs = 1000;
    // The game rebinds keys from its menu and rebuilds bindings from its ini.
    constexpr ULONGLONG kBindingRefreshMs = 250;
    // Bindings run aliases such as GBA_ScoreBoard, which may run other aliases.
    constexpr int kMaxAliasDepth = 4;

    // The game's hold binding runs ViewScoreboard, its toggle ToggleScoreBoard.
    struct Commands {
        UFunction* view = nullptr;
        UFunction* toggle = nullptr;
    };
    Commands g_commands;
    ULONGLONG g_nextLookup = 0;

    struct BoundCommands {
        bool view = false;
        bool toggle = false;
    };
    BoundCommands g_shared;
    BoundCommands g_suppressed;
    ULONGLONG g_nextBindingRefresh = 0;

    // One GObjects pass; full names are only built for matching short names.
    bool ResolveCommands() {
        if (g_commands.view && g_commands.toggle) return true;
        const ULONGLONG now = GetTickCount64();
        if (now < g_nextLookup || !UObject::GObjects) return false;
        g_nextLookup = now + kLookupRetryMs;

        const int32_t viewName = FName("ViewScoreboard").Index;
        const int32_t toggleName = FName("ToggleScoreBoard").Index;
        auto& objects = UObject::GetGlobalObjects();
        for (auto index = 0u; index < objects.Num(); ++index) {
            UObject* object = objects.GetByIndex(index);
            if (!object) continue;
            const int32_t name = object->Name.Index;
            if (name == viewName && object->GetFullName() == "Function TgClient.TgGameHUD.ViewScoreboard") {
                g_commands.view = static_cast<UFunction*>(object);
            } else if (name == toggleName && object->GetFullName() == "Function TgClient.TgGameHUD.ToggleScoreBoard") {
                g_commands.toggle = static_cast<UFunction*>(object);
            }
        }
        return g_commands.view && g_commands.toggle;
    }

    using KeyNames = std::array<const char*, 2>;

    // The game's names for an InputBinding code. Shift, Ctrl, and Alt without a
    // side match either side.
    KeyNames GameKeyNames(const int code) {
        static constexpr const char* kLetters[] = {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z"};
        static constexpr const char* kDigits[] = {"Zero", "One", "Two", "Three", "Four", "Five", "Six", "Seven", "Eight", "Nine"};
        static constexpr const char* kNumPad[] = {"NumPadZero", "NumPadOne", "NumPadTwo", "NumPadThree", "NumPadFour", "NumPadFive", "NumPadSix", "NumPadSeven", "NumPadEight", "NumPadNine"};
        static constexpr const char* kFunctionKeys[] = {"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12", "F13", "F14", "F15", "F16", "F17", "F18", "F19", "F20", "F21", "F22", "F23", "F24"};
        if (code >= 'A' && code <= 'Z') return {kLetters[code - 'A']};
        if (code >= '0' && code <= '9') return {kDigits[code - '0']};
        if (code >= VK_NUMPAD0 && code <= VK_NUMPAD9) return {kNumPad[code - VK_NUMPAD0]};
        if (code >= VK_F1 && code <= VK_F24) return {kFunctionKeys[code - VK_F1]};

        using enum InputBinding::GamepadButton;
        struct KeyEntry {
            int code;
            KeyNames names;
        };
        static constexpr KeyEntry kKeys[] = {
            {VK_LBUTTON, {"LeftMouseButton"}},
            {VK_RBUTTON, {"RightMouseButton"}},
            {VK_MBUTTON, {"MiddleMouseButton"}},
            {VK_XBUTTON1, {"ThumbMouseButton"}},
            {VK_XBUTTON2, {"ThumbMouseButton2"}},
            {VK_BACK, {"BackSpace"}},
            {VK_TAB, {"Tab"}},
            {VK_RETURN, {"Enter"}},
            {VK_PAUSE, {"Pause"}},
            {VK_CAPITAL, {"CapsLock"}},
            {VK_ESCAPE, {"Escape"}},
            {VK_SPACE, {"SpaceBar"}},
            {VK_PRIOR, {"PageUp"}},
            {VK_NEXT, {"PageDown"}},
            {VK_END, {"End"}},
            {VK_HOME, {"Home"}},
            {VK_LEFT, {"Left"}},
            {VK_UP, {"Up"}},
            {VK_RIGHT, {"Right"}},
            {VK_DOWN, {"Down"}},
            {VK_INSERT, {"Insert"}},
            {VK_DELETE, {"Delete"}},
            {VK_MULTIPLY, {"Multiply"}},
            {VK_ADD, {"Add"}},
            {VK_SUBTRACT, {"Subtract"}},
            {VK_DECIMAL, {"Decimal"}},
            {VK_DIVIDE, {"Divide"}},
            {VK_NUMLOCK, {"NumLock"}},
            {VK_SCROLL, {"ScrollLock"}},
            {VK_SHIFT, {"LeftShift", "RightShift"}},
            {VK_LSHIFT, {"LeftShift"}},
            {VK_RSHIFT, {"RightShift"}},
            {VK_CONTROL, {"LeftControl", "RightControl"}},
            {VK_LCONTROL, {"LeftControl"}},
            {VK_RCONTROL, {"RightControl"}},
            {VK_MENU, {"LeftAlt", "RightAlt"}},
            {VK_LMENU, {"LeftAlt"}},
            {VK_RMENU, {"RightAlt"}},
            {VK_OEM_1, {"Semicolon"}},
            {VK_OEM_PLUS, {"Equals"}},
            {VK_OEM_COMMA, {"Comma"}},
            {VK_OEM_MINUS, {"Underscore"}},
            {VK_OEM_PERIOD, {"Period"}},
            {VK_OEM_2, {"Slash"}},
            {VK_OEM_3, {"Tilde"}},
            {VK_OEM_4, {"LeftBracket"}},
            {VK_OEM_5, {"Backslash"}},
            {VK_OEM_6, {"RightBracket"}},
            {VK_OEM_7, {"Quote"}},
            {static_cast<int>(A), {"XboxTypeS_A"}},
            {static_cast<int>(B), {"XboxTypeS_B"}},
            {static_cast<int>(X), {"XboxTypeS_X"}},
            {static_cast<int>(Y), {"XboxTypeS_Y"}},
            {static_cast<int>(DpadUp), {"XboxTypeS_DPad_Up"}},
            {static_cast<int>(DpadDown), {"XboxTypeS_DPad_Down"}},
            {static_cast<int>(DpadLeft), {"XboxTypeS_DPad_Left"}},
            {static_cast<int>(DpadRight), {"XboxTypeS_DPad_Right"}},
            {static_cast<int>(LeftBumper), {"XboxTypeS_LeftShoulder"}},
            {static_cast<int>(RightBumper), {"XboxTypeS_RightShoulder"}},
            {static_cast<int>(LeftStick), {"XboxTypeS_LeftThumbstick"}},
            {static_cast<int>(RightStick), {"XboxTypeS_RightThumbstick"}},
            {static_cast<int>(Back), {"XboxTypeS_Back"}},
            {static_cast<int>(Start), {"XboxTypeS_Start"}},
            {static_cast<int>(LeftTrigger), {"XboxTypeS_LeftTrigger"}},
            {static_cast<int>(RightTrigger), {"XboxTypeS_RightTrigger"}},
        };
        const auto key = std::ranges::find(kKeys, code, &KeyEntry::code);
        return key != std::end(kKeys) ? key->names : KeyNames{};
    }

    // Game names, commands, and aliases are case-insensitive.
    bool EqualsIgnoreCase(const std::wstring_view token, const std::string_view name) {
        return std::ranges::equal(token, name, [](const wchar_t left, const char right) { return std::towlower(left) == std::towlower(static_cast<unsigned char>(right)); });
    }

    bool IsKey(const std::string& name, const KeyNames& keys) {
        return std::ranges::any_of(keys, [&](const char* key) { return key && _stricmp(name.c_str(), key) == 0; });
    }

    void AddCommands(const TArray<FKeyBind>& bindings, const FString& command, BoundCommands& found, const int depth) {
        if (!command.IsValid()) return;
        constexpr std::wstring_view kSeparators = L" \t|";
        const std::wstring_view text = command.c_str();
        size_t start = text.find_first_not_of(kSeparators);
        while (start != std::wstring_view::npos) {
            const size_t end = std::min(text.find_first_of(kSeparators, start), text.size());
            const std::wstring_view token = text.substr(start, end - start);
            start = text.find_first_not_of(kSeparators, end);
            if (EqualsIgnoreCase(token, "ViewScoreboard")) {
                found.view = true;
            } else if (EqualsIgnoreCase(token, "ToggleScoreBoard")) {
                found.toggle = true;
            } else if (depth < kMaxAliasDepth) {
                for (size_t index = 0; index < bindings.Num(); ++index) {
                    if (EqualsIgnoreCase(token, bindings[index].Name.GetName())) AddCommands(bindings, bindings[index].Command, found, depth + 1);
                }
            }
        }
    }

    BoundCommands FindSharedCommands(const int toggleKey, const int holdKey) {
        BoundCommands found;
        APlayerController* const controller = GameContext::LocalController;
        const UPlayerInput* const input = controller ? controller->PlayerInput : nullptr;
        if (!input) return found;

        const KeyNames toggleNames = GameKeyNames(toggleKey);
        const KeyNames holdNames = GameKeyNames(holdKey);
        const TArray<FKeyBind>& bindings = input->Bindings;
        for (size_t index = 0; index < bindings.Num(); ++index) {
            const std::string name = bindings[index].Name.GetName();
            if (IsKey(name, toggleNames) || IsKey(name, holdNames)) AddCommands(bindings, bindings[index].Command, found, 0);
        }
        return found;
    }

    // The key the game would see. A combination's key is the game's own until its Ctrl, Alt or Shift is held.
    int HeldKey(const int binding) {
        const int modifiers = InputBinding::ModifiersOf(binding);
        if (modifiers == 0 || (InputBinding::HeldModifiers() & modifiers) == modifiers) return InputBinding::KeyOf(binding);
        return InputBinding::Unbound;
    }

    void SetExec(UFunction* command, const bool exec) {
        if (exec) {
            command->FunctionFlags |= kFuncExec;
        } else {
            command->FunctionFlags &= ~kFuncExec;
        }
    }
} // namespace

namespace GameScoreboardCommands {
    void Update(const bool active, const int toggleBinding, const int holdBinding) {
        static std::pair<int, int> previousKeys;
        const ULONGLONG now = GetTickCount64();
        if (!active) {
            g_shared = {};
            g_nextBindingRefresh = 0;
        } else if (const std::pair keys{HeldKey(toggleBinding), HeldKey(holdBinding)}; keys != previousKeys || now >= g_nextBindingRefresh) {
            g_shared = FindSharedCommands(keys.first, keys.second);
            previousKeys = keys;
            g_nextBindingRefresh = now + kBindingRefreshMs;
        }
        if ((g_shared.view == g_suppressed.view && g_shared.toggle == g_suppressed.toggle) || !ResolveCommands()) return;
        SetExec(g_commands.view, !g_shared.view);
        SetExec(g_commands.toggle, !g_shared.toggle);
        g_suppressed = g_shared;
    }
} // namespace GameScoreboardCommands
