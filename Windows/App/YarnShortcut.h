#pragma once
#include "Settings.h"
#include <windows.h>
#include <string_view>

namespace cat {
struct ModifierChoice { unsigned flags; const wchar_t* label; };
inline constexpr ModifierChoice yarnModifiers[] = {
    {MOD_ALT, L"Alt"}, {MOD_CONTROL, L"Ctrl"}, {MOD_CONTROL | MOD_ALT, L"Ctrl+Alt"},
    {MOD_CONTROL | MOD_SHIFT, L"Ctrl+Shift"}, {MOD_ALT | MOD_SHIFT, L"Alt+Shift"},
    {MOD_CONTROL | MOD_ALT | MOD_SHIFT, L"Ctrl+Alt+Shift"}
};
inline constexpr std::string_view yarnKeys = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
}
