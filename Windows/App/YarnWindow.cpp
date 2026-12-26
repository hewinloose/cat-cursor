#include "YarnWindow.h"
#include "MonitorScale.h"
#include <windowsx.h>
#include <algorithm>
#include <stdexcept>

namespace cat {
YarnWindow::YarnWindow(Settings& settings):settings(settings) {
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = proc;
    wc.lpszClassName = L"CatCursor.Native.Yarn";
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    RegisterClassW(&wc);
    window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
        wc.lpszClassName, L"", WS_POPUP, 0,0,1,1, nullptr,nullptr,wc.hInstance,this);
    if (!window) throw std::runtime_error("Yarn window initialization failed");
}

YarnWindow::~YarnWindow() {
    release();
    DestroyWindow(window);
}

void YarnWindow::place(POINT desired, bool useCorner) {
    auto monitor = MonitorFromPoint(desired, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) return;
    const auto& r = info.rcWork;
    const double scale = settings.size / 100. * monitorScale(monitor);
    // Reserve room above the ball for the sitting cat, and to either side for the tail.
    const long side = std::min((r.right-r.left)/2, lround(62*scale+6));
    const long top = std::min((r.bottom-r.top)/2, lround(80*scale+6));
    const long bottom = std::min((r.bottom-r.top)/2, lround(14*scale+8));
    if (useCorner) desired = {r.right,r.bottom};
    spot = {std::clamp(desired.x, r.left+side, r.right-side),
            std::clamp(desired.y, r.top+top, r.bottom-bottom)};
}

void YarnWindow::start() {
    POINT p{};
    if (settings.yarnSpot) p = {lround(settings.yarnSpot->x), lround(settings.yarnSpot->y)};
    const bool useCorner = !settings.yarnSpot || !MonitorFromPoint(p, MONITOR_DEFAULTTONULL);
    if (useCorner) GetCursorPos(&p);
    place(p, useCorner);
    playing = true;
}

void YarnWindow::suspend() {
    release();
    ShowWindow(window, SW_HIDE);
}

void YarnWindow::move(POINT cursor) {
    if (!held || (!moved && cursor.x == press.x && cursor.y == press.y)) return;
    moved = true;
    place({cursor.x-grip.x, cursor.y-grip.y});
}

void YarnWindow::release() {
    if (!held) return;
    held = false;
    if (GetCapture() == window) ReleaseCapture();
    if (moved) {
        settings.yarnSpot = Point{double(spot.x), double(spot.y)};
        settings.save();
    }
}

void YarnWindow::update() {
    // A no-activate window can lose mouse messages outside its bounds.
    POINT p{};
    if (held && GetCursorPos(&p)) {
        move(p);
        // WM_LBUTTONDOWN is logical, but GetAsyncKeyState reads physical buttons.
        const int primary = GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON;
        if (!(GetAsyncKeyState(primary) & 0x8000)) release();
    }
}

LRESULT CALLBACK YarnWindow::proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) SetWindowLongPtrW(wnd,GWLP_USERDATA,
        reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
    auto self = reinterpret_cast<YarnWindow*>(GetWindowLongPtrW(wnd,GWLP_USERDATA));
    if (!self) return DefWindowProcW(wnd,msg,wp,lp);
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || (msg == WM_MOUSEMOVE && self->held)) {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ClientToScreen(wnd,&p);
        if (msg == WM_LBUTTONDOWN) {
            self->held = true;
            self->moved = false;
            self->press = p;
            self->grip = {p.x-self->displayed.x, p.y-self->displayed.y};
            SetCapture(wnd);
        } else {
            self->move(p);
            if (msg == WM_LBUTTONUP) self->release();
        }
        return 0;
    }
    if (msg == WM_CANCELMODE || msg == WM_CAPTURECHANGED) self->release();
    return DefWindowProcW(wnd,msg,wp,lp);
}

void YarnWindow::draw(double pixelsPerUnit, double travel) {
    const float scale = float(CatProjection::rigScale(pixelsPerUnit));
    const int half = int(std::ceil(14*scale));
    Canvas c(image.begin(2*half,2*half));
    using Matrix = D2D1::Matrix3x2F;
    const auto base = Matrix::Scale(scale,scale)*Matrix::Translation(float(half),float(half));
    c.transform(base);
    c.ellipse({0,9},11,3,rgb(0x34172A,.22));
    c.ellipse({},11.5,11.5,rgb(0xFFF6E5));
    c.ellipse({},10,10,rgb(0xAC3848));
    c.ellipse({-.6,-1},9,8.7,rgb(held ? 0xFF9A69 : 0xF36759));
    c.transform(Matrix::Rotation(float(travel / (10*scale) / deg))*base);
    c.begin(); c.move({-8,5}); c.quad({-7,-5},{3,-9});
    c.move({-5,8}); c.quad({-3,-3},{7,-6}); c.stroke(rgb(0xAC3848),1.5);
    c.begin(); c.move({-8,-4}); c.quad({-5,-8},{-1,-8});
    c.move({-6,4}); c.quad({-4,-4},{4,-7}); c.stroke(rgb(0xFFD1A1),1.6);
    c.begin(); c.move({-2,8}); c.quad({1,3},{9,2});
    c.move({0,4}); c.quad({4,0},{9,-1}); c.stroke(rgb(0xFFB58D),1.4);
    image.end();
    if (!held || moved) displayed = {spot.x+lround(travel),spot.y};
    if (!IsWindowVisible(window))
        SetWindowPos(window, HWND_TOPMOST, 0,0,0,0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    image.present(window,displayed);
}
}
