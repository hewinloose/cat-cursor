#pragma once
#include "CatAnimations.h"
#include "CatSkeleton.h"
#include "CatTypes.h"

#include <array>
#include <optional>
#include <utility>
#include <vector>

namespace cat {

/// Configuration knobs passed into `CatStateMachine` from the app settings.
/// Aggregate, bools in Swift declaration order (all default `true`).
struct CatBehaviorConfig {
    bool reactToVolume = true;
    bool reactToShake = true;
    bool reactToScroll = true;
    bool idleSleepEnabled = true;
};

/// Output snapshot produced each tick for the renderer and overlay window.
struct CatFrameSnapshot {
    Point position;
    double yaw = 0.0;
    CatClip clip = CatClip::idle;
    double progress = 0.0;
    CatPose pose;
    std::vector<CatSoundCue> soundCues;
    double yarnOffsetX = 0; // Logical pixels relative to the saved play spot.
};

/// Real-time behavioral brain translating desktop cursor events, drags, teasing/shakes,
/// scroll physics, system volume, and idle durations into smooth 17-clip animations and sound cues.
///
/// Faithful native port of `macOS/Sources/CatCursorCore/Core/CatStateMachine.swift`.
/// All coordinates are macOS Y-UP logical points (the host converts to screen space).
class CatStateMachine {
public:
    /// Canonical resting facing angle (radians): matches `cat-cursor-xi.vercel.app` (`DA = -pi/4`),
    /// perched upper-right of the dot facing down-left 3/4 toward both the dot and the viewer.
    static constexpr double canonicalRestYaw = -pi / 4.0;

    // MARK: - Public runtime state (Swift `public private(set) var` / `public var` names)

    /// Cat render-box center in logical screen coordinates.
    Point position;
    /// Raw pointer hotspot.
    Point pointerPosition;
    /// Computed target body center after applying paw-hotspot alignment & follow-mode offset.
    Point targetPosition;

    double yaw = canonicalRestYaw;
    double targetYaw = canonicalRestYaw;
    CatClip currentClip = CatClip::idle;
    double clipTime = 0.0;
    double idleDuration = 0.0;
    bool isDragging = false;

    /// True while the cat is planted in place turning its head left-right tracking an oscillating cursor.
    bool isFascinatedTracking = false;
    /// True during the explosive dash immediately after cursor teasing stops.
    bool isPouncing = false;
    /// True during the intermediate flat-lidded drowsy sitting phase right before lying down.
    bool isDrowsySitting = false;

    /// Fast-attack / soft-release pointer velocity (`pt/s`) driving crisp Walk vs Run distinction.
    double smoothedPointerSpeed = 0.0;
    /// Continuous 3D roll angle (radians) driven directly by scroll wheel / trackpad inertia.
    double rollAngle = 0.0;
    double rollAngularVelocity = 0.0;
    /// Smooth curl-in / uncurl-out envelope (`0` = standing, `1` = full 3D rolling ball).
    double rollCurl = 0.0;

    CatBehaviorConfig config;

    CatStateMachine(
        Point initialPosition = {},
        CatBehaviorConfig config = {},
        CursorFollowMode followMode = CursorFollowMode::onPointer,
        double pixelsPerUnit = 34.0
    );

    /// True once the cat has finished circling around to the canonical upper-right perch.
    bool isSettledAtCanonicalPerch() const { return perchState.kind == PerchKind::settled; }

    // MARK: - External Event Inputs

    /// Updates the raw pointer position along with current cursor mode and render scale.
    void updatePointer(Point pointer, CursorFollowMode followMode = CursorFollowMode::onPointer, double pixelsPerUnit = 34.0);
    /// Convenience alias keeping compatibility with simpler callers/tests.
    void updatePointerTarget(Point newTarget);
    // A fixed play spot, independent of pointer motion and the companion offset.
    void setYarnTarget(std::optional<Point> center, bool held = false);
    // Rebase stored desktop coordinates when crossing a per-monitor DPI boundary.
    void rebaseScreen(Point anchor, double oldToNewScale);

    // Only an accepted press may start a desktop drag.
    bool handleLeftClick(Point point);
    bool handleLeftClick();
    void handleLeftDrag(Point point);
    void handleLeftUp();
    void handleRightClick();
    void handleMiddleClick();

    /// Feed precise or stepped deltas into a directional roll with an upright landing.
    void handleScroll(double deltaX, double deltaY, bool isPrecise = false, bool isMomentum = false);
    void handleVolumeChange(float volume, bool muted);
    void setSystemBusy(bool busy);

    /// Manually triggers any clip (used by Menu Bar quick-action bar).
    void triggerManualClip(CatClip clip);

    // MARK: - Per-Frame Tick

    CatFrameSnapshot tick(double dt);

    // MARK: - Helpers

    /// Computes the render-box center that places the cat's front paw contact zone directly on `pointer`.
    static Point computeAlignedBodyCenter(Point pointer, CatClip clip, double yaw, CursorFollowMode followMode, double pixelsPerUnit);
    /// Returns the canonical upper-right resting body center for `pointer`.
    Point canonicalPerchCenter(Point pointer) const;

    // MARK: - Angle Utilities

    static double wrapAngle(double angle);
    static double shortestAngleDelta(double from, double to);

private:
    // MARK: - Private nested state

    struct MotionSample {
        double time = 0.0;
        Point position;
        double speed = 0.0;
    };

    struct PendingClick {
        CatClip clip = CatClip::idle;
        float tapIntensity = 0.0f;
        double elapsed = 0.0;
    };

    enum class PerchKind { none, dwell, walkingToPerch, settled };

    struct PerchState {
        PerchKind kind = PerchKind::none;
        double elapsed = 0.0;
    };

    enum class RollStage { inactive, rolling, uncurling };

    struct FootStep {
        double u = 0.0;
        double dur = 0.0;
        double startX = 0.0;
        double startZ = 0.0;
        std::optional<double> targetX;
        std::optional<double> targetZ;
        double liftHeight = 0.0;
    };

    struct FootTrack {
        double x = 0.0, z = 0.0, y = 0.0;
        double rx = 0.0, rz = 0.0, h = 0.0;
        std::optional<FootStep> step;
        bool down = true;
        double bx = 0.0, bz = 0.0, curl = 0.0;
    };

    /// Swift tuple `(x: Double, z: Double)`.
    struct GroundCoord {
        double x = 0.0;
        double z = 0.0;
    };

    // MARK: - Private state

    CursorFollowMode followMode = CursorFollowMode::onPointer;
    double pixelsPerUnit = 34.0;
    double clock = 0.0;
    std::optional<Point> yarnTarget;
    bool yarnHeld = false;
    Point previousPointerPosition;

    CatPose previousPose = CatPose::neutralStanding();
    CatPose lastEvaluatedPose = CatPose::neutralStanding();
    double blendProgress = 1.0;
    double activeBlendDuration = 0.10;

    std::optional<CatClip> activeOneShot;
    bool isSystemBusy = false;
    bool isRunningMode = false;
    double runMomentumHold = 0.0;
    double runBankRoll = 0.0;
    double currentChaseSpeed = 0.0;

    // Canonical perch & idle lifecycle state (ported from `controller.js` Z/G/X)
    PerchState perchState{PerchKind::settled, 0.0};
    double orbitDesiredYaw = canonicalRestYaw;
    double yawVelocity = 0.0;
    double yawTurnSign = 0.0;
    std::optional<GroundCoord> prevGroundPos;
    GroundCoord groundVelocity;
    double smoothedGroundSpeed = 0.0;
    std::array<std::optional<FootTrack>, 4> feet;
    double lastFootScalePPU = 34.0;
    double tailTurnLagX = 0.0;
    double tailTurnLagV = 0.0;
    double gazeHeadYaw = 0.0;
    double gazeEyeX = 0.0;
    double gazeEyeY = 0.0;
    double gazeWeight = 1.0;
    Point restAnchorPointer; // Pointer at the start of an interruptible in-place action.
    Point sitAnchorPointer;
    double standUpAnticTimer = 0.0;
    double drowsySitFactor = 0.0;
    std::optional<double> lieDownEyeCap;

    // Pending click-on-arrival lunge when clicking while cat is far behind cursor
    std::optional<PendingClick> pendingClick;
    int afterStrikeScroll = 0;

    // Fascinated laser head-tracking state
    double fascinatedHeadYaw = 0.0;
    double fascinatedHeadRoll = 0.0;
    double fascinatedStillTimer = 0.0;
    double fascinatedNoReverseTimer = 0.0;

    // Left-button drag tracking
    bool isLeftMouseDown = false;
    Point leftDownPointer;
    double dragSpeed = 0.0;

    // Each roll aims for a complete turn, then opens out on landing.
    RollStage rollStage = RollStage::inactive;
    double rollLandingBounce = 0.0;
    int rollTargetTurn = 0; // Signed index of the upright landing, not a rounded angle.
    double scrollSoundCooldown = 0.0;

    // Oscillation / shake detection state
    std::vector<MotionSample> motionSamples;
    double shakeCooldown = 0.0;
    double volumeMeowCooldown = 0.0;
    std::vector<CatSoundCue> pendingCues;

    // MARK: - Private helpers

    bool oneShotIs(CatClip c) const { return activeOneShot.has_value() && *activeOneShot == c; }
    bool blocksInteraction() const { return oneShotIs(CatClip::spinAndFall); }
    bool perchIs(PerchKind k) const { return perchState.kind == k; }

    Point effectiveOrbitCenter(Point pointer) const;
    CatFrameSnapshot tickYarn(double dt);
    CatPose blendPose(const CatPose& pose, double dt);
    void triggerClickAction(CatClip clip, float intensity);
    void startRoll(int direction);
    void advanceScrollRoll(double dt);
    void selectLocomotionOrIdleClip(bool isMoving);
    void enterLieDown(bool fromSitting, double drowsyFactor);
    void stopRollImmediately();
    void triggerOneShot(CatClip clip, bool interruptible, double blendDuration = 0.10, double initialClipTime = 0.0);
    void switchClip(CatClip newClip, double blendDuration = 0.10, double initialClipTime = 0.0);
    void recordMotionSample(Point position, double speed);
    void analyzeOscillationAndShake(double dt, double rawPointerSpeed);

    GroundCoord screenPosToGroundRig(Point screenCenter) const;
    Point groundRigToScreenPos(double gx, double gz) const;
    GroundCoord pointerToGroundRig(Point pointer) const;
    void resetFootTrackers();
    void advanceYawCriticallyDamped(double goal, double dt);
    void applyGazeAndInertia(CatPose& pose, double dt, GroundCoord groundPos, double yawVel);
    void applyFootPinning(CatPose& pose, double dt, GroundCoord groundPos, GroundCoord groundVel, double yawVel, bool isChasing);
};

} // namespace cat
