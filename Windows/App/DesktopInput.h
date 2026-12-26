#pragma once
#include "../Core/CatStateMachine.h"

namespace cat {
// Decide what was grabbed at mouse-down, not when crossing another target later.
struct LeftButtonInput {
    bool down = false;
    bool canDrag = false;
    void press(CatStateMachine& brain, Point p, bool allowDrag) {
        down = brain.currentClip != CatClip::spinAndFall;
        canDrag = down && allowDrag;
        brain.handleLeftClick(p);
    }
    void move(CatStateMachine& brain, Point p) {
        if (canDrag) brain.handleLeftDrag(p);
        else brain.updatePointerTarget(p);
    }
    void release(CatStateMachine& brain) {
        if (down || brain.isDragging) brain.handleLeftUp();
        down = canDrag = false;
    }
};

// Raw Input has no momentum flag. Keep detents discrete, but convert fractional
// detents into continuous logical travel and retain sub-threshold remainders.
struct WheelInput {
    double remainder[2]{};
    void apply(CatStateMachine& brain, int delta, bool horizontal) {
        double& pending = remainder[horizontal];
        if (!brain.config.reactToScroll || brain.isDragging || brain.currentClip == CatClip::spinAndFall) {
            pending = 0;
            return;
        }
        constexpr int detent = 120;
        const bool precise = delta % detent != 0;
        const double distance = precise ? pending + delta * (40.0 / detent) : double(delta) / detent;
        if (precise && std::abs(distance) <= .45) { pending = distance; return; }
        pending = 0;
        brain.handleScroll(horizontal ? distance : 0, horizontal ? 0 : distance, precise);
    }
};

// The inspector can demonstrate locomotion without synthesizing mouse input.
// Keep following the real pointer; only override the visible clip for one cycle.
struct DesktopDemo {
    CatClip selected = CatClip::idle;
    double elapsed = -1;
    bool active() const { return elapsed >= 0 && elapsed < duration(selected); }
    void cancel() { elapsed = -1; }
    void start(CatStateMachine& brain, CatClip selected) {
        cancel();
        if (selected <= CatClip::loading || selected == CatClip::drag ||
            (selected == CatClip::sleep && !brain.config.idleSleepEnabled)) {
            brain.triggerManualClip(CatClip::idle);
            this->selected = selected;
            elapsed = 0;
        } else {
            brain.triggerManualClip(selected);
        }
    }
    void apply(CatFrameSnapshot& frame, double dt) {
        if (!active()) return;
        if (frame.clip == CatClip::spinAndFall) {
            cancel();
            return;
        }
        const double seconds = duration(selected);
        frame.clip = selected;
        frame.progress = elapsed / seconds;
        frame.pose = CatAnimations::evaluate(selected, frame.progress, frame.yaw);
        frame.soundCues.clear();
        elapsed += dt;
    }
};
} // namespace cat
