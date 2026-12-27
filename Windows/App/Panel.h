#pragma once

#include <functional>
#include <memory>

#include "Settings.h"

// Minimal forward declaration of the Win32 HWND handle so this header does not
// have to include <windows.h> (which would define the DrawText macro before
// Direct2D headers are parsed).
struct HWND__;
typedef struct HWND__* HWND;

namespace cat {
inline constexpr const wchar_t* kCoatItems[] = {L"黑猫", L"橘猫", L"礼服", L"雪白", L"虎斑",
                                                L"布偶猫", L"三花猫", L"金渐层猫", L"银渐层猫",
                                                L"暹罗猫", L"阿比猫", L"黑色虎斑猫"};

// Pure Win32 settings + interactive action inspector window.
// Owns the top-level settings window and an embedded Direct2D preview surface.
// Create, show and destroy on the owning UI thread only.
class Panel {
public:
    Panel(Settings& settings, std::function<void()> changed, std::function<void(CatClip)> play,
          std::function<void(float)> sandboxVolume, std::function<void(CatSoundCue)> previewSound,
          std::function<void()> openPreferences);
    ~Panel();

    Panel(const Panel&) = delete;
    Panel& operator=(const Panel&) = delete;

    // Shows / restores the window and starts preview animation.
    void show();
    void syncControls();
    // Top-level window handle (valid after construction, null after destruction).
    HWND hwnd() const;

    // Blank playground space and the volume slider are never grabbable yarn.
    bool allowsDragAtCursor() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace cat
