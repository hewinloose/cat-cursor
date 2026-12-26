#include "PreferencesPopup.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <shellapi.h>
#include "Update.h"
#include "PanelTheme.h"
#include "YarnShortcut.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <iterator>

namespace cat {
namespace {
constexpr wchar_t kClassName[] = L"CatCursorPreferencesPopup";
using namespace panelTheme;
constexpr int kWidth = 480, kHeight = 436;
constexpr int kGeneralTop = 76, kShortcutTop = 172;
constexpr DWORD style = WS_POPUP | WS_CLIPCHILDREN;
constexpr DWORD exStyle = WS_EX_TOOLWINDOW;
enum : int {
    ID_STARTUP = 201, ID_UPDATE = 202, ID_MODS = 203, ID_KEY = 204,
    ID_APPLY = 205, ID_RESET = 206, ID_CLOSE = 207,
    ID_GENERAL = 208, ID_ABOUT = 209, ID_CHECK_UPDATE = 210, ID_GITHUB = 211
};
}

struct PreferencesPopup::Impl {
    HWND hwnd_ = nullptr;
    Settings& settings_;
    HWND owner_ = nullptr;
    HWND title_ = nullptr;
    HWND startup_ = nullptr;
    HWND update_ = nullptr;
    HWND updateHint_ = nullptr;
    HWND yarnTitle_ = nullptr;
    HWND mods_ = nullptr;
    HWND plus_ = nullptr;
    HWND key_ = nullptr;
    HWND apply_ = nullptr;
    HWND reset_ = nullptr;
    HWND close_ = nullptr;
    HWND status_ = nullptr;
    HWND generalTab_ = nullptr;
    HWND aboutTab_ = nullptr;
    HWND appName_ = nullptr;
    HWND appVersion_ = nullptr;
    HWND appLicense_ = nullptr;
    HWND appTagline_ = nullptr;
    HWND checkUpdate_ = nullptr;
    HWND githubLink_ = nullptr;
    HWND updateStatus_ = nullptr;
    HFONT font_ = nullptr, heading_ = nullptr, small_ = nullptr;
    HBRUSH paper_ = CreateSolidBrush(kGdiPaper);
    UINT dpi_ = 96;
    bool bound_ = false, warning_ = false, checkingUpdate_ = false, aboutPage_ = false;
    std::function<void()> updateChanged_;
    std::function<void()> checkUpdateCallback_;
    std::function<bool(YarnShortcut)> bindYarn_;
    std::function<void()> openGithub_;

    Impl(Settings& settings, HWND owner, std::function<void()> updateChanged,
         std::function<void()> checkUpdate, std::function<bool(YarnShortcut)> bindYarn,
         std::function<void()> openGithub)
        : settings_(settings), owner_(owner), updateChanged_(std::move(updateChanged)),
          checkUpdateCallback_(std::move(checkUpdate)), bindYarn_(std::move(bindYarn)),
          openGithub_(std::move(openGithub)) { create(); }

    ~Impl() {
        if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
        if (font_) DeleteObject(font_);
        if (heading_) DeleteObject(heading_);
        if (small_) DeleteObject(small_);
        if (paper_) DeleteObject(paper_);
    }

    static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        Impl* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = cs ? static_cast<Impl*>(cs->lpCreateParams) : nullptr;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            if (self) self->hwnd_ = hwnd;
        } else {
            self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (self) return self->onMessage(hwnd, msg, wp, lp);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    HWND makeStatic(const wchar_t* text, DWORD style = SS_LEFT, int id = 0) {
        return CreateWindowExW(0, L"STATIC", text,
                               WS_CHILD | WS_VISIBLE | SS_NOPREFIX | style,
                               0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    }

    HWND makeCheck(int id, const wchar_t* text) {
        return CreateWindowExW(0, L"BUTTON", text,
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                               0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                               GetModuleHandleW(nullptr), nullptr);
    }

    HWND makeButton(int id, const wchar_t* text) {
        return CreateWindowExW(0, L"BUTTON", text,
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                               0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                               GetModuleHandleW(nullptr), nullptr);
    }

    HWND makeCombo(int id) {
        return CreateWindowExW(0, L"COMBOBOX", L"",
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                               0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                               GetModuleHandleW(nullptr), nullptr);
    }

    void create() {
        HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSW wc{};
        wc.hInstance = instance;
        wc.lpfnWndProc = proc;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassW(&wc);
        hwnd_ = CreateWindowExW(exStyle, kClassName, L"Cat Cursor · 偏好设置", style,
                                0, 0, kWidth, kHeight, owner_, nullptr, instance, this);
        if (!hwnd_) return;

        title_ = makeStatic(L"启动与快捷键", SS_LEFT | SS_CENTERIMAGE);
        startup_ = makeCheck(ID_STARTUP, L"开机自动启动");
        yarnTitle_ = makeStatic(L"玩毛线球快捷键", SS_LEFT | SS_CENTERIMAGE);
        mods_ = makeCombo(ID_MODS);
        for (auto choice : yarnModifiers)
            SendMessageW(mods_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(choice.label));
        plus_ = makeStatic(L"+", SS_CENTER | SS_CENTERIMAGE);
        key_ = makeCombo(ID_KEY);
        for (char key : yarnKeys) {
            const wchar_t text[] = {wchar_t(key), 0};
            SendMessageW(key_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text));
        }
        apply_ = makeButton(ID_APPLY, L"应用");
        reset_ = makeButton(ID_RESET, L"恢复默认");
        status_ = makeStatic(L"", SS_LEFT | SS_CENTERIMAGE);
        generalTab_ = makeButton(ID_GENERAL, L"通用");
        aboutTab_ = makeButton(ID_ABOUT, L"关于");
        update_ = makeCheck(ID_UPDATE, L"自动检查并安装更新");
        updateHint_ = makeStatic(L"启动时在后台检查更新，安装前会向你确认。", SS_CENTERIMAGE);
        appName_ = makeStatic(L"Cat Cursor", SS_CENTER | SS_CENTERIMAGE);
        appVersion_ = makeStatic(L"", SS_CENTER | SS_CENTERIMAGE);
        appLicense_ = makeStatic(L"MIT License", SS_CENTER | SS_CENTERIMAGE);
        appTagline_ = makeStatic(L"轻巧的桌面猫咪伴侣", SS_CENTER | SS_CENTERIMAGE);
        githubLink_ = makeStatic(L"https://github.com/hewinloose/cat-cursor", SS_CENTER | SS_CENTERIMAGE | SS_NOTIFY, ID_GITHUB);
        checkUpdate_ = makeButton(ID_CHECK_UPDATE, L"检查更新");
        updateStatus_ = makeStatic(L"", SS_CENTER | SS_CENTERIMAGE);
        close_ = makeButton(ID_CLOSE, L"×");

        const std::string version = currentVersion();
        std::wstring wideVersion = L"v";
        wideVersion.append(version.begin(), version.end());
        SetWindowTextW(appVersion_, wideVersion.c_str());
        showPage(false);
    }

    void showPage(bool about) {
        aboutPage_ = about;
        for (HWND control : {title_, startup_, yarnTitle_, mods_, plus_, key_, apply_, reset_, status_})
            if (control) ShowWindow(control, about ? SW_HIDE : SW_SHOW);
        for (HWND control : {update_, updateHint_, appName_, appVersion_, appLicense_, appTagline_, githubLink_, checkUpdate_, updateStatus_})
            if (control) ShowWindow(control, about ? SW_SHOW : SW_HIDE);
        InvalidateRect(hwnd_, nullptr, TRUE);
    }

    int px(int n) const { return MulDiv(n, dpi_, 96); }

    void layout(UINT dpi, RECT anchor, bool opening) {
        dpi_ = dpi;
        RECT frame{0, 0, px(kWidth), px(kHeight)};
        AdjustWindowRectExForDpi(&frame, style, FALSE, exStyle, dpi);
        LONG w = frame.right - frame.left, h = frame.bottom - frame.top;
        LONG x = opening ? anchor.left + (anchor.right - anchor.left - w) / 2 : anchor.left;
        LONG y = opening ? anchor.top + (anchor.bottom - anchor.top - h) / 2 : anchor.top;
        MONITORINFO monitor{};
        monitor.cbSize = sizeof(monitor);
        if (GetMonitorInfoW(MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST), &monitor)) {
            const RECT& r = monitor.rcWork;
            x = std::clamp(x, r.left, std::max(r.left, r.right - w));
            y = std::clamp(y, r.top, std::max(r.top, r.bottom - h));
        }
        SetWindowPos(hwnd_, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        HRGN shape = CreateRoundRectRgn(0, 0, w + 1, h + 1, px(28), px(28));
        if (shape && !SetWindowRgn(hwnd_, shape, TRUE)) DeleteObject(shape);
        auto makeFont = [&](int size, int weight) {
            return CreateFontW(-px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, 0, kFontFace);
        };
        HFONT body = makeFont(13, FW_NORMAL), heading = makeFont(14, FW_BOLD), small = makeFont(12, FW_NORMAL);
        auto place = [&](HWND control, int cx, int cy, int width, int height, HFONT font) {
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            MoveWindow(control, px(cx), px(cy), px(width), px(height), FALSE);
        };
        place(generalTab_, 24, 16, 92, 34, body);
        place(aboutTab_, 122, 16, 92, 34, body);
        place(close_, 424, 16, 32, 32, body);
        place(title_, 38, kGeneralTop, 380, 20, heading);
        place(startup_, 44, 112, 380, 28, body);
        place(yarnTitle_, 38, kShortcutTop, 380, 20, heading);
        place(mods_, 44, 210, 138, 195, body);
        place(plus_, 184, 207, 20, 30, body);
        place(key_, 206, 210, 60, 220, body);
        place(apply_, 278, 207, 58, 30, body);
        place(reset_, 344, 207, 80, 30, body);
        place(status_, 44, 246, 380, 20, small);
        place(appName_, 44, 158, 392, 30, heading);
        place(appVersion_, 44, 192, 392, 24, body);
        place(appLicense_, 44, 220, 392, 20, small);
        place(appTagline_, 44, 245, 392, 22, body);
        place(githubLink_, 44, 267, 392, 18, small);
        place(update_, 48, 292, 384, 24, body);
        place(updateHint_, 62, 317, 370, 18, small);
        place(updateStatus_, 44, 340, 392, 20, small);
        place(checkUpdate_, 145, 365, 190, 34, body);
        if (font_) DeleteObject(font_);
        if (heading_) DeleteObject(heading_);
        if (small_) DeleteObject(small_);
        font_ = body;
        heading_ = heading;
        small_ = small;
        RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }

    void paint(HDC dc) const {
        RECT r{};
        GetClientRect(hwnd_, &r);
        FillRect(dc, &r, paper_);
        const int saved = SaveDC(dc);
        SelectObject(dc, GetStockObject(DC_BRUSH));
        SelectObject(dc, GetStockObject(DC_PEN));
        SetDCPenColor(dc, kGdiLine);
        SetDCBrushColor(dc, kGdiWhite);
        RoundRect(dc, px(24), px(60), px(kWidth - 24), px(kHeight - 16), px(22), px(22));
        SetDCBrushColor(dc, kGdiAmber);
        RECT accent{px(16), px(20), px(19), px(40)};
        FillRect(dc, &accent, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        if (aboutPage_) {
            HICON icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
            if (icon) DrawIconEx(dc, px((kWidth - 72) / 2), px(76), icon, px(72), px(72), 0, nullptr, DI_NORMAL);
        }
        RestoreDC(dc, saved);
    }

    void drawButton(const DRAWITEMSTRUCT& item) const {
        HDC dc = item.hDC;
        const int saved = SaveDC(dc);
        RECT r = item.rcItem;
        if (item.hwndItem == close_) {
            const bool hover = (item.itemState & (ODS_SELECTED | ODS_HOTLIGHT)) != 0;
            FillRect(dc, &r, paper_);
            SelectObject(dc, GetStockObject(DC_BRUSH));
            SelectObject(dc, GetStockObject(DC_PEN));
            SetDCPenColor(dc, hover ? kGdiAmber : kGdiLine);
            SetDCBrushColor(dc, hover ? kGdiWhite : kGdiPaper);
            RoundRect(dc, r.left, r.top, r.right, r.bottom, px(12), px(12));
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, kGdiInk);
            SelectObject(dc, font_);
            DrawTextW(dc, L"×", 1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            RestoreDC(dc, saved);
            return;
        }
        const bool primary = item.hwndItem == checkUpdate_ || item.hwndItem == apply_;
        const bool selected = item.itemState & ODS_SELECTED;
        const bool activeTab = (item.hwndItem == generalTab_ && !aboutPage_) || (item.hwndItem == aboutTab_ && aboutPage_);
        FillRect(dc, &r, (item.hwndItem == close_ || item.hwndItem == generalTab_ || item.hwndItem == aboutTab_)
                            ? paper_ : static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        SelectObject(dc, GetStockObject(DC_BRUSH));
        SelectObject(dc, GetStockObject(DC_PEN));
        SetDCPenColor(dc, (primary || activeTab) ? kGdiAmber : kGdiLine);
        SetDCBrushColor(dc, primary ? (selected ? RGB(250, 214, 112) : kGdiAmber)
                                    : (activeTab ? RGB(250, 240, 208) : (selected ? kGdiLine : kGdiWhite)));
        RoundRect(dc, r.left, r.top, r.right, r.bottom, px(14), px(14));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, kGdiInk);
        SelectObject(dc, font_);
        wchar_t label[40]{};
        GetWindowTextW(item.hwndItem, label, ARRAYSIZE(label));
        DrawTextW(dc, label, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if ((item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT)) {
            InflateRect(&r, -px(4), -px(4));
            DrawFocusRect(dc, &r);
        }
        RestoreDC(dc, saved);
    }

    void setCheck(HWND control, bool value) {
        SendMessageW(control, BM_SETCHECK, value ? BST_CHECKED : BST_UNCHECKED, 0);
    }

    void sync() {
        if (!hwnd_) return;
        settings_.launchAtStartup = settings_.launchAtStartupEnabled();
        setCheck(startup_, settings_.launchAtStartup);
        setCheck(update_, settings_.autoUpdate);
        for (size_t i = 0; i < std::size(yarnModifiers); ++i)
            if (yarnModifiers[i].flags == settings_.yarnShortcut.modifiers)
                SendMessageW(mods_, CB_SETCURSEL, static_cast<WPARAM>(i), 0);
        const auto key = yarnKeys.find(settings_.yarnShortcut.key);
        if (key != std::string_view::npos)
            SendMessageW(key_, CB_SETCURSEL, static_cast<WPARAM>(key), 0);
        showStatus();
    }

    void showStatus(bool conflict = false) {
        if (!status_) return;
        warning_ = conflict || !bound_;
        std::wstring text = conflict ? L"组合键不可用，请换一个组合。" : L"当前：";
        if (!conflict) text = bound_ ? text + settings_.yarnShortcut.label() : L"快捷键不可用，请换一个组合或用托盘菜单。";
        SetWindowTextW(status_, text.c_str());
    }


    void applyShortcut() {
        const auto mods = SendMessageW(mods_, CB_GETCURSEL, 0, 0);
        const auto key = SendMessageW(key_, CB_GETCURSEL, 0, 0);
        if (mods == CB_ERR || key == CB_ERR) return;
        if (!bindYarn_({yarnModifiers[mods].flags, yarnKeys[key]})) {
            showStatus(true);
            return;
        }
        bound_ = true;
        sync();
    }

    void onCommand(int id, int code) {
        if (id == ID_GITHUB && code == STN_CLICKED) {
            if (openGithub_) openGithub_();
            return;
        }
        if (id == ID_MODS || id == ID_KEY) {
            if (code == CBN_SELCHANGE) showStatus();
            return;
        }
        if (code != BN_CLICKED) return;
        switch (id) {
        case ID_STARTUP: {
            const bool enabled = IsDlgButtonChecked(hwnd_, ID_STARTUP) == BST_CHECKED;
            const bool saved = settings_.applyLaunchAtStartup(enabled);
            settings_.launchAtStartup = settings_.launchAtStartupEnabled();
            setCheck(startup_, settings_.launchAtStartup);
            if (!saved || settings_.launchAtStartup != enabled)
                MessageBoxW(hwnd_, L"无法更改开机自动启动，请检查当前用户权限。", L"Cat Cursor", MB_ICONWARNING);
            break;
        }
        case ID_UPDATE:
            settings_.autoUpdate = SendMessageW(update_, BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (updateChanged_) updateChanged_();
            break;
        case ID_GENERAL:
            showPage(false);
            break;
        case ID_ABOUT:
            showPage(true);
            break;
        case ID_CHECK_UPDATE:
            if (checkUpdateCallback_ && !checkingUpdate_) {
                setUpdateChecking(true);
                checkUpdateCallback_();
            }
            break;
        case ID_APPLY:
            applyShortcut();
            break;
        case ID_RESET:
            if (bindYarn_(defaultYarnShortcut)) { bound_ = true; sync(); }
            else showStatus(true);
            break;
        case IDCANCEL:
        case ID_CLOSE:
            hide();
            break;
        default:
            break;
        }
    }

    LRESULT onMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            paint(dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            HDC dc = reinterpret_cast<HDC>(wp);
            HWND control = reinterpret_cast<HWND>(lp);
            const bool heading = control == title_ || control == yarnTitle_ || control == appName_ ||
                                 control == appVersion_ || control == appLicense_ || control == appTagline_;
            const bool secondary = control == updateHint_ || control == updateStatus_ || control == status_ || control == plus_;
            SetBkColor(dc, heading ? kGdiPaper : kGdiWhite);
            SetTextColor(dc, control == status_ && warning_ ? RGB(165, 68, 36) : (secondary ? kGdiText : kGdiInk));
            return reinterpret_cast<LRESULT>(heading ? paper_ : GetStockObject(WHITE_BRUSH));
        }
        case WM_DRAWITEM:
            if (wp == ID_APPLY || wp == ID_RESET || wp == ID_CLOSE || wp == ID_GENERAL || wp == ID_ABOUT || wp == ID_CHECK_UPDATE) {
                drawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(lp));
                return TRUE;
            }
            break;
        case WM_DPICHANGED:
            if (lp && status_) layout(HIWORD(wp), *reinterpret_cast<RECT*>(lp), false);
            return 0;
        case WM_COMMAND:
            onCommand(LOWORD(wp), HIWORD(wp));
            return 0;
        case WM_CLOSE:
            hide();
            return 0;
        case WM_NCDESTROY:
            hwnd_ = nullptr;
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    void setUpdateChecking(bool checking) {
        checkingUpdate_ = checking;
        EnableWindow(checkUpdate_, !checking);
        SetWindowTextW(checkUpdate_, checking ? L"正在检查…" : L"检查更新");
        SetWindowTextW(updateStatus_, checking ? L"正在连接更新服务器并校验版本…" : L"");
    }

    void setUpdateMessage(const wchar_t* message) {
        checkingUpdate_ = false;
        EnableWindow(checkUpdate_, TRUE);
        SetWindowTextW(checkUpdate_, L"检查更新");
        SetWindowTextW(updateStatus_, message ? message : L"");
    }
    void show() {
        RECT ownerRect{};
        if (!hwnd_ || !GetWindowRect(owner_, &ownerRect)) return;
        showPage(false);
        bound_ = bindYarn_(settings_.yarnShortcut);
        sync();
        layout(GetDpiForWindow(owner_), ownerRect, true);
        EnableWindow(owner_, FALSE);
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
        SetFocus(startup_);
    }

    void hide() {
        EnableWindow(owner_, TRUE);
        ShowWindow(hwnd_, SW_HIDE);
        SetActiveWindow(owner_);
    }
};
PreferencesPopup::PreferencesPopup(Settings& settings, HWND owner, std::function<void()> updateChanged,
                                   std::function<void()> checkUpdate, std::function<bool(YarnShortcut)> bindYarn,
                                   std::function<void()> openGithub)
    : impl_(std::make_unique<Impl>(settings, owner, std::move(updateChanged), std::move(checkUpdate), std::move(bindYarn), std::move(openGithub))) {}

PreferencesPopup::~PreferencesPopup() = default;
void PreferencesPopup::show() { impl_->show(); }
void PreferencesPopup::setUpdateChecking(bool checking) { impl_->setUpdateChecking(checking); }
void PreferencesPopup::setUpdateMessage(const wchar_t* message) { impl_->setUpdateMessage(message); }
HWND PreferencesPopup::hwnd() const { return impl_->hwnd_; }
} // namespace cat
