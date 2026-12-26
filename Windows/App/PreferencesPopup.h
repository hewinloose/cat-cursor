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
                     std::function<void()> checkUpdate, std::function<bool(YarnShortcut)> bindYarn,
                     std::function<void()> openGithub);
    ~PreferencesPopup();

    PreferencesPopup(const PreferencesPopup&) = delete;
    PreferencesPopup& operator=(const PreferencesPopup&) = delete;

    void show();
    void setUpdateChecking(bool checking);
    void setUpdateMessage(const wchar_t* message);
    HWND hwnd() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cat
