#include "../App/Panel.h"
#include "../App/PreferencesPopup.h"
#include "../App/Update.h"
#include "../App/YarnShortcut.h"
#include <commctrl.h>
#include <objbase.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>

using namespace cat;
namespace fs = std::filesystem;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

static void checkUpdate(const fs::path& dir) {
    const std::string hash = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    const std::string sums = hash + "  CatCursor-v1.10.0-macos-universal.zip\n" +
                             hash + "  CatCursor-v1.10.0-windows-x64.exe\r\n";
    auto pkg = parseUpdate(sums, "1.9.9");
    CHECK(pkg && pkg->version == "1.10.0" && pkg->sha256 == hash);
    CHECK(hasCurrentUpdate(sums, "1.10.0"));
    CHECK(!hasCurrentUpdate(sums, "1.9.9"));
    for (auto version : {"1.10.0-beta", "1.10", "1.10.0.1", "1.10.999999", "../1.1.1"})
        CHECK(!parseUpdate(hash + "  CatCursor-v" + version + "-windows-x64.exe", "1.9.9"));
    CHECK(!parseUpdate(std::string(64, 'x') + "  CatCursor-v2.0.0-windows-x64.exe", "1.0.0"));
    CHECK(!parseUpdate(hash + "  CatCursor-v2.0.0-windows-x64.exe.bak", "1.0.0"));
    auto file = dir / L"sample.tmp";
    CHECK(!verifyUpdate(file.wstring(), hash));
    std::ofstream(file, std::ios::binary) << "abc";
    CHECK(verifyUpdate(file.wstring(), hash));
    std::ofstream(file, std::ios::binary) << "abd";
    CHECK(!verifyUpdate(file.wstring(), hash));
}

static void checkSettings() {
    auto s = Settings::load();
    CHECK(!s.autoUpdate && !s.launchAtStartup && s.yarnShortcut == defaultYarnShortcut);
    s.autoUpdate = true;
    s.rest = false;
    s.yarnShortcut = {MOD_CONTROL | MOD_SHIFT, '8'};
    s.save();
    auto copy = Settings::load();
    CHECK(copy.autoUpdate && !copy.rest && copy.yarnShortcut == s.yarnShortcut && !copy.launchAtStartup);
    CHECK(s.applyLaunchAtStartup(true));
    CHECK(Settings::load().launchAtStartup);
    wchar_t command[512]{}, exe[MAX_PATH]{};
    DWORD bytes = sizeof(command);
    CHECK(RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                       L"CatCursor", RRF_RT_REG_SZ, nullptr, command, &bytes) == ERROR_SUCCESS);
    CHECK(GetModuleFileNameW(nullptr, exe, MAX_PATH));
    CHECK(command == std::wstring(L"\"") + exe + L"\"");
    const wchar_t missing[] = L"\"C:\\CatCursor-tests\\missing.exe\"";
    CHECK(RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"CatCursor",
                         REG_SZ, missing, sizeof(missing)) == ERROR_SUCCESS);
    CHECK(!Settings::load().launchAtStartup);
    CHECK(s.applyLaunchAtStartup(true) && Settings::load().launchAtStartup);
    s.rest = true;
    s.save();
    CHECK(Settings::load().launchAtStartup);
    CHECK(s.applyLaunchAtStartup(false) && !Settings::load().launchAtStartup);
}


static void checkPopup() {
    Settings s;
    int changes = 0, checks = 0;
    PreferencesPopup* popup = nullptr;
    Panel panel(s, []{}, [](CatClip){}, [](float){}, [](CatSoundCue){}, [&]{popup->show();});
    PreferencesPopup prefs(s, panel.hwnd(), [&]{ ++changes; }, [&]{ ++checks; }, [&](YarnShortcut choice){
        if (choice == YarnShortcut{MOD_CONTROL | MOD_ALT, 'P'}) return false;
        s.yarnShortcut = choice;
        return true;
    });
    popup = &prefs;
    panel.show();
    HWND gear = GetDlgItem(panel.hwnd(), 115);
    HWND stage = FindWindowExW(panel.hwnd(), nullptr, L"CatCursorPanelStage", nullptr);
    RECT a{}, b{}, intersection{};
    CHECK(GetWindowRect(gear, &a) && GetWindowRect(stage, &b));
    CHECK(!IntersectRect(&intersection, &a, &b) && a.right < b.left);
    RECT owner{};
    CHECK(GetClientRect(panel.hwnd(), &owner));
    MapWindowPoints(panel.hwnd(), nullptr, reinterpret_cast<POINT*>(&owner), 2);
    const int margin = MulDiv(24, GetDpiForWindow(panel.hwnd()), 96);
    CHECK(std::abs(a.left - owner.left - margin) <= 1 && std::abs(owner.bottom - a.bottom - margin) <= 1);
    SendMessageW(gear, BM_CLICK, 0, 0);
    HWND window = prefs.hwnd();
    CHECK(IsWindowVisible(window) && GetWindow(window, GW_OWNER) == panel.hwnd());
    CHECK(!(GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION));
    RECT closeRect{}, client{};
    CHECK(GetWindowRect(GetDlgItem(window, 207), &closeRect) && GetClientRect(window, &client));
    MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&closeRect), 2);
    CHECK(closeRect.top < MulDiv(60, GetDpiForWindow(window), 96) && closeRect.right > client.right - MulDiv(60, GetDpiForWindow(window), 96));
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    CHECK(GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi));
    CHECK(GetWindowRect(window, &a) && IntersectRect(&b, &a, &mi.rcWork) && EqualRect(&a, &b));
    auto checkCenter = [&]{
        RECT popupRect{}, parent{};
        CHECK(GetWindowRect(window, &popupRect) && GetWindowRect(panel.hwnd(), &parent));
        CHECK(std::abs(popupRect.left + popupRect.right - parent.left - parent.right) <= 1);
        CHECK(std::abs(popupRect.top + popupRect.bottom - parent.top - parent.bottom) <= 1);
    };
    checkCenter();
    auto checkBounds = [&]{
        RECT client{};
        CHECK(GetClientRect(window, &client));
        for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            if (!IsWindowVisible(child)) continue;
            RECT r{};
            CHECK(GetWindowRect(child, &r));
            MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&r), 2);
            CHECK(r.left >= 0 && r.top >= 0 && r.right <= client.right && r.bottom <= client.bottom);
            for (HWND other = GetWindow(child, GW_HWNDNEXT); other; other = GetWindow(other, GW_HWNDNEXT)) {
                if (!IsWindowVisible(other)) continue;
                RECT sibling{};
                CHECK(GetWindowRect(other, &sibling));
                MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&sibling), 2);
                CHECK(!IntersectRect(&intersection, &r, &sibling));
            }
        }
    };
    checkBounds();
    for (UINT dpi : {96u, 144u, 192u}) {
        SendMessageW(window, WM_DPICHANGED, MAKELONG(dpi, dpi), reinterpret_cast<LPARAM>(&a));
        checkBounds();
    }
    auto click = [&](int id){ SendDlgItemMessageW(window, id, BM_CLICK, 0, 0); };
    click(201);
    CHECK(s.launchAtStartup && s.launchAtStartupEnabled() && !s.autoUpdate);
    CHECK(s.applyLaunchAtStartup(false));
    click(202);
    CHECK(!s.launchAtStartupEnabled() && s.autoUpdate && changes == 1);
    SendDlgItemMessageW(window, 203, CB_SETCURSEL, 2, 0);
    SendDlgItemMessageW(window, 204, CB_SETCURSEL, yarnKeys.find('P'), 0);
    click(205);
    CHECK(s.yarnShortcut == defaultYarnShortcut);
    CHECK(FindWindowExW(window, nullptr, L"STATIC", L"组合键不可用，请换一个组合。"));
    SendDlgItemMessageW(window, 204, CB_SETCURSEL, yarnKeys.find('K'), 0);
    click(205);
    CHECK(s.yarnShortcut.label() == L"Ctrl+Alt+K");
    click(206);
    CHECK(s.yarnShortcut == defaultYarnShortcut);
    click(207);
    CHECK(!IsWindowVisible(window));
    SendMessageW(gear, BM_CLICK, 0, 0);
    CHECK(IsWindowVisible(window) && IsWindowVisible(GetDlgItem(window, 201)) && !IsWindowVisible(GetDlgItem(window, 202)));
    SendDlgItemMessageW(window, 209, BM_CLICK, 0, 0);
    CHECK(!IsWindowVisible(GetDlgItem(window, 201)) && IsWindowVisible(GetDlgItem(window, 202)));
    CHECK(IsWindowVisible(GetDlgItem(window, 210)) && !IsWindowVisible(GetDlgItem(window, 203)));
    HWND github = FindWindowExW(window, nullptr, L"STATIC", L"https://github.com/hewinloose/cat-cursor");
    CHECK(github && IsWindowVisible(github));
    SendDlgItemMessageW(window, 210, BM_CLICK, 0, 0);
    CHECK(checks == 1 && !IsWindowEnabled(GetDlgItem(window, 210)));
    prefs.setUpdateMessage(L"当前已是最新版本");
    CHECK(IsWindowEnabled(GetDlgItem(window, 210)));
    SendDlgItemMessageW(window, 208, BM_CLICK, 0, 0);
    CHECK(!IsWindowVisible(GetDlgItem(window, 210)) && IsWindowVisible(GetDlgItem(window, 203)));
    checkCenter();
    SendMessageW(window, WM_CLOSE, 0, 0);
    CHECK(!IsWindowVisible(window));
}
int main() {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_BAR_CLASSES};
    if (!InitCommonControlsEx(&controls) || FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    const auto name = L"CatCursorTests-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    const auto dir = fs::temp_directory_path() / name;
    const auto root = L"Software\\" + name;
    HKEY key = nullptr;
    DWORD disposition = 0;
    if (!fs::create_directory(dir) || !SetEnvironmentVariableW(L"LOCALAPPDATA", dir.c_str()) ||
        RegCreateKeyExW(HKEY_CURRENT_USER, root.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &key, &disposition) != ERROR_SUCCESS ||
        disposition != REG_CREATED_NEW_KEY || RegOverridePredefKey(HKEY_CURRENT_USER, key) != ERROR_SUCCESS) return 1;
    int result = 0;
    try {
        checkUpdate(dir);
        checkSettings();
        checkPopup();
        std::puts("OK: update version and SHA-256, isolated settings and Run key, gear, popup DPI, switches and shortcut conflicts");
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "Preferences test failed: %s\n", ex.what());
        result = 1;
    }
    RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
    RegCloseKey(key);
    RegDeleteTreeW(HKEY_CURRENT_USER, root.c_str());
    fs::remove_all(dir);
    CoUninitialize();
    return result;
}
