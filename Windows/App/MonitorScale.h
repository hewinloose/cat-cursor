#pragma once
#include <windows.h>
#include <shellscalingapi.h>

namespace cat {
inline double monitorScale(HMONITOR monitor) {
    UINT x = 0, y = 0;
    return SUCCEEDED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &x, &y)) && x ? x / 96. : 1.;
}
}
