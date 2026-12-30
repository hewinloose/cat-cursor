#pragma once
#include "../Core/CatTypes.h"
#include <algorithm>

namespace cat {

class PreviewTimeline {
    double elapsed_ = 0;
public:
    // Loops exclude the repeated endpoint. One-shots include the final pose.
    static double frameProgress(CatClip clip, int index) {
        return double(index) / (loops(clip) ? frameCount(clip) : frameCount(clip) - 1);
    }

    void seek(CatClip clip, int index) {
        elapsed_ = frameProgress(clip, index) * duration(clip);
    }

    void advance(CatClip clip, double seconds) {
        constexpr double hold = 0.6; // In playback seconds, scaled with the clip.
        const double period = duration(clip) + (loops(clip) ? 0.0 : hold);
        elapsed_ = std::fmod(elapsed_ + seconds, period);
    }

    double progress(CatClip clip) const {
        return std::min(elapsed_ / duration(clip), 1.0);
    }

    int frame(CatClip clip) const {
        const int count = frameCount(clip);
        const double t = progress(clip);
        if (!loops(clip)) return static_cast<int>(std::lround(t * (count - 1)));
        // Roundoff after seeking must not select the preceding frame.
        return std::min(count - 1, static_cast<int>(std::floor(t * count + 1e-9)));
    }
};

} // namespace cat
