#pragma once
#include "Settings.h"
#include "../Graphics/Bitmap.h"

namespace cat {
// The cat stays click-through. Only the painted ball receives mouse input.
class YarnWindow {
    Settings& settings;
    Bitmap image;
    HWND window = nullptr;
    bool playing = false, held = false;
    POINT spot{}, displayed{}, grip{}, press{};
    bool moved = false;
    static LRESULT CALLBACK proc(HWND,UINT,WPARAM,LPARAM);
    void move(POINT cursor);
    void release();
    void place(POINT desired, bool useCorner = false);
public:
    explicit YarnWindow(Settings& settings);
    ~YarnWindow();
    HWND hwnd() const { return window; }
    bool active() const { return playing; }
    bool dragging() const { return held; }
    POINT target() const { return spot; }
    void start();
    void fit() { place(spot); }
    void suspend();
    void stop() { suspend(); playing = false; }
    void update();
    void draw(double pixelsPerUnit, double travel);
};
}
