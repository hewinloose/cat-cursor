#include "PreferencesPopup.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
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
constexpr int kWidth = 456, kHeight = 338;
constexpr int kGeneralTop = 18, kShortcutTop = 158;
constexpr DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
constexpr DWORD exStyle = WS_EX_TOOLWINDOW | WS_EX_DLGMODALFRAME;
enum : int {
    ID_STARTUP = 201,
    ID_UPDATE = 202,
    ID_MODS = 203,
    ID_KEY = 204,
    ID_APPLY = 205,
    ID_RESET = 206,
    ID_CLOSE = 207
};
}

struct PreferencesPopup::Impl {
    Settings& settings_;
    HWND owner_ = nullptr;
    HWND hwnd_ = nullptr;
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
    HFONT font_ = nullptr, heading_ = nullptr, small_ = nullptr;
    HBRUSH paper_ = CreateSolidBrush(kGdiPaper);
    UINT dpi_ = 96;
    bool bound_ = false, warning_ = false;
    std::function<void()> updateChanged_;
    std::function<bool(YarnShortcut)> bindYarn_;

    Impl(Settings& settings, HWND owner, std::function<void()> updateChanged,
         std::function<bool(YarnShortcut)> bindYarn)
        : settings_(settings), owner_(owner), updateChanged_(std::move(updateChanged)), bindYarn_(std::move(bindYarn)) {
        create();
    }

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

    HWND makeStatic(const wchar_t* text, DWORD style = SS_LEFT) {
        return CreateWindowExW(0, L"STATIC", text,
                               WS_CHILD | WS_VISIBLE | SS_NOPREFIX | style,
                               0, 0, 0, 0, hwnd_, nullptr, GetModuleHandleW(nullptr), nullptr);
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

        title_ = makeStatic(L"启动与更新", SS_LEFT | SS_CENTERIMAGE);
        startup_ = makeCheck(ID_STARTUP, L"开机自动启动");
        update_ = makeCheck(ID_UPDATE, L"自动更新");
        updateHint_ = makeStatic(L"启动时检查并下载新版本，确认后才会重启安装。", SS_CENTERIMAGE);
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
        close_ = makeButton(ID_CLOSE, L"关闭");
        status_ = makeStatic(L"", SS_LEFT | SS_CENTERIMAGE);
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
        auto makeFont = [&](int size, int weight) {
            return CreateFontW(-px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, 0, kFontFace);
        };
        HFONT body = makeFont(13, FW_NORMAL), heading = makeFont(14, FW_BOLD), small = makeFont(12, FW_NORMAL);
        auto place = [&](HWND control, int x, int y, int width, int height, HFONT font) {
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            MoveWindow(control, px(x), px(y), px(width), px(height), FALSE);
        };
        place(title_, 25, kGeneralTop, 380, 20, heading);
        place(startup_, 40, 56, 376, 24, body);
        place(update_, 40, 94, 376, 24, body);
        place(updateHint_, 60, 119, 356, 18, small);
        place(yarnTitle_, 25, kShortcutTop, 380, 20, heading);
        place(mods_, 40, 205, 138, 195, body);
        place(plus_, 180, 202, 20, 30, body);
        place(key_, 202, 205, 60, 220, body);
        place(apply_, 274, 202, 56, 30, body);
        place(reset_, 338, 202, 78, 30, body);
        place(status_, 40, 239, 376, 20, small);
        place(close_, 354, 288, 78, 30, body);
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
        for (int top : {kGeneralTop, kShortcutTop}) {
            const int bottom = top == kGeneralTop ? 146 : 270;
            RoundRect(dc, px(24), px(top + 28), px(kWidth - 24), px(bottom), px(22), px(22));
        }
        SetDCBrushColor(dc, kGdiLine);
        RECT divider{px(40), px(87), px(kWidth - 40), px(88)};
        FillRect(dc, &divider, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        SetDCBrushColor(dc, kGdiAmber);
        for (int top : {kGeneralTop, kShortcutTop}) {
            RECT accent{px(16), px(top + 3), px(19), px(top + 17)};
            FillRect(dc, &accent, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
        RestoreDC(dc, saved);
    }

    void drawButton(const DRAWITEMSTRUCT& item) const {
        HDC dc = item.hDC;
        const int saved = SaveDC(dc);
        RECT r = item.rcItem;
        FillRect(dc, &r, item.hwndItem == close_ ? paper_ : static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        const bool primary = item.hwndItem == apply_;
        const bool pressed = item.itemState & ODS_SELECTED;
        SelectObject(dc, GetStockObject(DC_BRUSH));
        SelectObject(dc, GetStockObject(DC_PEN));
        SetDCPenColor(dc, primary ? kGdiAmber : kGdiLine);
        SetDCBrushColor(dc, primary ? (pressed ? RGB(250, 214, 112) : kGdiAmber) : (pressed ? kGdiLine : kGdiWhite));
        RoundRect(dc, r.left, r.top, r.right, r.bottom, px(14), px(14));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, kGdiInk);
        SelectObject(dc, font_);
        wchar_t label[32]{};
        GetWindowTextW(item.hwndItem, label, 32);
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
            const bool heading = control == title_ || control == yarnTitle_;
            const bool secondary = control == updateHint_ || control == status_ || control == plus_;
            SetBkColor(dc, heading ? kGdiPaper : kGdiWhite);
            SetTextColor(dc, control == status_ && warning_ ? RGB(165, 68, 36) : (secondary ? kGdiText : kGdiInk));
            return reinterpret_cast<LRESULT>(heading ? paper_ : GetStockObject(WHITE_BRUSH));
        }
        case WM_DRAWITEM:
            if (wp == ID_APPLY || wp == ID_RESET || wp == ID_CLOSE) {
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

    void show() {
        RECT ownerRect{};
        if (!hwnd_ || !GetWindowRect(owner_, &ownerRect)) return;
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
                                   std::function<bool(YarnShortcut)> bindYarn)
    : impl_(std::make_unique<Impl>(settings, owner, std::move(updateChanged), std::move(bindYarn))) {}

PreferencesPopup::~PreferencesPopup() = default;
void PreferencesPopup::show() { impl_->show(); }
HWND PreferencesPopup::hwnd() const { return impl_->hwnd_; }
} // namespace cat
