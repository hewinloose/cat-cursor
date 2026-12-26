#pragma once
#include "../Core/CatTypes.h"
#include <optional>
#include <string>
namespace cat {
struct YarnShortcut {
    unsigned modifiers;
    char key;
    bool operator==(const YarnShortcut&) const = default;
    std::wstring label() const;
};
extern const YarnShortcut defaultYarnShortcut;

struct Settings {
    int coat=0,size=100,dot=1,volume=65;
    bool companion=false,audio=true,shake=true,wheel=true,reactToVolume=true,rest=true;
    bool launchAtStartup=false,autoUpdate=false;
    std::optional<Point> yarnSpot; // Physical desktop pixels; unset uses the current work area's bottom right.
    YarnShortcut yarnShortcut = defaultYarnShortcut;
    static Settings load();
    void save() const;
    bool launchAtStartupEnabled() const;
    bool applyLaunchAtStartup(bool enabled) const;
};
inline constexpr const wchar_t* clipNames[]={L"待机",L"散步",L"奔跑",L"坐下",L"加载中",L"趴下",L"睡觉",L"睡醒",L"左爪",L"右爪",L"双爪",L"拖拽",L"转晕倒地",L"呼噜转身",L"伸懒腰",L"喵叫",L"翻滚"};
}
