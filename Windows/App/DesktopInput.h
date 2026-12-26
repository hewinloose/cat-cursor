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

struct SandboxVolumeInput {
    float level = 0.65f;
    float lastNotified = level;
    bool update(float next) {
        level = next;
        // A nominal 100% -> 95% move can round slightly above five points.
        if (std::abs(level - lastNotified) <= 0.05f + 1e-6f) return false;
        lastNotified = level;
        return true;
    }
};

// A nonzero Raw Input packet requests a direction, even for a fine wheel.
// The state machine coalesces packets during a turn and rejects blocked input.
struct WheelInput {
    void apply(CatStateMachine& brain, int delta, bool horizontal) {
        if (!delta) return;
        const int direction = delta > 0 ? 1 : -1;
        brain.handleScroll(horizontal ? direction : 0, horizontal ? 0 : direction, delta % 120 != 0);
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
