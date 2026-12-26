#pragma once

#include <functional>
#include <memory>

#include "Settings.h"

struct HWND__;
typedef struct HWND__* HWND;

namespace cat {

class PreferencesPopup {
public:
    PreferencesPopup(Settings& settings, HWND owner, std::function<void()> updateChanged,
                     std::function<bool(YarnShortcut)> bindYarn);
    ~PreferencesPopup();

    PreferencesPopup(const PreferencesPopup&) = delete;
    PreferencesPopup& operator=(const PreferencesPopup&) = delete;

    void show();
    HWND hwnd() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cat
