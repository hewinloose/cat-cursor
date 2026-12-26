// Pure Win32 native settings + interactive preview window for Cat Cursor.
//
// Layout:
//   * Top-level window: native Common Controls (ComboBox / TrackBar / CheckBox /
//     Static) for every persisted setting, drawn in the CatTheme paper palette.
//   * Embedded stage child window: own ID2D1Factory + ID2D1HwndRenderTarget at
//     96 DPI in physical pixels, drawing the action inspector (Mechanism),
//     sprite sheet browser and yarn-ball playground with cat::drawCat.
//
// Closing the window only hides it (no PostQuitMessage); the owner destroys it
// through ~Panel().
#include "Panel.h"
#include "DesktopInput.h"

#include "../Core/CatAnimations.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include "YarnShortcut.h"

// Direct2D's render target has a DrawText method, but <windows.h> defines a
// DrawText macro. Clear it before d2d1.h (pulled in by CatRenderer.h) is parsed.
#ifdef DrawText
#undef DrawText
#endif

#include "../Graphics/CatRenderer.h"
#include <d2d1.h>
#include <dwrite.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cat {
namespace {

// ---------------------------------------------------------------------------
// Palette (CatTheme editorial tokens) and shared constants.

constexpr UINT32 kPaper = 0xF6F6F3;
constexpr UINT32 kGround = 0xEAE9E4;
constexpr UINT32 kDim = 0xDCDCD9;
constexpr UINT32 kLine = 0xD4D4D1;
constexpr UINT32 kInk = 0x1D1D21;
constexpr UINT32 kText = 0x5A5A56;
constexpr UINT32 kAmber = 0xE9B53A;
constexpr UINT32 kAmberHover = 0xF2C65E;
constexpr UINT32 kAmberDark = 0xBD851F;
constexpr UINT32 kAmberLight = 0xFAD670;
constexpr UINT32 kWhite = 0xFFFFFF;
constexpr UINT32 kCell = 0xFBFBF8;
constexpr UINT32 kSoft = 0xF1F0EC;
constexpr UINT32 kShadow = 0xDDDAD2;

constexpr COLORREF kGdiPaper = RGB(246, 246, 243);
constexpr COLORREF kGdiWhite = RGB(255, 255, 255);
constexpr COLORREF kGdiLine = RGB(226, 225, 220);
constexpr COLORREF kGdiAmber = RGB(233, 181, 58);
constexpr COLORREF kGdiInk = RGB(29, 29, 33);
constexpr COLORREF kGdiText = RGB(92, 92, 88);

constexpr wchar_t kPanelClass[] = L"CatCursorPanelWindow";
constexpr wchar_t kStageClass[] = L"CatCursorPanelStage";
constexpr wchar_t kFontFace[] = L"Microsoft YaHei UI";
constexpr UINT_PTR kTimerId = 1;
constexpr int kTimerMs = 16;
constexpr int kIdiApp = 1; // IDI_APP in the application resources
constexpr float kPi = 3.14159265358979323846f;

constexpr float kWindowW = 980.0f, kWindowH = 680.0f;
constexpr float kMinWindowW = 900.0f, kMinWindowH = 620.0f;

constexpr const wchar_t* kCoatItems[] = {L"黑猫", L"橘猫", L"礼服", L"雪白", L"虎斑",
                                         L"布偶猫", L"三花猫", L"金渐层猫", L"银渐层猫",
                                         L"暹罗猫", L"阿比猫", L"黑色虎斑猫"};
constexpr UINT32 kCoatSwatches[] = {0x191919, 0xE9852E, 0x383A45, 0xCBD4D9, 0x878D96,
                                    0x876354, 0xD77832, 0xD79940, 0x9FAEBF,
                                    0x594038, 0xBF602D, 0x454653};
static_assert(std::size(kCoatItems) == coatCount && std::size(kCoatSwatches) == coatCount);
constexpr const wchar_t* kFollowItems[] = {L"对准光标", L"在旁陪伴"};
constexpr const wchar_t* kDotItems[] = {L"关闭", L"黑白圆点", L"红色激光"};
constexpr const wchar_t* kTabLabels[] = {L"动作", L"精灵表", L"毛线球"};
constexpr const wchar_t* kSpeedLabels[] = {L"0.25×", L"0.5×", L"1×"};
constexpr double kSpeeds[] = {0.25, 0.5, 1.0};
// Compass order matches CatRenderer's platform dots: NW, N, NE, W, E, SW, S, SE.
constexpr double kCompassYaws[8] = {-3 * pi / 4, pi, 3 * pi / 4, -pi / 2, pi / 2, -pi / 4, 0, pi / 4};
constexpr float kArrowAngles[8] = {-3 * kPi / 4, -kPi / 2, -kPi / 4, kPi, 0, 3 * kPi / 4, kPi / 2, kPi / 4};
constexpr int kClipRows[3][7] = {{0, 1, 2, 3, 4, 5, 6}, {7, 8, 9, 10, 11, -1, -1}, {12, 13, 14, 15, 16, -1, -1}};
constexpr int kCompassSlots[9] = {0, 1, 2, 3, -1, 4, 5, 6, 7};

enum : int {
    ID_COAT = 101, ID_SIZE = 102, ID_FOLLOW = 103, ID_DOT = 104, ID_VOLUME = 105,
    ID_AUDIO = 106, ID_REACT = 107, ID_SHAKE = 108, ID_WHEEL = 109, ID_REST = 110,
    ID_YARN_MODS = 111, ID_YARN_KEY = 112, ID_YARN_APPLY = 113, ID_YARN_RESET = 114
};

enum : int {
    HitNone = 0, HitTabBase = 10, HitCoatToggle = 20, HitPreview = 21,
    HitClipBase = 100, HitCompassBase = 200, HitPrev = 220, HitPlay = 221, HitNext = 222,
    HitTimeline = 230, HitSpeedBase = 240, HitBones = 250, HitReset = 251, HitPlayDesktop = 252,
    HitSheetCardBase = 300, HitSheetBack = 320, HitSheetFrameBase = 330, HitSheetScrollbar = 400,
    HitPlaygroundArea = 410, HitVolumeBar = 411, HitYarn = 412
};

enum : int { DragNone = 0, DragPreview = 1, DragTimeline = 2, DragYarn = 3, DragVolume = 4, DragScrollbar = 5 };

const GUID kIIDD2D1Factory = {0x06152247, 0x6f50, 0x465a, {0x92, 0x45, 0x11, 0x8b, 0xfd, 0x3b, 0x60, 0x07}};
const GUID kIIDDWriteFactory = {0xb859ee5a, 0xd838, 0x4b5b, {0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48}};

struct R {
    float x = 0, y = 0, w = 0, h = 0;
    float r() const { return x + w; }
    float b() const { return y + h; }
    bool has(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
};

struct Hit { R rect; int id; };
struct SheetCell { R rect; int clip; int frame; };

constexpr int clampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

double wrapAngle(double a) { return std::atan2(std::sin(a), std::cos(a)); }

float textWidth(std::wstring_view s, float size) {
    float w = 0;
    for (wchar_t c : s) {
        if (c == L' ') w += size * 0.32f;
        else if (c >= 0x2E80) w += size * 1.0f;
        else if (c == 0x00D7) w += size * 0.72f;
        else w += size * 0.58f;
    }
    return w;
}

std::wstring percentText(int value) {
    wchar_t buf[16] = {};
    std::swprintf(buf, 16, L"%d%%", value);
    return buf;
}

D2D1_ROUNDED_RECT roundRect(const R& r, float rad) {
    return D2D1::RoundedRect(D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h), rad, rad);
}

} // namespace

// ---------------------------------------------------------------------------
// Implementation.

struct Panel::Impl {
    Settings& settings_;
    std::function<void()> changed_;
    std::function<void(CatClip)> play_;
    std::function<void(float)> sandboxVolume_;
    std::function<void(CatSoundCue)> previewSound_;
    std::function<bool(YarnShortcut)> bindYarn_;
    bool yarnBound_ = false;

    HWND hwnd_ = nullptr;
    HWND stage_ = nullptr;
    HINSTANCE inst_ = nullptr;
    UINT dpi_ = 96;
    float scale_ = 1.0f;
    bool ready_ = false;
    bool timerRunning_ = false;

    // GDI resources for the native side.
    HFONT titleFont_ = nullptr, subtitleFont_ = nullptr, sectionFont_ = nullptr;
    HFONT bodyFont_ = nullptr, valueFont_ = nullptr, smallFont_ = nullptr;
    HBRUSH paperBrush_ = nullptr, whiteBrush_ = nullptr, lineBrush_ = nullptr, accentBrush_ = nullptr;
    HCURSOR curArrow_ = nullptr, curHand_ = nullptr, curSizeWE_ = nullptr, curSizeAll_ = nullptr;

    // Native controls.
    HWND title_ = nullptr, subtitle_ = nullptr, section1_ = nullptr, section2_ = nullptr;
    HWND coatLabel_ = nullptr, sizeLabel_ = nullptr, followLabel_ = nullptr, dotLabel_ = nullptr, volumeLabel_ = nullptr;
    HWND valueSize_ = nullptr, valueVolume_ = nullptr, hint1_ = nullptr, hint2_ = nullptr;
    HWND coatCombo_ = nullptr, followCombo_ = nullptr, dotCombo_ = nullptr;
    HWND sizeSlider_ = nullptr, volumeSlider_ = nullptr;
    HWND audioCheck_ = nullptr, reactCheck_ = nullptr, shakeCheck_ = nullptr, wheelCheck_ = nullptr, restCheck_ = nullptr;
    HWND yarnTitle_ = nullptr, yarnMods_ = nullptr, yarnKey_ = nullptr, yarnPlus_ = nullptr;
    HWND yarnApply_ = nullptr, yarnReset_ = nullptr, yarnStatus_ = nullptr;

    // Direct2D / DirectWrite resources.
    ID2D1Factory* d2d_ = nullptr;
    ID2D1StrokeStyle* roundStroke_ = nullptr;
    ID2D1HwndRenderTarget* rt_ = nullptr;
    IDWriteFactory* dwrite_ = nullptr;
    IDWriteTextFormat* fBody_ = nullptr;
    IDWriteTextFormat* fBodyBold_ = nullptr;
    IDWriteTextFormat* fSmall_ = nullptr;
    IDWriteTextFormat* fSmallSemi_ = nullptr;
    IDWriteTextFormat* fPill_ = nullptr;
    IDWriteTextFormat* fPillBold_ = nullptr;
    IDWriteTextFormat* fTab_ = nullptr;
    IDWriteTextFormat* fTabBold_ = nullptr;
    IDWriteTextFormat* fHeading_ = nullptr;
    IDWriteTextFormat* fMono_ = nullptr;
    IDWriteTextFormat* fMonoBold_ = nullptr;

    ID2D1SolidColorBrush* bInk_ = nullptr;
    ID2D1SolidColorBrush* bText_ = nullptr;
    ID2D1SolidColorBrush* bPaper_ = nullptr;
    ID2D1SolidColorBrush* bDim_ = nullptr;
    ID2D1SolidColorBrush* bLine_ = nullptr;
    ID2D1SolidColorBrush* bAmber_ = nullptr;
    ID2D1SolidColorBrush* bAmberHover_ = nullptr;
    ID2D1SolidColorBrush* bAmberDark_ = nullptr;
    ID2D1SolidColorBrush* bAmberLight_ = nullptr;
    ID2D1SolidColorBrush* bWhite_ = nullptr;
    ID2D1SolidColorBrush* bCell_ = nullptr;
    ID2D1SolidColorBrush* bSoft_ = nullptr;
    ID2D1SolidColorBrush* bShadow_ = nullptr;
    ID2D1SolidColorBrush* bSwatch_ = nullptr;

    // Stage geometry (logical units, multiplied by scale_ when drawn / hit-tested).
    float stageW_ = 600, stageH_ = 560;
    R tabs_[3], coatToggle_, preview_, compass_[8], compassSlots_[9];
    R btnPrev_, btnPlay_, btnNext_, timelineHit_, frameInfo_, speeds_[3], bonesPill_, resetPill_, desktopPill_, hintRect_;
    R clipPills_[17];
    R sheetCard_, sheetView_, sheetBack_, sheetHeader_, scrollTrack_;
    R playCard_, playHint_, volumeTrack_, volumeHit_;
    float transportX_ = 0, transportW_ = 0, timelineX1_ = 0, timelineX2_ = 0, timelineY_ = 0, clipTop_ = 0, deckTop_ = 0;
    float sheetMaxScroll_ = 0, sheetContentH_ = 0, scrollY_ = 0;
    float playLeft_ = 0, playRight_ = 0, playTop_ = 0, playBottom_ = 0;
    std::vector<Hit> hits_;
    std::vector<SheetCell> sheetCells_;
    int hover_ = HitNone;

    // Stage state.
    int mode_ = 0; // 0 Mechanism, 1 Sprite sheet, 2 Playground
    int selectedClip_ = 0;
    bool playing_ = true;
    double frameFloat_ = 0;
    double clock_ = 0;
    int speedIndex_ = 2;
    bool showBones_ = false;
    double yaw_ = -pi / 4;
    int compassDir_ = 5; // SW, matching the default perch yaw
    int sheetClip_ = -1; // -1: all animations
    int dragKind_ = DragNone;
    float dragLastX_ = 0, dragLastY_ = 0;
    bool trackingMouse_ = false;

    bool yarnInit_ = false;
    bool yarnDragging_ = false;
    bool sandboxDirty_ = false;
    float yarnX_ = 0, yarnY_ = 0, yarnVX_ = 0, yarnVY_ = 0;
    SandboxVolumeInput sandboxSlider_;

    LARGE_INTEGER qpcFreq_{};
    LARGE_INTEGER qpcLast_{};
    bool qpcValid_ = false;

    Impl(Settings& settings, std::function<void()> changed, std::function<void(CatClip)> play,
         std::function<void(float)> sandboxVolume, std::function<void(CatSoundCue)> previewSound,
         std::function<bool(YarnShortcut)> bindYarn)
        : settings_(settings), changed_(std::move(changed)), play_(std::move(play)),
          sandboxVolume_(std::move(sandboxVolume)), previewSound_(std::move(previewSound)),
          bindYarn_(std::move(bindYarn)) {
        QueryPerformanceFrequency(&qpcFreq_);
        initialize();
    }

    ~Impl() {
        stopTimer();
        cancelDrag();
        discardTarget();
        releaseFormats();
        if (roundStroke_) { roundStroke_->Release(); roundStroke_ = nullptr; }
        if (dwrite_) { dwrite_->Release(); dwrite_ = nullptr; }
        if (d2d_) { d2d_->Release(); d2d_ = nullptr; }
        if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
        hwnd_ = nullptr;
        stage_ = nullptr;
        destroyFonts();
        if (paperBrush_) DeleteObject(paperBrush_);
        if (whiteBrush_) DeleteObject(whiteBrush_);
        if (lineBrush_) DeleteObject(lineBrush_);
        if (accentBrush_) DeleteObject(accentBrush_);
    }

    // ------------------------------------------------------------------ Win32 setup

    static LRESULT CALLBACK panelWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        Impl* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = cs ? static_cast<Impl*>(cs->lpCreateParams) : nullptr;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            if (self) self->hwnd_ = hwnd;
        } else {
            self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (self) return self->onPanelMsg(hwnd, msg, wp, lp);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    static LRESULT CALLBACK stageWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        Impl* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            self = cs ? static_cast<Impl*>(cs->lpCreateParams) : nullptr;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            if (self) self->stage_ = hwnd;
        } else {
            self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (self) return self->onStageMsg(hwnd, msg, wp, lp);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    UINT systemDpi() const {
        UINT d = GetDpiForSystem();
        return d ? d : 96;
    }

    void registerClasses() {
        inst_ = GetModuleHandleW(nullptr);
        HICON icon = LoadIconW(inst_, MAKEINTRESOURCEW(kIdiApp));
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = panelWndProc;
        wc.hInstance = inst_;
        wc.hIcon = icon;
        wc.hIconSm = icon;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = kPanelClass;
        RegisterClassExW(&wc);
        WNDCLASSEXW sc{};
        sc.cbSize = sizeof(sc);
        sc.style = CS_HREDRAW | CS_VREDRAW;
        sc.lpfnWndProc = stageWndProc;
        sc.hInstance = inst_;
        sc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        sc.hbrBackground = nullptr;
        sc.lpszClassName = kStageClass;
        RegisterClassExW(&sc);
    }

    void initialize() {
        curArrow_ = LoadCursorW(nullptr, IDC_ARROW);
        curHand_ = LoadCursorW(nullptr, IDC_HAND);
        curSizeWE_ = LoadCursorW(nullptr, IDC_SIZEWE);
        curSizeAll_ = LoadCursorW(nullptr, IDC_SIZEALL);
        paperBrush_ = CreateSolidBrush(kGdiPaper);
        whiteBrush_ = CreateSolidBrush(kGdiWhite);
        lineBrush_ = CreateSolidBrush(kGdiLine);
        accentBrush_ = CreateSolidBrush(kGdiAmber);

        registerClasses();

        dpi_ = systemDpi();
        scale_ = dpi_ / 96.0f;

        const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_THICKFRAME | WS_MAXIMIZEBOX | WS_CLIPCHILDREN;
        RECT work{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        POINT cursor{};
        if (GetCursorPos(&cursor)) {
            HMONITOR mon = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (mon && GetMonitorInfoW(mon, &mi)) work = mi.rcWork;
        }
        RECT wr{0, 0, static_cast<LONG>(std::lround(kWindowW * scale_)), static_cast<LONG>(std::lround(kWindowH * scale_))};
        AdjustWindowRectExForDpi(&wr, style, FALSE, 0, dpi_);
        int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
        int wx = work.left + ((work.right - work.left) - ww) / 2;
        int wy = work.top + ((work.bottom - work.top) - wh) / 2;
        hwnd_ = CreateWindowExW(0, kPanelClass, L"Cat Cursor · 设置与动作", style, wx, wy, ww, wh, nullptr, nullptr, inst_, this);
        if (!hwnd_) return;

        UINT actual = GetDpiForWindow(hwnd_);
        if (actual && actual != dpi_) {
            dpi_ = actual;
            scale_ = dpi_ / 96.0f;
            RECT nr{0, 0, static_cast<LONG>(std::lround(kWindowW * scale_)), static_cast<LONG>(std::lround(kWindowH * scale_))};
            AdjustWindowRectExForDpi(&nr, style, FALSE, 0, dpi_);
            int nww = nr.right - nr.left, nwh = nr.bottom - nr.top;
            int nx = work.left + ((work.right - work.left) - nww) / 2;
            int ny = work.top + ((work.bottom - work.top) - nwh) / 2;
            SetWindowPos(hwnd_, nullptr, nx, ny, nww, nwh, SWP_NOZORDER | SWP_NOACTIVATE);
        }

        initGraphics();
        createFonts();
        createControls();
        ready_ = true;
        layoutMain();
        syncControls();
    }

    void initGraphics() {
        if (SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, kIIDD2D1Factory, nullptr, reinterpret_cast<void**>(&d2d_))) && d2d_) {
            D2D1_STROKE_STYLE_PROPERTIES props = D2D1::StrokeStyleProperties();
            props.startCap = D2D1_CAP_STYLE_ROUND;
            props.endCap = D2D1_CAP_STYLE_ROUND;
            props.lineJoin = D2D1_LINE_JOIN_ROUND;
            d2d_->CreateStrokeStyle(&props, nullptr, 0, &roundStroke_);
        }
        if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, kIIDDWriteFactory, reinterpret_cast<IUnknown**>(&dwrite_))) && dwrite_) {
            const wchar_t* families[] = {L"Microsoft YaHei UI", L"Microsoft YaHei", L"Segoe UI", L"Arial"};
            for (const wchar_t* family : families) {
                if (createFormats(family)) break;
                releaseFormats();
            }
        }
    }

    IDWriteTextFormat* makeFormat(const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight) {
        if (!dwrite_) return nullptr;
        IDWriteTextFormat* f = nullptr;
        if (FAILED(dwrite_->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN", &f)) || !f)
            return nullptr;
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        return f;
    }

    bool createFormats(const wchar_t* family) {
        fBody_ = makeFormat(family, 13.0f, DWRITE_FONT_WEIGHT_NORMAL);
        fBodyBold_ = makeFormat(family, 13.0f, DWRITE_FONT_WEIGHT_BOLD);
        fSmall_ = makeFormat(family, 11.5f, DWRITE_FONT_WEIGHT_NORMAL);
        fSmallSemi_ = makeFormat(family, 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        fPill_ = makeFormat(family, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        fPillBold_ = makeFormat(family, 12.5f, DWRITE_FONT_WEIGHT_BOLD);
        fTab_ = makeFormat(family, 13.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        fTabBold_ = makeFormat(family, 13.5f, DWRITE_FONT_WEIGHT_BOLD);
        fHeading_ = makeFormat(family, 16.0f, DWRITE_FONT_WEIGHT_BOLD);
        fMono_ = makeFormat(L"Consolas", 10.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        fMonoBold_ = makeFormat(L"Consolas", 11.5f, DWRITE_FONT_WEIGHT_BOLD);
        if (!fMono_) fMono_ = makeFormat(family, 10.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        if (!fMonoBold_) fMonoBold_ = makeFormat(family, 11.5f, DWRITE_FONT_WEIGHT_BOLD);
        return fBody_ && fBodyBold_ && fSmall_ && fSmallSemi_ && fPill_ && fPillBold_ && fTab_ && fTabBold_ && fHeading_ && fMono_ && fMonoBold_;
    }

    void releaseFormats() {
        IDWriteTextFormat** formats[] = {&fBody_, &fBodyBold_, &fSmall_, &fSmallSemi_, &fPill_, &fPillBold_, &fTab_, &fTabBold_, &fHeading_, &fMono_, &fMonoBold_};
        for (IDWriteTextFormat** f : formats) {
            if (*f) { (*f)->Release(); *f = nullptr; }
        }
    }

    void createFonts() {
        destroyFonts();
        auto make = [&](float logicalPx, bool bold) -> HFONT {
            int height = -std::max(1, static_cast<int>(std::lround(logicalPx * scale_)));
            return CreateFontW(height, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_DONTCARE, kFontFace);
        };
        titleFont_ = make(25.0f, true);
        subtitleFont_ = make(12.5f, false);
        sectionFont_ = make(14.0f, true);
        bodyFont_ = make(13.0f, false);
        valueFont_ = make(13.0f, true);
        smallFont_ = make(11.5f, false);
        if (ready_) applyFonts();
    }

    void destroyFonts() {
        HFONT* fonts[] = {&titleFont_, &subtitleFont_, &sectionFont_, &bodyFont_, &valueFont_, &smallFont_};
        for (HFONT* f : fonts) {
            if (*f) { DeleteObject(*f); *f = nullptr; }
        }
    }

    void applyFonts() {
        auto set = [&](HWND h, HFONT f) {
            if (h && f) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
        };
        set(title_, titleFont_);
        set(subtitle_, subtitleFont_);
        set(section1_, sectionFont_);
        set(section2_, sectionFont_);
        set(coatLabel_, bodyFont_);
        set(sizeLabel_, bodyFont_);
        set(followLabel_, bodyFont_);
        set(dotLabel_, bodyFont_);
        set(volumeLabel_, bodyFont_);
        set(valueSize_, valueFont_);
        set(valueVolume_, valueFont_);
        set(coatCombo_, bodyFont_);
        set(followCombo_, bodyFont_);
        set(dotCombo_, bodyFont_);
        set(audioCheck_, bodyFont_);
        set(reactCheck_, bodyFont_);
        set(shakeCheck_, bodyFont_);
        set(wheelCheck_, bodyFont_);
        set(restCheck_, bodyFont_);
        set(yarnTitle_, sectionFont_);
        for (auto h : {yarnMods_, yarnPlus_, yarnKey_, yarnApply_, yarnReset_}) set(h, bodyFont_);
        set(yarnStatus_, smallFont_);
        set(hint1_, smallFont_);
        set(hint2_, smallFont_);
    }

    void createControls() {
        auto makeStatic = [&](const wchar_t* text, DWORD extra) -> HWND {
            return CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_NOPREFIX | extra,
                                   0, 0, 0, 0, hwnd_, nullptr, inst_, nullptr);
        };
        title_ = makeStatic(L"Cat Cursor", SS_LEFT | SS_CENTERIMAGE);
        subtitle_ = makeStatic(L"桌面伴侣  ·  设置与动作预览", SS_LEFT | SS_CENTERIMAGE);
        section1_ = makeStatic(L"外观与跟随", SS_LEFT | SS_CENTERIMAGE);
        section2_ = makeStatic(L"声音与互动", SS_LEFT | SS_CENTERIMAGE);
        coatLabel_ = makeStatic(L"毛色", SS_LEFT | SS_CENTERIMAGE);
        sizeLabel_ = makeStatic(L"大小", SS_LEFT | SS_CENTERIMAGE);
        followLabel_ = makeStatic(L"跟随方式", SS_LEFT | SS_CENTERIMAGE);
        dotLabel_ = makeStatic(L"目标点", SS_LEFT | SS_CENTERIMAGE);
        volumeLabel_ = makeStatic(L"音量", SS_LEFT | SS_CENTERIMAGE);
        valueSize_ = makeStatic(L"100%", SS_RIGHT | SS_CENTERIMAGE);
        valueVolume_ = makeStatic(L"65%", SS_RIGHT | SS_CENTERIMAGE);
        hint1_ = makeStatic(L"快捷键需点击应用，其他修改自动保存。", SS_LEFT | SS_CENTERIMAGE);
        hint2_ = makeStatic(L"关闭窗口后，桌面猫咪继续陪伴。", SS_LEFT | SS_CENTERIMAGE);

        auto makeCombo = [&](int id, const wchar_t* const* items, int count) -> HWND {
            HWND c = CreateWindowExW(0, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                                     0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), inst_, nullptr);
            for (int i = 0; i < count; ++i) SendMessageW(c, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(items[i]));
            return c;
        };
        coatCombo_ = makeCombo(ID_COAT, kCoatItems, coatCount);
        followCombo_ = makeCombo(ID_FOLLOW, kFollowItems, 2);
        dotCombo_ = makeCombo(ID_DOT, kDotItems, 3);

        auto makeSlider = [&](int id, int lo, int hi) -> HWND {
            HWND s = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS,
                                     0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), inst_, nullptr);
            SendMessageW(s, TBM_SETRANGEMIN, FALSE, lo);
            SendMessageW(s, TBM_SETRANGEMAX, TRUE, hi);
            SendMessageW(s, TBM_SETPOS, TRUE, lo);
            return s;
        };
        sizeSlider_ = makeSlider(ID_SIZE, 60, 160);
        volumeSlider_ = makeSlider(ID_VOLUME, 0, 100);

        auto makeCheck = [&](int id, const wchar_t* caption) -> HWND {
            return CreateWindowExW(0, L"BUTTON", caption, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                   0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), inst_, nullptr);
        };
        audioCheck_ = makeCheck(ID_AUDIO, L"猫咪音效");
        reactCheck_ = makeCheck(ID_REACT, L"音量联动");
        shakeCheck_ = makeCheck(ID_SHAKE, L"晃动逗猫");
        wheelCheck_ = makeCheck(ID_WHEEL, L"滚轮翻滚");
        restCheck_ = makeCheck(ID_REST, L"闲置入睡");

        yarnTitle_ = makeStatic(L"玩毛线球快捷键", SS_LEFT | SS_CENTERIMAGE);
        yarnMods_ = makeCombo(ID_YARN_MODS, nullptr, 0);
        for (auto choice : yarnModifiers)
            SendMessageW(yarnMods_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(choice.label));
        yarnPlus_ = makeStatic(L"+", SS_CENTER | SS_CENTERIMAGE);
        yarnKey_ = makeCombo(ID_YARN_KEY, nullptr, 0);
        for (char key : yarnKeys) {
            const wchar_t text[] = {wchar_t(key), 0};
            SendMessageW(yarnKey_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text));
        }
        auto makeButton = [&](int id, const wchar_t* text) {
            return CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                   0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), inst_, nullptr);
        };
        yarnApply_ = makeButton(ID_YARN_APPLY, L"应用");
        yarnReset_ = makeButton(ID_YARN_RESET, L"恢复默认");
        yarnStatus_ = makeStatic(L"", SS_LEFT | SS_CENTERIMAGE);

        stage_ = CreateWindowExW(0, kStageClass, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                 0, 0, 10, 10, hwnd_, nullptr, inst_, this);
        applyFonts();
    }

    // ------------------------------------------------------------------ main window

    void layoutMain() {
        if (!hwnd_ || !ready_) return;
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        const float cw = rc.right / scale_, ch = rc.bottom / scale_;
        if (cw < 100 || ch < 100) return;
        auto place = [&](HWND h, float x, float y, float w, float hgt) {
            if (!h) return;
            MoveWindow(h, static_cast<int>(std::lround(x * scale_)), static_cast<int>(std::lround(y * scale_)),
                       std::max(1, static_cast<int>(std::lround(w * scale_))),
                       std::max(1, static_cast<int>(std::lround(hgt * scale_))), TRUE);
        };
        place(title_, 24, 13, 320, 36);
        place(subtitle_, 25, 50, 340, 20);
        place(section1_, 25, 93, 260, 20);
        const float rowCoat = 120, rowSize = 158, rowFollow = 196, rowDot = 234;
        place(coatLabel_, 25, rowCoat + 5, 80, 20);
        place(coatCombo_, 108, rowCoat + 2, 212, 350);
        place(sizeLabel_, 25, rowSize + 5, 80, 20);
        place(sizeSlider_, 108, rowSize - 1, 154, 30);
        place(valueSize_, 266, rowSize + 5, 54, 20);
        place(followLabel_, 25, rowFollow + 5, 80, 20);
        place(followCombo_, 108, rowFollow + 2, 212, 200);
        place(dotLabel_, 25, rowDot + 5, 80, 20);
        place(dotCombo_, 108, rowDot + 2, 212, 200);
        place(section2_, 25, 281, 260, 20);
        const float rowVol = 312;
        place(volumeLabel_, 25, rowVol + 5, 80, 20);
        place(volumeSlider_, 108, rowVol - 1, 154, 30);
        place(valueVolume_, 266, rowVol + 5, 54, 20);
        place(audioCheck_, 24, 350, 140, 24);
        place(reactCheck_, 168, 350, 152, 24);
        place(shakeCheck_, 24, 380, 140, 24);
        place(wheelCheck_, 168, 380, 152, 24);
        place(restCheck_, 24, 410, 140, 24);
        place(yarnTitle_, 25, 452, 190, 24);
        place(yarnReset_, 232, 450, 88, 26);
        place(yarnMods_, 25, 486, 135, 210);
        place(yarnPlus_, 160, 486, 22, 24);
        place(yarnKey_, 182, 486, 58, 260);
        place(yarnApply_, 248, 484, 72, 27);
        place(yarnStatus_, 25, 516, 300, 22);
        place(hint1_, 25, ch - 48, 300, 18);
        place(hint2_, 25, ch - 28, 300, 18);

        float sx = 340, sy = 92;
        float sw = std::max(140.0f, cw - sx - 24), sh = std::max(140.0f, ch - sy - 24);
        place(stage_, sx, sy, sw, sh);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void paintMain(HDC dc) {
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        FillRect(dc, &rc, paperBrush_);
        const int top = static_cast<int>(std::lround(80 * scale_));
        const int lh = std::max(1, static_cast<int>(std::lround(scale_)));
        RECT line{static_cast<LONG>(std::lround(24 * scale_)), top, rc.right - static_cast<LONG>(std::lround(24 * scale_)), top + lh};
        FillRect(dc, &line, lineBrush_);
        auto accent = [&](float y) {
            RECT bar{static_cast<LONG>(std::lround(16 * scale_)), static_cast<LONG>(std::lround(y * scale_)),
                     static_cast<LONG>(std::lround(19 * scale_)), static_cast<LONG>(std::lround((y + 14) * scale_))};
            FillRect(dc, &bar, accentBrush_);
        };
        accent(97);
        accent(285);
        accent(457);
    }

    void showYarnStatus(bool conflict = false) {
        std::wstring text;
        if (!yarnBound_) text = L"快捷键不可用，请换一个组合或用托盘菜单。";
        else text = (conflict ? L"新组合不可用，仍使用 " : L"当前：") + settings_.yarnShortcut.label();
        SetWindowTextW(yarnStatus_, text.c_str());
    }

    void applyYarnShortcut(YarnShortcut shortcut) {
        if (!bindYarn_(shortcut)) {
            showYarnStatus(true);
            return;
        }
        yarnBound_ = true;
        syncYarnShortcut();
    }

    void syncYarnShortcut() {
        const auto shortcut = settings_.yarnShortcut;
        for (size_t i = 0; i < std::size(yarnModifiers); ++i) {
            if (yarnModifiers[i].flags == shortcut.modifiers) SendMessageW(yarnMods_, CB_SETCURSEL, i, 0);
        }
        SendMessageW(yarnKey_, CB_SETCURSEL, yarnKeys.find(shortcut.key), 0);
        showYarnStatus();
    }

    void syncControls() {
        if (!coatCombo_) return;
        SendMessageW(coatCombo_, CB_SETCURSEL, settings_.coat, 0);
        SendMessageW(followCombo_, CB_SETCURSEL, settings_.companion ? 1 : 0, 0);
        SendMessageW(dotCombo_, CB_SETCURSEL, static_cast<WPARAM>(clampInt(settings_.dot, 0, 2)), 0);
        SendMessageW(sizeSlider_, TBM_SETPOS, TRUE, static_cast<LPARAM>(clampInt(settings_.size, 60, 160)));
        SendMessageW(volumeSlider_, TBM_SETPOS, TRUE, static_cast<LPARAM>(clampInt(settings_.volume, 0, 100)));
        auto setCheck = [&](HWND h, bool v) { SendMessageW(h, BM_SETCHECK, v ? BST_CHECKED : BST_UNCHECKED, 0); };
        setCheck(audioCheck_, settings_.audio);
        setCheck(reactCheck_, settings_.reactToVolume);
        setCheck(shakeCheck_, settings_.shake);
        setCheck(wheelCheck_, settings_.wheel);
        setCheck(restCheck_, settings_.rest);
        yarnBound_ = bindYarn_(settings_.yarnShortcut);
        syncYarnShortcut();
        std::wstring sv = percentText(clampInt(settings_.size, 60, 160));
        std::wstring vv = percentText(clampInt(settings_.volume, 0, 100));
        SetWindowTextW(valueSize_, sv.c_str());
        SetWindowTextW(valueVolume_, vv.c_str());
        if (stage_) InvalidateRect(stage_, nullptr, FALSE);
    }

    void onCommand(int id, int code) {
        auto applyCheck = [&](HWND h, bool& field) {
            bool v = SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (field != v) {
                field = v;
                if (changed_) changed_();
            }
        };
        switch (id) {
        case ID_YARN_MODS:
        case ID_YARN_KEY:
            if (code == CBN_SELCHANGE) showYarnStatus();
            break;
        case ID_YARN_APPLY: {
            if (code != BN_CLICKED) break;
            const auto mods = SendMessageW(yarnMods_, CB_GETCURSEL, 0, 0);
            const auto key = SendMessageW(yarnKey_, CB_GETCURSEL, 0, 0);
            if (mods != CB_ERR && key != CB_ERR) applyYarnShortcut({yarnModifiers[mods].flags, yarnKeys[key]});
            break;
        }
        case ID_YARN_RESET:
            if (code == BN_CLICKED) applyYarnShortcut(defaultYarnShortcut);
            break;
        case ID_COAT: {
            if (code != CBN_SELCHANGE) break;
            int sel = static_cast<int>(SendMessageW(coatCombo_, CB_GETCURSEL, 0, 0));
            if (sel >= 0 && sel < coatCount && settings_.coat != sel) {
                settings_.coat = sel;
                if (stage_) InvalidateRect(stage_, nullptr, FALSE);
                if (changed_) changed_();
            }
            break;
        }
        case ID_FOLLOW: {
            if (code != CBN_SELCHANGE) break;
            int sel = static_cast<int>(SendMessageW(followCombo_, CB_GETCURSEL, 0, 0));
            if (sel >= 0 && sel < 2) {
                bool v = sel == 1;
                if (settings_.companion != v) {
                    settings_.companion = v;
                    if (changed_) changed_();
                }
            }
            break;
        }
        case ID_DOT: {
            if (code != CBN_SELCHANGE) break;
            int sel = static_cast<int>(SendMessageW(dotCombo_, CB_GETCURSEL, 0, 0));
            if (sel >= 0 && sel < 3 && settings_.dot != sel) {
                settings_.dot = sel;
                if (changed_) changed_();
            }
            break;
        }
        case ID_AUDIO: if (code == BN_CLICKED) applyCheck(audioCheck_, settings_.audio); break;
        case ID_REACT: if (code == BN_CLICKED) applyCheck(reactCheck_, settings_.reactToVolume); break;
        case ID_SHAKE: if (code == BN_CLICKED) applyCheck(shakeCheck_, settings_.shake); break;
        case ID_WHEEL: if (code == BN_CLICKED) applyCheck(wheelCheck_, settings_.wheel); break;
        case ID_REST: if (code == BN_CLICKED) applyCheck(restCheck_, settings_.rest); break;
        default: break;
        }
    }

    void onHScroll(HWND ctl) {
        if (ctl == sizeSlider_) {
            int pos = clampInt(static_cast<int>(SendMessageW(sizeSlider_, TBM_GETPOS, 0, 0)), 60, 160);
            if (settings_.size != pos) {
                settings_.size = pos;
                std::wstring s = percentText(pos);
                SetWindowTextW(valueSize_, s.c_str());
                if (changed_) changed_();
            }
        } else if (ctl == volumeSlider_) {
            int pos = clampInt(static_cast<int>(SendMessageW(volumeSlider_, TBM_GETPOS, 0, 0)), 0, 100);
            if (settings_.volume != pos) {
                settings_.volume = pos;
                std::wstring s = percentText(pos);
                SetWindowTextW(valueVolume_, s.c_str());
                if (changed_) changed_();
                if (mode_ == 2 && stage_) InvalidateRect(stage_, nullptr, FALSE);
            }
        }
    }

    void onDpiChanged(WPARAM wp, LPARAM lp) {
        UINT nd = HIWORD(wp);
        if (nd) {
            dpi_ = nd;
            scale_ = dpi_ / 96.0f;
        }
        if (lp) {
            const RECT* r = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        createFonts();
        if (ready_) {
            layoutMain();
            if (stage_) {
                layoutStage();
                InvalidateRect(stage_, nullptr, FALSE);
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }

    void showPanel() {
        if (!hwnd_ || !IsWindow(hwnd_)) return;
        syncControls();
        if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
        ShowWindow(hwnd_, SW_SHOWNORMAL);
        SetForegroundWindow(hwnd_);
        startTimer();
        if (stage_) InvalidateRect(stage_, nullptr, FALSE);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void hidePanel() {
        stopTimer();
        cancelDrag();
        if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
    }

    void startTimer() {
        if (!hwnd_ || timerRunning_) return;
        qpcValid_ = false;
        SetTimer(hwnd_, kTimerId, kTimerMs, nullptr);
        timerRunning_ = true;
    }

    void stopTimer() {
        if (hwnd_ && timerRunning_) KillTimer(hwnd_, kTimerId);
        timerRunning_ = false;
        qpcValid_ = false;
    }

    LRESULT onPanelMsg(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            if (dc) paintMain(dc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED && ready_) layoutMain();
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
            if (mmi) {
                RECT r{0, 0, static_cast<LONG>(std::lround(kMinWindowW * scale_)), static_cast<LONG>(std::lround(kMinWindowH * scale_))};
                DWORD style = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
                DWORD ex = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
                AdjustWindowRectExForDpi(&r, style, FALSE, ex, dpi_);
                mmi->ptMinTrackSize.x = r.right - r.left;
                mmi->ptMinTrackSize.y = r.bottom - r.top;
            }
            return 0;
        }
        case WM_DPICHANGED:
            onDpiChanged(wp, lp);
            return 0;
        case WM_COMMAND:
            onCommand(LOWORD(wp), HIWORD(wp));
            return 0;
        case WM_HSCROLL:
            onHScroll(reinterpret_cast<HWND>(lp));
            return 0;
        case WM_TIMER:
            if (wp == kTimerId) runTick();
            return 0;
        case WM_SHOWWINDOW:
            if (wp) {
                if (ready_) {
                    syncControls();
                    startTimer();
                }
            } else {
                stopTimer();
            }
            return 0;
        case WM_CLOSE:
            hidePanel();
            return 0;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            HDC dc = reinterpret_cast<HDC>(wp);
            HWND ctl = reinterpret_cast<HWND>(lp);
            bool secondary = ctl == subtitle_ || ctl == hint1_ || ctl == hint2_;
            SetBkColor(dc, kGdiPaper);
            SetTextColor(dc, secondary ? kGdiText : kGdiInk);
            SetBkMode(dc, OPAQUE);
            return reinterpret_cast<LRESULT>(paperBrush_);
        }
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(wp);
            SetBkColor(dc, kGdiWhite);
            SetTextColor(dc, kGdiInk);
            return reinterpret_cast<LRESULT>(whiteBrush_);
        }
        case WM_DESTROY:
            return 0; // never post a quit message; the owner controls the app lifetime
        case WM_NCDESTROY:
            hwnd_ = nullptr;
            return DefWindowProcW(hwnd, msg, wp, lp);
        default:
            break;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    void runTick() {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        double dt = 0;
        if (qpcValid_ && qpcFreq_.QuadPart > 0)
            dt = static_cast<double>(now.QuadPart - qpcLast_.QuadPart) / static_cast<double>(qpcFreq_.QuadPart);
        qpcLast_ = now;
        qpcValid_ = true;
        if (dt <= 0) return;
        if (dt > 0.08) dt = 0.08;

        // Painting on every drag packet can starve the desktop cat's WM_TIMER.
        // Sample every event, but redraw the playground at most once per tick.
        bool dirty = std::exchange(sandboxDirty_, false);
        if (mode_ == 0 && playing_) {
            CatClip clip = static_cast<CatClip>(selectedClip_);
            const int frames = frameCount(clip);
            const double fps = frames / std::max(0.1, duration(clip));
            const double speed = kSpeeds[clampInt(speedIndex_, 0, 2)];
            frameFloat_ += fps * speed * dt;
            if (frames > 0 && frameFloat_ >= frames) frameFloat_ = std::fmod(frameFloat_, static_cast<double>(frames));
            clock_ += dt * speed;
            dirty = true;
        }
        if (mode_ == 2 && !yarnDragging_ && yarnInit_ && (yarnVX_ || yarnVY_)) {
            // PlaygroundSandboxView advances one 1/60 s step per timer callback.
            float x = yarnX_ + yarnVX_ / 60.0f;
            float y = yarnY_ + yarnVY_ / 60.0f;
            const float rest = 0.72f;
            if (x < playLeft_) { x = playLeft_; yarnVX_ = std::fabs(yarnVX_) * rest; }
            if (x > playRight_) { x = playRight_; yarnVX_ = -std::fabs(yarnVX_) * rest; }
            if (y < playTop_) { y = playTop_; yarnVY_ = std::fabs(yarnVY_) * rest; }
            if (y > playBottom_) { y = playBottom_; yarnVY_ = -std::fabs(yarnVY_) * rest; }
            yarnX_ = x;
            yarnY_ = y;
            yarnVX_ *= 0.94f;
            yarnVY_ *= 0.94f;
            if (std::hypot(yarnVX_, yarnVY_) < 2.0f) {
                yarnVX_ = 0;
                yarnVY_ = 0;
            }
            dirty = true;
        }
        if (dirty && stage_) InvalidateRect(stage_, nullptr, FALSE);
    }

    // ------------------------------------------------------------------ D2D resources

    ID2D1SolidColorBrush* makeBrush(UINT32 rgb, float alpha = 1.0f) {
        if (!rt_) return nullptr;
        ID2D1SolidColorBrush* b = nullptr;
        if (FAILED(rt_->CreateSolidColorBrush(D2D1::ColorF(rgb, alpha), &b))) return nullptr;
        return b;
    }

    void releaseBrushes() {
        ID2D1SolidColorBrush** brushes[] = {&bInk_, &bText_, &bPaper_, &bDim_, &bLine_, &bAmber_, &bAmberHover_,
                                            &bAmberDark_, &bAmberLight_, &bWhite_, &bCell_, &bSoft_, &bShadow_, &bSwatch_};
        for (ID2D1SolidColorBrush** b : brushes) {
            if (*b) { (*b)->Release(); *b = nullptr; }
        }
    }

    void createBrushes() {
        releaseBrushes();
        bInk_ = makeBrush(kInk);
        bText_ = makeBrush(kText);
        bPaper_ = makeBrush(kPaper);
        bDim_ = makeBrush(kDim);
        bLine_ = makeBrush(kLine);
        bAmber_ = makeBrush(kAmber);
        bAmberHover_ = makeBrush(kAmberHover);
        bAmberDark_ = makeBrush(kAmberDark);
        bAmberLight_ = makeBrush(kAmberLight);
        bWhite_ = makeBrush(kWhite);
        bCell_ = makeBrush(kCell);
        bSoft_ = makeBrush(kSoft);
        bShadow_ = makeBrush(kShadow);
        bSwatch_ = makeBrush(kCoatSwatches[0]);
    }

    void discardTarget() {
        releaseBrushes();
        if (rt_) { rt_->Release(); rt_ = nullptr; }
    }

    bool ensureTarget() {
        if (rt_) return true;
        if (!d2d_ || !stage_ || !IsWindow(stage_)) return false;
        RECT rc{};
        GetClientRect(stage_, &rc);
        UINT w = static_cast<UINT>(std::max(1L, rc.right));
        UINT h = static_cast<UINT>(std::max(1L, rc.bottom));
        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96.0f, 96.0f);
        D2D1_HWND_RENDER_TARGET_PROPERTIES hprops = D2D1::HwndRenderTargetProperties(stage_, D2D1::SizeU(w, h), D2D1_PRESENT_OPTIONS_NONE);
        HRESULT hr = d2d_->CreateHwndRenderTarget(props, hprops, &rt_);
        if (FAILED(hr) || !rt_) {
            rt_ = nullptr;
            return false;
        }
        createBrushes();
        return true;
    }

    void paintStage() {
        if (!stage_) return;
        PAINTSTRUCT ps{};
        BeginPaint(stage_, &ps);
        if (!ensureTarget()) {
            EndPaint(stage_, &ps);
            return;
        }
        RECT rc{};
        GetClientRect(stage_, &rc);
        const int pw = std::max(1, static_cast<int>(rc.right));
        const int ph = std::max(1, static_cast<int>(rc.bottom));
        D2D1_SIZE_U ps32 = rt_->GetPixelSize();
        if (static_cast<int>(ps32.width) != pw || static_cast<int>(ps32.height) != ph) rt_->Resize(D2D1::SizeU(pw, ph));
        stageW_ = static_cast<float>(pw) / scale_;
        stageH_ = static_cast<float>(ph) / scale_;
        layoutStage();

        rt_->BeginDraw();
        rt_->SetTransform(D2D1::Matrix3x2F::Scale(scale_, scale_));
        rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        drawStage();
        HRESULT hr = rt_->EndDraw();
        if (hr == static_cast<HRESULT>(D2DERR_RECREATE_TARGET)) {
            discardTarget();
            if (stage_) InvalidateRect(stage_, nullptr, FALSE);
        }
        EndPaint(stage_, &ps);
    }

    // ------------------------------------------------------------------ D2D primitives

    void fillRound(const R& r, float rad, ID2D1Brush* b) {
        if (b) rt_->FillRoundedRectangle(roundRect(r, rad), b);
    }
    void strokeRound(const R& r, float rad, ID2D1Brush* b, float width) {
        if (b) rt_->DrawRoundedRectangle(roundRect(r, rad), b, width);
    }
    void fillCircle(float cx, float cy, float rad, ID2D1Brush* b) {
        if (b) rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), b);
    }
    void strokeCircle(float cx, float cy, float rad, ID2D1Brush* b, float width) {
        if (b) rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), b, width);
    }
    void drawText(std::wstring_view s, IDWriteTextFormat* fmt, const R& r, ID2D1Brush* b,
                  DWRITE_TEXT_ALIGNMENT ha = DWRITE_TEXT_ALIGNMENT_LEADING) {
        if (!fmt || !b || s.empty()) return;
        fmt->SetTextAlignment(ha);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        rt_->DrawText(s.data(), static_cast<UINT32>(s.size()), fmt,
                      D2D1::RectF(r.x, r.y, r.x + r.w, r.y + r.h), b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    void pushClip(const R& r) {
        rt_->SetTransform(D2D1::Matrix3x2F::Identity());
        rt_->PushAxisAlignedClip(D2D1::RectF(r.x * scale_, r.y * scale_, r.r() * scale_, r.b() * scale_), D2D1_ANTIALIAS_MODE_ALIASED);
        rt_->SetTransform(D2D1::Matrix3x2F::Scale(scale_, scale_));
    }
    void popClip() {
        rt_->SetTransform(D2D1::Matrix3x2F::Identity());
        rt_->PopAxisAlignedClip();
        rt_->SetTransform(D2D1::Matrix3x2F::Scale(scale_, scale_));
    }

    void fillPoly(const D2D1_POINT_2F* pts, size_t n, ID2D1Brush* b) {
        if (n < 3 || !b || !d2d_) return;
        ID2D1PathGeometry* path = nullptr;
        if (FAILED(d2d_->CreatePathGeometry(&path)) || !path) return;
        ID2D1GeometrySink* sink = nullptr;
        if (SUCCEEDED(path->Open(&sink)) && sink) {
            sink->BeginFigure(pts[0], D2D1_FIGURE_BEGIN_FILLED);
            if (n > 1) sink->AddLines(pts + 1, static_cast<UINT32>(n - 1));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            sink->Release();
            rt_->FillGeometry(path, b);
        }
        path->Release();
    }

    void strokeArc(float cx, float cy, float rad, float a0, float a1, ID2D1Brush* b, float width) {
        if (!b || !d2d_) return;
        ID2D1PathGeometry* path = nullptr;
        if (FAILED(d2d_->CreatePathGeometry(&path)) || !path) return;
        ID2D1GeometrySink* sink = nullptr;
        if (SUCCEEDED(path->Open(&sink)) && sink) {
            D2D1_POINT_2F p0 = D2D1::Point2F(cx + rad * std::cos(a0), cy + rad * std::sin(a0));
            D2D1_POINT_2F p1 = D2D1::Point2F(cx + rad * std::cos(a1), cy + rad * std::sin(a1));
            sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_FILLED);
            sink->AddArc(D2D1::ArcSegment(p1, D2D1::SizeF(rad, rad), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            sink->Release();
            rt_->DrawGeometry(path, b, width, roundStroke_);
        }
        path->Release();
    }

    void strokeRotatedEllipse(float cx, float cy, float rx, float ry, float deg, ID2D1Brush* b, float width) {
        if (!b || !d2d_) return;
        ID2D1PathGeometry* path = nullptr;
        if (FAILED(d2d_->CreatePathGeometry(&path)) || !path) return;
        ID2D1GeometrySink* sink = nullptr;
        if (SUCCEEDED(path->Open(&sink)) && sink) {
            const float rot = deg * kPi / 180.0f;
            const float cr = std::cos(rot), sr = std::sin(rot);
            constexpr int N = 40;
            auto point = [&](int i) {
                float t = static_cast<float>(i) / N * 2 * kPi;
                float x = rx * std::cos(t), y = ry * std::sin(t);
                return D2D1::Point2F(cx + x * cr - y * sr, cy + x * sr + y * cr);
            };
            sink->BeginFigure(point(0), D2D1_FIGURE_BEGIN_FILLED);
            for (int i = 1; i < N; ++i) sink->AddLine(point(i));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            sink->Release();
            rt_->DrawGeometry(path, b, width, nullptr);
        }
        path->Release();
    }

    void drawCatIn(const R& logicalRect, float ppuLogical, const CatPose& pose, double yaw, const RenderOptions& options) {
        // Renderer expects target-pixel rect / ppu: reset the logical DPI transform first.
        rt_->SetTransform(D2D1::Matrix3x2F::Identity());
        D2D1_RECT_F rect = D2D1::RectF(logicalRect.x * scale_, logicalRect.y * scale_, logicalRect.r() * scale_, logicalRect.b() * scale_);
        try {
            drawCat(rt_, rect, pose, yaw, static_cast<double>(ppuLogical) * scale_, options);
        } catch (...) {
            // Never let a renderer resource failure take down the UI thread.
        }
        rt_->SetTransform(D2D1::Matrix3x2F::Scale(scale_, scale_));
        rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    }

    // ------------------------------------------------------------------ stage layout / hits

    void addHit(const R& r, int id) {
        if (r.w > 0 && r.h > 0) hits_.push_back(Hit{r, id});
    }

    void layoutStage() {
        hits_.clear();
        sheetCells_.clear();
        sheetMaxScroll_ = 0;
        sheetContentH_ = 0;
        if (stageW_ < 80 || stageH_ < 80) return;
        const float W = stageW_, H = stageH_;

        for (int i = 0; i < 3; ++i) {
            tabs_[i] = R{16 + 3 + i * 80.0f, 16, 78, 30};
            addHit(tabs_[i], HitTabBase + i);
        }
        coatToggle_ = R{W - 16 - 110, 15, 110, 32};
        addHit(coatToggle_, HitCoatToggle);

        if (mode_ == 0) {
            const float deckH = 138.0f;
            deckTop_ = H - 14 - deckH;
            const float pillH = 28, pillGap = 6, rowGap = 8;
            clipTop_ = deckTop_ - 12 - (3 * pillH + 2 * rowGap);
            preview_ = R{16, 58, W - 32, std::max(60.0f, clipTop_ - 12 - 58)};
            const float padX = 16, cell = 34, gap = 5, padSize = 3 * cell + 2 * gap;
            const float padY = deckTop_ + (deckH - padSize) * 0.5f;
            for (int s = 0; s < 9; ++s) {
                int col = s % 3, row = s / 3;
                compassSlots_[s] = R{padX + col * (cell + gap), padY + row * (cell + gap), cell, cell};
                int idx = kCompassSlots[s];
                if (idx >= 0) {
                    compass_[idx] = compassSlots_[s];
                    addHit(compass_[idx], HitCompassBase + idx);
                }
            }
            const float tx = padX + padSize + 16;
            const float tw = std::max(140.0f, W - 16 - tx);
            transportX_ = tx;
            transportW_ = tw;
            const float ty = deckTop_;
            btnPrev_ = R{tx, ty, 34, 34};
            btnPlay_ = R{tx + 42, ty, 34, 34};
            btnNext_ = R{tx + 84, ty, 34, 34};
            addHit(btnPrev_, HitPrev);
            addHit(btnPlay_, HitPlay);
            addHit(btnNext_, HitNext);
            frameInfo_ = R{tx + 126, ty, std::max(40.0f, tw - 126), 34};
            timelineHit_ = R{tx, ty + 36, tw, 30};
            timelineX1_ = tx + 8;
            timelineX2_ = tx + tw - 8;
            timelineY_ = ty + 36 + 15;
            addHit(timelineHit_, HitTimeline);
            const float sy = ty + 72;
            for (int i = 0; i < 3; ++i) {
                speeds_[i] = R{tx + i * 60.0f, sy, 54, 28};
                addHit(speeds_[i], HitSpeedBase + i);
            }
            bonesPill_ = R{W - 16 - 84, sy, 84, 28};
            addHit(bonesPill_, HitBones);
            const float dy = ty + 108;
            desktopPill_ = R{W - 16 - 98, dy, 98, 30};
            addHit(desktopPill_, HitPlayDesktop);
            resetPill_ = R{desktopPill_.x - 8 - 56, dy, 56, 30};
            addHit(resetPill_, HitReset);
            hintRect_ = R{tx, dy, std::max(10.0f, resetPill_.x - 8 - tx), 30};

            for (int row = 0; row < 3; ++row) {
                const int count = row == 0 ? 7 : 5;
                float widths[7] = {};
                float total = 0;
                for (int j = 0; j < count; ++j) {
                    int clip = kClipRows[row][j];
                    widths[j] = std::round(textWidth(clipNames[clip], 12.5f) + 24.0f);
                    total += widths[j] + (j ? pillGap : 0.0f);
                }
                float x = 16 + ((W - 32) - total) * 0.5f;
                if (x < 16) x = 16;
                const float y = clipTop_ + row * (pillH + rowGap);
                for (int j = 0; j < count; ++j) {
                    int clip = kClipRows[row][j];
                    clipPills_[clip] = R{x, y, widths[j], pillH};
                    addHit(clipPills_[clip], HitClipBase + clip);
                    x += widths[j] + pillGap;
                }
            }
            addHit(preview_, HitPreview);
        } else if (mode_ == 1) {
            sheetCard_ = R{16, 58, W - 32, H - 14 - 58};
            const float pad = 14;
            const float vx = sheetCard_.x + pad, vy = sheetCard_.y + pad, vw = sheetCard_.w - 2 * pad;
            if (sheetClip_ < 0) {
                sheetHeader_ = R{};
                sheetBack_ = R{};
                sheetView_ = R{vx, vy, vw, std::max(40.0f, sheetCard_.y + sheetCard_.h - pad - vy)};
                const float gridW = std::max(80.0f, vw - 14);
                const float gap = 12, cardH = 96;
                const float colW = (gridW - gap) * 0.5f;
                const int rows = 9;
                sheetContentH_ = rows * cardH + (rows - 1) * gap;
                sheetMaxScroll_ = std::max(0.0f, sheetContentH_ - sheetView_.h);
                scrollY_ = std::clamp(scrollY_, 0.0f, sheetMaxScroll_);
                for (int clip = 0; clip < 17; ++clip) {
                    int row = clip / 2, col = clip % 2;
                    R r{sheetView_.x + col * (colW + gap), sheetView_.y + row * (cardH + gap) - scrollY_, colW, cardH};
                    float top = std::max(r.y, sheetView_.y), bot = std::min(r.b(), sheetView_.b());
                    if (bot > top + 1) {
                        sheetCells_.push_back(SheetCell{r, clip, -1});
                        addHit(R{r.x, top, r.w, bot - top}, HitSheetCardBase + clip);
                    }
                }
                scrollTrack_ = R{sheetView_.r() - 7, sheetView_.y, 7, sheetView_.h};
                if (sheetMaxScroll_ > 0) addHit(R{sheetView_.r() - 14, sheetView_.y, 14, sheetView_.h}, HitSheetScrollbar);
            } else {
                sheetHeader_ = R{vx, vy, vw, 36};
                sheetBack_ = R{vx + vw - 84, vy + 3, 84, 28};
                addHit(sheetBack_, HitSheetBack);
                const float gy = vy + 36 + 8;
                sheetView_ = R{vx, gy, vw, std::max(40.0f, sheetCard_.y + sheetCard_.h - pad - gy)};
                const float gridW = std::max(80.0f, vw - 14);
                const float gap = 10, cellH = 104;
                const int cols = 4;
                const float colW = (gridW - gap * (cols - 1)) / cols;
                const CatClip clip = static_cast<CatClip>(sheetClip_);
                const int count = frameCount(clip);
                const int rows = (count + cols - 1) / cols;
                sheetContentH_ = rows * cellH + std::max(0, rows - 1) * gap;
                sheetMaxScroll_ = std::max(0.0f, sheetContentH_ - sheetView_.h);
                scrollY_ = std::clamp(scrollY_, 0.0f, sheetMaxScroll_);
                for (int frame = 0; frame < count; ++frame) {
                    int row = frame / cols, col = frame % cols;
                    R r{sheetView_.x + col * (colW + gap), sheetView_.y + row * (cellH + gap) - scrollY_, colW, cellH};
                    float top = std::max(r.y, sheetView_.y), bot = std::min(r.b(), sheetView_.b());
                    if (bot > top + 1) {
                        sheetCells_.push_back(SheetCell{r, sheetClip_, frame});
                        addHit(R{r.x, top, r.w, bot - top}, HitSheetFrameBase + frame);
                    }
                }
                scrollTrack_ = R{sheetView_.r() - 7, sheetView_.y, 7, sheetView_.h};
                if (sheetMaxScroll_ > 0) addHit(R{sheetView_.r() - 14, sheetView_.y, 14, sheetView_.h}, HitSheetScrollbar);
            }
        } else {
            playCard_ = R{16, 58, W - 32, H - 14 - 58};
            playHint_ = R{playCard_.x + 16, playCard_.y + 16, playCard_.w - 32, 22};
            volumeTrack_ = R{playCard_.x + 26, playCard_.y + 62, 34, 184};
            volumeHit_ = R{playCard_.x + 16, playCard_.y + 52, 58, 214};
            playLeft_ = playCard_.x + 64;
            playRight_ = playCard_.x + std::max(80.0f, playCard_.w - 70);
            playTop_ = playCard_.y + 64;
            playBottom_ = playCard_.y + std::max(80.0f, playCard_.h - 70);
            if (!yarnInit_) {
                yarnX_ = playCard_.x + 420;
                yarnY_ = playCard_.y + 260;
                yarnVX_ = yarnVY_ = 0;
                yarnInit_ = true;
            }
            yarnX_ = std::clamp(yarnX_, playLeft_, playRight_);
            yarnY_ = std::clamp(yarnY_, playTop_, playBottom_);
            addHit(playCard_, HitPlaygroundArea);
            addHit(volumeHit_, HitVolumeBar);
        }
    }

    int hitTest(float lx, float ly) const {
        if (mode_ == 2 && yarnInit_) {
            float dx = lx - yarnX_, dy = ly - yarnY_;
            if (dx * dx + dy * dy <= 30.0f * 30.0f) return HitYarn;
        }
        for (auto it = hits_.rbegin(); it != hits_.rend(); ++it) {
            if (it->rect.has(lx, ly)) return it->id;
        }
        return HitNone;
    }

    static bool hoverable(int id) {
        if (id >= HitTabBase && id < HitTabBase + 3) return true;
        if (id == HitCoatToggle) return true;
        if (id >= HitClipBase && id < HitClipBase + 17) return true;
        if (id >= HitCompassBase && id < HitCompassBase + 8) return true;
        if (id == HitPrev || id == HitPlay || id == HitNext || id == HitBones || id == HitReset || id == HitPlayDesktop) return true;
        if (id >= HitSpeedBase && id < HitSpeedBase + 3) return true;
        if (id == HitSheetBack || id == HitYarn) return true;
        return false;
    }

    // ------------------------------------------------------------------ stage drawing

    void drawPill(const R& r, std::wstring_view label, bool amber, bool hover,
                  IDWriteTextFormat* normal, IDWriteTextFormat* bold) {
        const float rad = r.h * 0.5f;
        if (amber) {
            fillRound(r, rad, hover ? bAmberHover_ : bAmber_);
            drawText(label, bold, r, bInk_, DWRITE_TEXT_ALIGNMENT_CENTER);
        } else {
            fillRound(r, rad, hover ? bWhite_ : bPaper_);
            strokeRound(r, rad, hover ? bAmber_ : bLine_, 1.0f);
            drawText(label, hover ? bold : normal, r, bInk_, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }

    void drawTransport(const R& r, int icon, bool hover) {
        const float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f, rad = r.w * 0.5f;
        fillCircle(cx, cy, rad, hover ? bWhite_ : bPaper_);
        strokeCircle(cx, cy, rad, hover ? bAmber_ : bLine_, 1.0f);
        if (icon == 1) {
            if (playing_) {
                rt_->FillRectangle(D2D1::RectF(cx - 5.0f, cy - 5.5f, cx - 1.8f, cy + 5.5f), bInk_);
                rt_->FillRectangle(D2D1::RectF(cx + 1.8f, cy - 5.5f, cx + 5.0f, cy + 5.5f), bInk_);
            } else {
                D2D1_POINT_2F pts[3] = {{cx - 3.5f, cy - 6.0f}, {cx + 6.0f, cy}, {cx - 3.5f, cy + 6.0f}};
                fillPoly(pts, 3, bInk_);
            }
        } else if (icon == 0) {
            rt_->FillRectangle(D2D1::RectF(cx - 5.5f, cy - 5.5f, cx - 3.0f, cy + 5.5f), bInk_);
            D2D1_POINT_2F pts[3] = {{cx + 5.5f, cy - 5.8f}, {cx - 3.0f, cy}, {cx + 5.5f, cy + 5.8f}};
            fillPoly(pts, 3, bInk_);
        } else {
            rt_->FillRectangle(D2D1::RectF(cx + 3.0f, cy - 5.5f, cx + 5.5f, cy + 5.5f), bInk_);
            D2D1_POINT_2F pts[3] = {{cx - 5.5f, cy - 5.8f}, {cx + 3.0f, cy}, {cx - 5.5f, cy + 5.8f}};
            fillPoly(pts, 3, bInk_);
        }
    }

    void drawHeader() {
        R container{16, 13, 244, 36};
        fillRound(container, 18, bDim_);
        for (int i = 0; i < 3; ++i) {
            const R& r = tabs_[i];
            const bool active = mode_ == i;
            const bool hover = hover_ == HitTabBase + i;
            if (active) fillRound(r, 15, bPaper_);
            else if (hover) fillRound(r, 15, bSoft_);
            drawText(kTabLabels[i], active ? fTabBold_ : fTab_, r, active ? bInk_ : bText_, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        const bool hover = hover_ == HitCoatToggle;
        fillRound(coatToggle_, 16, hover ? bWhite_ : bPaper_);
        strokeRound(coatToggle_, 16, hover ? bAmber_ : bLine_, 1.0f);
        const int current = settings_.coat;
        bSwatch_->SetColor(D2D1::ColorF(kCoatSwatches[current]));
        fillCircle(coatToggle_.x + 18, coatToggle_.y + 16, 4.5f, bSwatch_);
        std::wstring_view label = kCoatItems[current];
        drawText(label, fPillBold_, R{coatToggle_.x + 27, coatToggle_.y, coatToggle_.w - 34, coatToggle_.h}, bInk_, DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    void drawCard(const R& r) {
        fillRound(R{r.x, r.y + 2, r.w, r.h}, 18, bShadow_);
        fillRound(r, 18, bPaper_);
        strokeRound(r, 18, bLine_, 1.0f);
    }

    void drawMechanism() {
        drawCard(preview_);
        CatClip clip = static_cast<CatClip>(selectedClip_);
        const int frames = frameCount(clip);
        const int frame = ((static_cast<int>(std::floor(frameFloat_)) % frames) + frames) % frames;
        const double progress = loops(clip) ? (frames > 0 ? static_cast<double>(frame) / frames : 0.0)
                                            : (frames > 1 ? static_cast<double>(frame) / (frames - 1) : 0.0);
        CatPose pose = CatAnimations::evaluate(clip, progress, yaw_, clock_);
        RenderOptions opts{};
        opts.coat = static_cast<CatCoat>(settings_.coat);
        opts.showBones = showBones_;
        opts.showShadow = true;
        opts.showPlatform = true;
        opts.platformActiveDirection = (compassDir_ >= 0 && compassDir_ < 8) ? compassDir_ : -1;
        opts.stickerOutlineScale = 1.0;
        const float ppu = std::min(preview_.w, preview_.h) * 0.42f;
        drawCatIn(preview_, ppu, pose, yaw_, opts);
        for (int i = 0; i < 17; ++i) {
            drawPill(clipPills_[i], clipNames[i], selectedClip_ == i,
                     hover_ == HitClipBase + i, fPill_, fPillBold_);
        }

        // Compass pad.
        for (int s = 0; s < 9; ++s) {
            const R& c = compassSlots_[s];
            const int idx = kCompassSlots[s];
            const float cx = c.x + c.w * 0.5f, cy = c.y + c.h * 0.5f;
            if (idx < 0) {
                fillCircle(cx, cy, 3.5f, bText_);
                continue;
            }
            const bool active = compassDir_ == idx;
            const bool hover = hover_ == HitCompassBase + idx;
            fillCircle(cx, cy, 17.0f, active ? bAmber_ : (hover ? bWhite_ : bPaper_));
            strokeCircle(cx, cy, 17.0f, active ? bAmber_ : (hover ? bAmber_ : bLine_), 1.0f);
            const float a = kArrowAngles[idx];
            const float dx = std::cos(a), dy = std::sin(a);
            const float ex = cx + dx * 7.0f, ey = cy + dy * 7.0f;
            rt_->DrawLine(D2D1::Point2F(cx - dx * 4.0f, cy - dy * 4.0f), D2D1::Point2F(ex, ey), bInk_, 1.8f);
            for (float sgn : {-1.0f, 1.0f}) {
                float ha = a + kPi - sgn * 0.7f;
                rt_->DrawLine(D2D1::Point2F(ex, ey), D2D1::Point2F(ex + std::cos(ha) * 4.5f, ey + std::sin(ha) * 4.5f), bInk_, 1.8f);
            }
        }

        // Transport.
        drawTransport(btnPrev_, 0, hover_ == HitPrev);
        drawTransport(btnPlay_, 1, hover_ == HitPlay);
        drawTransport(btnNext_, 2, hover_ == HitNext);
        std::wstring frameLabel = L"第 " + std::to_wstring(frame + 1) + L" / " + std::to_wstring(frames) + L" 帧";
        drawText(frameLabel, fBodyBold_, frameInfo_, bText_, DWRITE_TEXT_ALIGNMENT_LEADING);

        const float frac = frames > 1 ? static_cast<float>(frame) / static_cast<float>(frames - 1) : 0.0f;
        const float x1 = timelineX1_, x2 = timelineX2_, ty = timelineY_;
        fillRound(R{x1, ty - 2.5f, x2 - x1, 5.0f}, 2.5f, bDim_);
        if (frac > 0.001f) fillRound(R{x1, ty - 2.5f, (x2 - x1) * frac, 5.0f}, 2.5f, bInk_);
        const bool tHover = hover_ == HitTimeline || dragKind_ == DragTimeline;
        const float thumb = tHover ? 7.5f : 6.5f;
        const float tx = x1 + (x2 - x1) * frac;
        fillCircle(tx, ty, thumb, bPaper_);
        strokeCircle(tx, ty, thumb, bInk_, 1.6f);

        for (int i = 0; i < 3; ++i) drawPill(speeds_[i], kSpeedLabels[i], speedIndex_ == i, hover_ == HitSpeedBase + i, fPill_, fPillBold_);
        drawPill(bonesPill_, L"显示骨架", showBones_, hover_ == HitBones, fPill_, fPillBold_);
        drawText(L"左右拖动旋转 · 拖动进度条定格", fSmall_, hintRect_, bText_, DWRITE_TEXT_ALIGNMENT_LEADING);
        drawPill(resetPill_, L"归位", false, hover_ == HitReset, fPill_, fPillBold_);
        drawPill(desktopPill_, L"在桌面播放", true, hover_ == HitPlayDesktop, fPill_, fPillBold_);
    }

    void drawSpriteSheet() {
        drawCard(sheetCard_);
        if (sheetClip_ < 0) {
            pushClip(sheetView_);
            for (const SheetCell& cell : sheetCells_) {
                const R& r = cell.rect;
                const CatClip clip = static_cast<CatClip>(cell.clip);
                fillRound(r, 14, bSoft_);
                strokeRound(r, 14, bLine_, 1.0f);
                drawText(clipNames[cell.clip], fBodyBold_, R{r.x + 12, r.y + 8, r.w - 64, 18}, bInk_, DWRITE_TEXT_ALIGNMENT_LEADING);
                std::wstring fc = std::to_wstring(frameCount(clip)) + L"f";
                drawText(fc, fMono_, R{r.x + r.w - 58, r.y + 8, 46, 18}, bText_, DWRITE_TEXT_ALIGNMENT_TRAILING);
                const float gx = r.x + 12, gy = r.y + 30, gw = r.w - 24, gh = r.h - 38;
                const float gap = 6, cw = (gw - gap * 3) / 4.0f;
                for (int s = 0; s < 4; ++s) {
                    R cr{gx + s * (cw + gap), gy, cw, gh};
                    const double p = static_cast<double>(s) / 3.0 * 0.85 + 0.05;
                    const double yaw = -pi / 4;
                    CatPose pose = CatAnimations::evaluate(clip, p, yaw, 0.0);
                    RenderOptions opts{};
                    opts.coat = static_cast<CatCoat>(settings_.coat);
                    opts.showShadow = true;
                    opts.showPlatform = false;
                    opts.showBones = false;
                    drawCatIn(cr, std::min(cr.w, cr.h) * 0.42f, pose, yaw, opts);
                }
            }
            popClip();
        } else {
            const CatClip clip = static_cast<CatClip>(sheetClip_);
            drawText(clipNames[sheetClip_], fHeading_, R{sheetHeader_.x, sheetHeader_.y, sheetHeader_.w - 100, sheetHeader_.h}, bInk_, DWRITE_TEXT_ALIGNMENT_LEADING);
            drawPill(sheetBack_, L"全部动作", false, hover_ == HitSheetBack, fPill_, fPillBold_);
            pushClip(sheetView_);
            const int count = frameCount(clip);
            for (const SheetCell& cell : sheetCells_) {
                const R& r = cell.rect;
                fillRound(r, 12, bCell_);
                strokeRound(r, 12, bLine_, 1.0f);
                R catRect{r.x + 6, r.y + 6, r.w - 12, r.h - 28};
                const double p = count > 1 ? static_cast<double>(cell.frame) / (count - 1) : 0.0;
                const double yaw = -pi / 4;
                CatPose pose = CatAnimations::evaluate(clip, p, yaw, 0.0);
                RenderOptions opts{};
                opts.coat = static_cast<CatCoat>(settings_.coat);
                opts.showShadow = true;
                opts.showPlatform = false;
                opts.showBones = false;
                drawCatIn(catRect, std::min(catRect.w, catRect.h) * 0.42f, pose, yaw, opts);
                std::wstring idx = L"#" + std::to_wstring(cell.frame + 1);
                drawText(idx, fMono_, R{r.x, r.b() - 22, r.w, 16}, bText_, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
            popClip();
        }
        if (sheetMaxScroll_ > 0.5f && sheetView_.h > 1) {
            const float trackX = sheetView_.r() - 5.0f;
            fillRound(R{trackX, sheetView_.y + 2, 5, sheetView_.h - 4}, 2.5f, bDim_);
            const float avail = sheetView_.h - 4;
            const float thumbH = std::max(26.0f, avail * (sheetView_.h / std::max(sheetView_.h, sheetContentH_)));
            const float travel = avail - thumbH;
            const float t = sheetMaxScroll_ > 0 ? scrollY_ / sheetMaxScroll_ : 0;
            fillRound(R{trackX, sheetView_.y + 2 + travel * t, 5, thumbH}, 2.5f, bText_);
        }
    }

    void drawPlayground() {
        drawCard(playCard_);
        drawText(L"移动、点击、滚动或拖动毛线球，也可以拖动音量条听猫咪喵叫", fSmall_, playHint_, bText_, DWRITE_TEXT_ALIGNMENT_CENTER);

        const int volume = static_cast<int>(std::lround(sandboxSlider_.level * 100));
        const R& tr = volumeTrack_;
        fillRound(tr, 15, bWhite_);
        if (volume > 0) {
            const float fillH = std::max(tr.w, tr.h * sandboxSlider_.level);
            fillRound(R{tr.x, tr.y + tr.h - fillH, tr.w, fillH}, 15, bAmber_);
        }
        strokeRound(tr, 15, bLine_, 1.2f);
        const float cx = tr.x + tr.w * 0.5f, cy = tr.y + tr.h - 21.0f;
        {
            D2D1_POINT_2F spk[6] = {{cx - 6.0f, cy - 2.5f}, {cx - 2.0f, cy - 2.5f}, {cx + 3.5f, cy - 6.5f},
                                    {cx + 3.5f, cy + 6.5f}, {cx - 2.0f, cy + 2.5f}, {cx - 6.0f, cy + 2.5f}};
            fillPoly(spk, 6, bInk_);
            if (volume > 2) {
                strokeArc(cx + 2.5f, cy, 7.0f, -0.75f, 0.75f, bInk_, 1.4f);
                if (volume > 45) strokeArc(cx + 2.5f, cy, 10.0f, -0.75f, 0.75f, bInk_, 1.4f);
            } else {
                rt_->DrawLine(D2D1::Point2F(cx - 6.5f, cy + 7.0f), D2D1::Point2F(cx + 8.0f, cy - 7.0f), bInk_, 1.6f);
            }
        }
        std::wstring volText = percentText(volume);
        drawText(volText, fSmallSemi_, R{tr.x - 14, tr.b() + 8, tr.w + 28, 18}, bInk_, DWRITE_TEXT_ALIGNMENT_CENTER);

        if (yarnInit_) {
            const float bx = yarnX_, by = yarnY_, rad = 22.0f;
            if (d2d_) {
                ID2D1PathGeometry* path = nullptr;
                if (SUCCEEDED(d2d_->CreatePathGeometry(&path)) && path) {
                    ID2D1GeometrySink* sink = nullptr;
                    if (SUCCEEDED(path->Open(&sink)) && sink) {
                        sink->BeginFigure(D2D1::Point2F(bx - 2, by + 12), D2D1_FIGURE_BEGIN_FILLED);
                        sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(bx + 10, by + 22), D2D1::Point2F(bx + 20, by + 6), D2D1::Point2F(bx + 32, by + 18)));
                        sink->EndFigure(D2D1_FIGURE_END_OPEN);
                        sink->Close();
                        sink->Release();
                        rt_->DrawGeometry(path, bAmber_, 3.0f, roundStroke_);
                    }
                    path->Release();
                }
            }
            rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(bx + 2.0f, by + 21.0f), 20.0f, 5.0f), bShadow_);
            fillCircle(bx, by, rad, hover_ == HitYarn || yarnDragging_ ? bAmberHover_ : bAmber_);
            strokeRotatedEllipse(bx, by, 19.0f, 9.0f, 28.0f, bAmberDark_, 1.6f);
            strokeRotatedEllipse(bx, by, 19.0f, 10.0f, -32.0f, bAmberDark_, 1.6f);
            strokeRotatedEllipse(bx, by, 15.0f, 7.0f, 6.0f, bAmberLight_, 1.4f);
        }
    }

    void drawStage() {
        rt_->Clear(D2D1::ColorF(kGround, 1.0f));
        if (stageW_ < 80 || stageH_ < 80) return;
        drawHeader();
        if (mode_ == 0) drawMechanism();
        else if (mode_ == 1) drawSpriteSheet();
        else drawPlayground();
    }

    // ------------------------------------------------------------------ stage interaction

    void selectClip(int index) {
        if (index < 0 || index > 16) return;
        selectedClip_ = index;
        frameFloat_ = 0;
        playing_ = true;
        switch (static_cast<CatClip>(index)) {
        case CatClip::meow: previewSound_({CatSoundCue::meow, 1.0}); break;
        case CatClip::purrAndTurn: previewSound_({CatSoundCue::purr}); break;
        case CatClip::spinAndFall: previewSound_({CatSoundCue::spinDizzy}); break;
        default: break;
        }
        if (stage_) InvalidateRect(stage_, nullptr, FALSE);
    }

    void stepFrame(int delta) {
        CatClip clip = static_cast<CatClip>(selectedClip_);
        const int frames = frameCount(clip);
        if (frames <= 0) return;
        const int cur = ((static_cast<int>(std::floor(frameFloat_)) % frames) + frames) % frames;
        const int next = ((cur + delta) % frames + frames) % frames;
        frameFloat_ = next;
        playing_ = false;
        if (stage_) InvalidateRect(stage_, nullptr, FALSE);
    }

    void setFrameFromX(float lx) {
        CatClip clip = static_cast<CatClip>(selectedClip_);
        const int frames = frameCount(clip);
        if (frames <= 0) return;
        float t = timelineX2_ > timelineX1_ ? (lx - timelineX1_) / (timelineX2_ - timelineX1_) : 0.0f;
        t = std::clamp(t, 0.0f, 1.0f);
        int frame = clampInt(static_cast<int>(std::lround(t * (frames - 1))), 0, frames - 1);
        frameFloat_ = frame;
        playing_ = false;
        if (stage_) InvalidateRect(stage_, nullptr, FALSE);
    }

    void setVolumeFromY(float ly) {
        float t = (ly - volumeTrack_.y) / std::max(1.0f, volumeTrack_.h);
        float level = std::clamp(1.0f - t, 0.0f, 1.0f);
        if (sandboxSlider_.update(level) && sandboxVolume_) sandboxVolume_(level);
        sandboxDirty_ = true;
    }

    void scrollSheet(float y) {
        float ny = std::clamp(y, 0.0f, sheetMaxScroll_);
        if (ny == scrollY_) return;
        scrollY_ = ny;
        layoutStage();
        if (stage_) InvalidateRect(stage_, nullptr, FALSE);
    }

    void scrollFromY(float ly) {
        if (sheetMaxScroll_ <= 0 || sheetView_.h <= 1) return;
        const float avail = sheetView_.h - 4;
        const float thumbH = std::max(26.0f, avail * (sheetView_.h / std::max(sheetView_.h, sheetContentH_)));
        const float travel = avail - thumbH;
        if (travel < 1.0f) {
            scrollSheet(0);
            return;
        }
        float t = (ly - (sheetView_.y + 2) - thumbH * 0.5f) / travel;
        t = std::clamp(t, 0.0f, 1.0f);
        scrollSheet(t * sheetMaxScroll_);
    }

    void openSheet(int clip) {
        if (clip < -1 || clip > 16) return;
        sheetClip_ = clip;
        scrollY_ = 0;
        hover_ = HitNone;
        layoutStage();
        if (stage_) InvalidateRect(stage_, nullptr, FALSE);
    }

    void setMode(int mode) {
        if (mode < 0 || mode > 2 || mode_ == mode) return;
        cancelDrag();
        mode_ = mode;
        if (mode == 2) { yarnInit_ = false; sandboxSlider_ = {}; }
        hover_ = HitNone;
        layoutStage();
        if (stage_) InvalidateRect(stage_, nullptr, FALSE);
    }

    void cancelDrag() {
        dragKind_ = DragNone;
        yarnDragging_ = false;
        if (stage_ && GetCapture() == stage_) ReleaseCapture();
    }

    void onStageMouseDown(float lx, float ly) {
        const int hit = hitTest(lx, ly);
        if (hit == HitNone) return;
        if (hit >= HitTabBase && hit < HitTabBase + 3) {
            setMode(hit - HitTabBase);
            return;
        }
        if (hit == HitCoatToggle) {
            settings_.coat = (settings_.coat + 1) % coatCount;
            if (coatCombo_) SendMessageW(coatCombo_, CB_SETCURSEL, settings_.coat, 0);
            if (changed_) changed_();
            if (stage_) InvalidateRect(stage_, nullptr, FALSE);
            return;
        }
        if (mode_ == 0) {
            if (hit == HitPreview) {
                dragKind_ = DragPreview;
                dragLastX_ = lx;
                dragLastY_ = ly;
                SetCapture(stage_);
                return;
            }
            if (hit >= HitClipBase && hit < HitClipBase + 17) {
                selectClip(hit - HitClipBase);
                return;
            }
            if (hit >= HitCompassBase && hit < HitCompassBase + 8) {
                const int dir = hit - HitCompassBase;
                compassDir_ = dir;
                yaw_ = kCompassYaws[dir];
                if (stage_) InvalidateRect(stage_, nullptr, FALSE);
                return;
            }
            if (hit == HitPrev) { stepFrame(-1); return; }
            if (hit == HitNext) { stepFrame(1); return; }
            if (hit == HitPlay) {
                playing_ = !playing_;
                if (stage_) InvalidateRect(stage_, nullptr, FALSE);
                return;
            }
            if (hit == HitTimeline) {
                setFrameFromX(lx);
                dragKind_ = DragTimeline;
                SetCapture(stage_);
                return;
            }
            if (hit >= HitSpeedBase && hit < HitSpeedBase + 3) {
                speedIndex_ = hit - HitSpeedBase;
                if (stage_) InvalidateRect(stage_, nullptr, FALSE);
                return;
            }
            if (hit == HitBones) {
                showBones_ = !showBones_;
                if (stage_) InvalidateRect(stage_, nullptr, FALSE);
                return;
            }
            if (hit == HitReset) {
                yaw_ = -pi / 4;
                compassDir_ = 5;
                if (stage_) InvalidateRect(stage_, nullptr, FALSE);
                return;
            }
            if (hit == HitPlayDesktop) {
                if (play_) play_(static_cast<CatClip>(selectedClip_));
                return;
            }
        } else if (mode_ == 1) {
            if (hit == HitSheetBack) { openSheet(-1); return; }
            if (hit >= HitSheetCardBase && hit < HitSheetCardBase + 17) { openSheet(hit - HitSheetCardBase); return; }
            if (hit >= HitSheetFrameBase && hit < HitSheetFrameBase + 64) {
                const int frame = hit - HitSheetFrameBase;
                const int clipIndex = sheetClip_ >= 0 ? sheetClip_ : 0;
                selectedClip_ = clipIndex;
                frameFloat_ = frame;
                playing_ = false;
                sheetClip_ = -1;
                scrollY_ = 0;
                mode_ = 0;
                dragKind_ = DragNone;
                hover_ = HitNone;
                layoutStage();
                if (stage_) InvalidateRect(stage_, nullptr, FALSE);
                return;
            }
            if (hit == HitSheetScrollbar) {
                dragKind_ = DragScrollbar;
                scrollFromY(ly);
                SetCapture(stage_);
                return;
            }
        } else {
            if (hit == HitYarn) {
                yarnDragging_ = true;
                dragKind_ = DragYarn;
                yarnVX_ = yarnVY_ = 0;
                SetCapture(stage_);
                return;
            }
            if (hit == HitVolumeBar) {
                dragKind_ = DragVolume;
                setVolumeFromY(ly);
                SetCapture(stage_);
                return;
            }
        }
    }

    void onStageMouseMove(float lx, float ly) {
        switch (dragKind_) {
        case DragPreview: {
            const float dx = lx - dragLastX_;
            dragLastX_ = lx;
            dragLastY_ = ly;
            if (dx != 0) {
                yaw_ = wrapAngle(yaw_ + dx * 0.015);
                compassDir_ = -1;
                if (stage_) InvalidateRect(stage_, nullptr, FALSE);
            }
            break;
        }
        case DragTimeline:
            setFrameFromX(lx);
            break;
        case DragYarn: {
            const float nx = std::clamp(lx, playLeft_, playRight_);
            const float ny = std::clamp(ly, playTop_, playBottom_);
            yarnVX_ = (nx - yarnX_) * 18;
            yarnVY_ = (ny - yarnY_) * 18;
            yarnX_ = nx;
            yarnY_ = ny;
            sandboxDirty_ = true;
            break;
        }
        case DragVolume:
            setVolumeFromY(ly);
            break;
        case DragScrollbar:
            scrollFromY(ly);
            break;
        default:
            break;
        }
    }

    void onStageMouseUp() {
        const int kind = dragKind_;
        dragKind_ = DragNone;
        if (kind == DragYarn) {
            yarnDragging_ = false;
            previewSound_({CatSoundCue::pawTap, 0.7});
        }
        if (kind != DragNone) {
            if (stage_ && GetCapture() == stage_) ReleaseCapture();
            if (stage_) InvalidateRect(stage_, nullptr, FALSE);
        }
    }

    void onStageWheel(int delta) {
        int notches = delta / WHEEL_DELTA;
        if (notches == 0) notches = delta > 0 ? 1 : -1;
        if (mode_ == 0) {
            stepFrame(notches);
        } else if (mode_ == 1) {
            scrollSheet(scrollY_ - notches * 56.0f);
        }
    }

    void onStageKey(WPARAM vk) {
        if (mode_ == 0) {
            if (vk == VK_SPACE) {
                playing_ = !playing_;
                if (stage_) InvalidateRect(stage_, nullptr, FALSE);
            } else if (vk == VK_LEFT) {
                stepFrame(-1);
            } else if (vk == VK_RIGHT) {
                stepFrame(1);
            } else if (vk == VK_HOME) {
                yaw_ = -pi / 4;
                compassDir_ = 5;
                if (stage_) InvalidateRect(stage_, nullptr, FALSE);
            }
        } else if (mode_ == 1) {
            if (vk == VK_BACK || vk == VK_ESCAPE) {
                if (sheetClip_ >= 0) openSheet(-1);
            } else if (vk == VK_PRIOR) {
                scrollSheet(scrollY_ - sheetView_.h * 0.8f);
            } else if (vk == VK_NEXT) {
                scrollSheet(scrollY_ + sheetView_.h * 0.8f);
            }
        }
    }

    LRESULT onStageMsg(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE: {
            const int w = std::max(1, static_cast<int>(LOWORD(lp)));
            const int h = std::max(1, static_cast<int>(HIWORD(lp)));
            stageW_ = static_cast<float>(w) / scale_;
            stageH_ = static_cast<float>(h) / scale_;
            if (rt_) rt_->Resize(D2D1::SizeU(static_cast<UINT>(w), static_cast<UINT>(h)));
            layoutStage();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_PAINT:
            paintStage();
            return 0;
        case WM_MOUSEMOVE: {
            const float lx = static_cast<float>(GET_X_LPARAM(lp)) / scale_;
            const float ly = static_cast<float>(GET_Y_LPARAM(lp)) / scale_;
            if (dragKind_ != DragNone) {
                onStageMouseMove(lx, ly);
            } else {
                if (!trackingMouse_) {
                    TRACKMOUSEEVENT tme{};
                    tme.cbSize = sizeof(tme);
                    tme.dwFlags = TME_LEAVE;
                    tme.hwndTrack = hwnd;
                    if (TrackMouseEvent(&tme)) trackingMouse_ = true;
                }
                const int hit = hitTest(lx, ly);
                const int next = hoverable(hit) ? hit : HitNone;
                if (hover_ != next) {
                    hover_ = next;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            trackingMouse_ = false;
            if (hover_ != HitNone) {
                hover_ = HitNone;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            SetFocus(hwnd);
            const float lx = static_cast<float>(GET_X_LPARAM(lp)) / scale_;
            const float ly = static_cast<float>(GET_Y_LPARAM(lp)) / scale_;
            onStageMouseDown(lx, ly);
            return 0;
        }
        case WM_LBUTTONUP:
            onStageMouseUp();
            return 0;
        case WM_CAPTURECHANGED:
            dragKind_ = DragNone;
            yarnDragging_ = false;
            return 0;
        case WM_MOUSEWHEEL:
            onStageWheel(GET_WHEEL_DELTA_WPARAM(wp));
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                HCURSOR cur = curArrow_;
                POINT p{};
                GetCursorPos(&p);
                ScreenToClient(hwnd, &p);
                const int hit = hitTest(p.x / scale_, p.y / scale_);
                if (dragKind_ == DragPreview || dragKind_ == DragTimeline) cur = curSizeWE_;
                else if (dragKind_ == DragYarn || hit == HitYarn) cur = curSizeAll_;
                else if (hit == HitPreview || hit == HitTimeline) cur = curSizeWE_;
                else if (hit == HitNone || hit == HitSheetScrollbar) cur = curArrow_;
                else cur = curHand_;
                SetCursor(cur ? cur : curArrow_);
                return TRUE;
            }
            break;
        case WM_KEYDOWN:
            onStageKey(wp);
            return 0;
        case WM_NCDESTROY:
            stage_ = nullptr;
            return DefWindowProcW(hwnd, msg, wp, lp);
        default:
            break;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};

// ---------------------------------------------------------------------------
// Panel public API.

Panel::Panel(Settings& settings, std::function<void()> changed, std::function<void(CatClip)> play,
             std::function<void(float)> sandboxVolume, std::function<void(CatSoundCue)> previewSound,
             std::function<bool(YarnShortcut)> bindYarn)
    : impl(std::make_unique<Impl>(settings, std::move(changed), std::move(play),
                                  std::move(sandboxVolume), std::move(previewSound), std::move(bindYarn))) {}

Panel::~Panel() = default;

void Panel::show() {
    if (impl) impl->showPanel();
}

HWND Panel::hwnd() const {
    return impl ? impl->hwnd_ : nullptr;
}

bool Panel::allowsDragAtCursor() const {
    if (!impl || impl->mode_ != 2 || !IsWindowVisible(impl->stage_)) return true;
    POINT p{};
    if (!GetCursorPos(&p) || WindowFromPoint(p) != impl->stage_) return true;
    ScreenToClient(impl->stage_, &p);
    const int hit = impl->hitTest(p.x / impl->scale_, p.y / impl->scale_);
    return hit == HitYarn;
}

} // namespace cat
