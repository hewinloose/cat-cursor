#pragma once

#include "../Core/CatTypes.h"

#include <memory>
#include <vector>

namespace cat {

/// Native Windows audio engine for the 14 bundled MP3 sounds and default-output
/// volume/mute change detection. Intended for the UI thread after COM has been
/// initialized with CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED).
class Audio {
public:
    Audio();
    ~Audio();

    void update(CatClip clip, const std::vector<CatSoundCue>& cues, CatCoat coat, bool enabled, double volume /*0..1*/);
    void preview(CatSoundCue cue, CatCoat coat, bool enabled, double volume);
    void stop();
    bool volumeChanged(float& volume, bool& muted);
    int loadedCount() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cat
