#include "CatStateMachine.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace cat {
namespace {

/// Swift `min(hi, max(lo, v))`.
inline double clampRange(double v, double lo, double hi) {
    return std::min(hi, std::max(lo, v));
}

constexpr double gazeRadius = 7.0; // Logical pixels around the planted paws.

constexpr bool isPawStrike(CatClip clip) {
    return clip == CatClip::leftPaw || clip == CatClip::rightPaw || clip == CatClip::bothPaws;
}

constexpr bool isPlantedAction(CatClip clip) {
    return clip == CatClip::spinAndFall || clip == CatClip::purrAndTurn || clip == CatClip::stretch;
}

// Desktop strikes finish sooner than the inspector's full sprite timeline.
inline double strikeDuration(CatClip clip) {
    return clip == CatClip::bothPaws ? 0.45 : 0.36;
}

/// Smooth C2 quintic easing (`lV` in `controller.js`).
inline double smoothQuintic(double x) {
    const double u = clampRange(x, 0.0, 1.0);
    return u * u * u * (10.0 + u * (-15.0 + 6.0 * u));
}

inline double smoothstep(double e0, double e1, double x) {
    const double u = clampRange((x - e0) / (e1 - e0), 0.0, 1.0);
    return u * u * (3.0 - 2.0 * u);
}

/// Swift `FootID.pair`: FL<->FR, BL<->BR (ids 0=FL, 1=FR, 2=BL, 3=BR).
inline int footPairIndex(int id) {
    switch (id) {
    case 0: return 1;
    case 1: return 0;
    case 2: return 3;
    default: return 2;
    }
}

inline CatPose::LegTarget legOf(const CatPose& p, int id) {
    switch (id) {
    case 0: return p.legFL;
    case 1: return p.legFR;
    case 2: return p.legBL;
    default: return p.legBR;
    }
}

inline CatPose::LegTarget& legRef(CatPose& p, int id) {
    switch (id) {
    case 0: return p.legFL;
    case 1: return p.legFR;
    case 2: return p.legBL;
    default: return p.legBR;
    }
}

/// Sound cue constructors (payload-less cues keep the default value of 1).
inline CatSoundCue cue(CatSoundCue::Kind kind, double value = 1.0) {
    return CatSoundCue{kind, value};
}

} // namespace

// MARK: - Init

CatStateMachine::CatStateMachine(
    Point initialPosition,
    CatBehaviorConfig config,
    double pixelsPerUnit
) {
    pointerPosition = initialPosition;
    previousPointerPosition = initialPosition;
    restAnchorPointer = initialPosition;
    perchAnchorPointer = initialPosition;
    this->pixelsPerUnit = pixelsPerUnit;
    this->config = config;
    const Point aligned = computeAlignedBodyCenter(initialPosition, CatClip::idle, canonicalRestYaw, pixelsPerUnit);
    position = aligned;
    targetPosition = aligned;
    lastFootScalePPU = pixelsPerUnit;
    prevGroundPos = screenPosToGroundRig(aligned);
}

// MARK: - External Event Inputs

void CatStateMachine::updatePointer(Point pointer, double pixelsPerUnit) {
    pointerPosition = pointer;
    this->pixelsPerUnit = pixelsPerUnit;
}

void CatStateMachine::updatePointerTarget(Point newTarget) {
    updatePointer(newTarget, pixelsPerUnit);
}

void CatStateMachine::rebaseScreen(Point anchor, double oldToNewScale) {
    auto rebase = [&](Point& p) {
        p.x = anchor.x + (p.x - anchor.x) * oldToNewScale;
        p.y = anchor.y + (p.y - anchor.y) * oldToNewScale;
    };
    rebase(position);
    rebase(targetPosition);
    rebase(pointerPosition);
    rebase(previousPointerPosition);
    if (yarnTarget) rebase(*yarnTarget);
    rebase(restAnchorPointer);
    rebase(perchAnchorPointer);
    rebase(leftDownPointer);
    // Ground pins and gesture history belong to the previous coordinate system.
    prevGroundPos = screenPosToGroundRig(position);
    resetFootTrackers();
    motionSamples.clear();
}

bool CatStateMachine::handleLeftClick(Point point) {
    pointerPosition = point;
    return handleLeftClick();
}

bool CatStateMachine::handleLeftClick() {
    if (blocksMouseButtons()) return false;
    isLeftMouseDown = true;
    leftDownPointer = pointerPosition;
    isDragging = false;
    triggerClickAction(CatClip::leftPaw, 0.72f);
    return true;
}

void CatStateMachine::handleLeftDrag(Point point) {
    pointerPosition = point;
    if (blocksMouseButtons()) return;
    idleDuration = 0;
    isDrowsySitting = false;
    isFascinatedTracking = false;
    isPouncing = false;
    pendingClick.reset();
    perchState = PerchState{PerchKind::none, 0.0};

    if (!isLeftMouseDown) {
        isLeftMouseDown = true;
        leftDownPointer = point;
    }

    const double dragDist = std::hypot(point.x - leftDownPointer.x, point.y - leftDownPointer.y);
    if (!isDragging && dragDist >= 6.0) {
        isDragging = true;
        activeOneShot.reset();
        stopRollImmediately();
        switchClip(CatClip::drag, 0.06);
    }
}

void CatStateMachine::handleLeftUp() {
    isLeftMouseDown = false;
    if (isDragging) {
        isDragging = false;
        dragSpeed = 0;
        perchState = PerchState{PerchKind::none, 0.0};
        if (currentClip == CatClip::drag) {
            switchClip(CatClip::idle);
        }
    }
}

void CatStateMachine::handleRightClick() {
    triggerClickAction(CatClip::rightPaw, 0.88f);
}

void CatStateMachine::handleMiddleClick() {
    triggerClickAction(CatClip::bothPaws, 1.0f);
}

void CatStateMachine::handleScroll(double deltaX, double deltaY, bool isPrecise, bool isMomentum) {
    if (!config.reactToScroll || blocksInteraction()) return;
    if (isDragging || oneShotIs(CatClip::meow)) return;
    const double primary = std::abs(deltaY) >= std::abs(deltaX) ? deltaY : deltaX;
    const double mag = std::abs(primary);
    if (!(mag > (isPrecise ? 0.45 : 0.08))) return;
    if (pendingClick) return;
    if (activeOneShot && isPawStrike(*activeOneShot)) {
        // Ignore accidental early wheel taps; accept only the last input near release.
        if (!isMomentum && clipTime >= duration(currentClip) * 0.58) {
            afterStrikeScroll = primary > 0 ? 1 : -1;
        }
        return;
    }

    idleDuration = 0;
    isDrowsySitting = false;
    isFascinatedTracking = false;
    isPouncing = false;
    perchState = PerchState{PerchKind::none, 0.0};

    if (!isMomentum) {
        if (primary > 0) {
            targetYaw = 0.0;
        } else {
            targetYaw = (yaw >= 0) ? 1.12 : -1.12;
        }
    }

    startRoll(primary > 0 ? 1 : -1);

    if (scrollSoundCooldown <= 0 && !isMomentum) {
        pendingCues.push_back(cue(CatSoundCue::rollWhoosh));
        scrollSoundCooldown = 0.55;
    }
}

void CatStateMachine::handleVolumeChange(float volume, bool muted) {
    if (!config.reactToVolume || blocksInteraction()) return;
    idleDuration = 0;
    isDrowsySitting = false;
    isFascinatedTracking = false;
    isPouncing = false;
    pendingClick.reset();
    if (volumeMeowCooldown <= 0) {
        stopRollImmediately();
        if (std::abs(shortestAngleDelta(yaw, 0.0)) > 1.7) {
            targetYaw = yaw >= 0 ? 0.45 : -0.45;
        }
        triggerOneShot(CatClip::meow, true);
        const float clamped = std::min(std::max(volume, 0.0f), 1.0f);
        const float pitch = muted ? 0.76f : (0.82f + clamped * 0.46f);
        pendingCues.push_back(cue(CatSoundCue::meow, double(pitch)));
        volumeMeowCooldown = 0.36;
    }
}

void CatStateMachine::setSystemBusy(bool busy) {
    isSystemBusy = busy;
}

void CatStateMachine::triggerManualClip(CatClip clip) {
    const bool wasSitting = (currentClip == CatClip::sit);
    const double priorDrowsyFactor = wasSitting ? drowsySitFactor : 0.0;
    idleDuration = 0;
    isDrowsySitting = false;
    drowsySitFactor = 0.0;
    isDragging = false;
    isFascinatedTracking = false;
    isPouncing = false;
    pendingClick.reset();
    stopRollImmediately();
    switch (clip) {
    case CatClip::meow:
        triggerOneShot(CatClip::meow, true);
        pendingCues.push_back(cue(CatSoundCue::meow, 1.05));
        break;
    case CatClip::purrAndTurn:
        triggerOneShot(CatClip::purrAndTurn, true);
        pendingCues.push_back(cue(CatSoundCue::purr));
        break;
    case CatClip::spinAndFall:
        triggerOneShot(CatClip::spinAndFall, true);
        pendingCues.push_back(cue(CatSoundCue::spinDizzy));
        break;
    case CatClip::leftPaw:
        triggerOneShot(CatClip::leftPaw, true, 0.035);
        pendingCues.push_back(cue(CatSoundCue::pawTap, 0.75));
        break;
    case CatClip::rightPaw:
        triggerOneShot(CatClip::rightPaw, true, 0.035);
        pendingCues.push_back(cue(CatSoundCue::pawTap, 0.85));
        break;
    case CatClip::bothPaws:
        triggerOneShot(CatClip::bothPaws, true, 0.035);
        pendingCues.push_back(cue(CatSoundCue::pawTap, 1.0));
        break;
    case CatClip::stretch:
        triggerOneShot(CatClip::stretch, true);
        pendingCues.push_back(cue(CatSoundCue::wakeStretch));
        break;
    case CatClip::roll:
        startRoll(1);
        pendingCues.push_back(cue(CatSoundCue::rollWhoosh));
        break;
    case CatClip::lieDown:
        enterLieDown(wasSitting, priorDrowsyFactor);
        break;
    case CatClip::sleep:
        activeOneShot.reset();
        perchState = PerchState{PerchKind::settled, 0.0};
        idleDuration = 5.0;
        restAnchorPointer = pointerPosition;
        switchClip(CatClip::sleep);
        break;
    case CatClip::loading:
        activeOneShot.reset();
        switchClip(CatClip::loading);
        break;
    case CatClip::drag:
        isDragging = true;
        activeOneShot.reset();
        switchClip(CatClip::drag);
        break;
    default:
        if (loops(clip)) activeOneShot.reset();
        else activeOneShot = clip;
        switchClip(clip);
        break;
    }
}

void CatStateMachine::setYarnTarget(std::optional<Point> center, bool held) {
    const bool switching = center.has_value() != yarnTarget.has_value();
    yarnTarget = center;
    yarnHeld = held;
    if (!switching) return;

    triggerManualClip(CatClip::idle);
    pendingCues.clear();
    motionSamples.clear();
    previousPointerPosition = pointerPosition;
    perchState = {};
    smoothedPointerSpeed = currentChaseSpeed = runMomentumHold = 0;
    isRunningMode = isLeftMouseDown = false;
    prevGroundPos.reset();
    resetFootTrackers();
}

CatFrameSnapshot CatStateMachine::tickYarn(double dt) {
    // Approach the seated body center, not the moving ball between the paws.
    const Point offset = CatProjection::screenOffsetFromCenter({0, 7, 34}, 0, pixelsPerUnit);
    targetPosition = {yarnTarget->x - offset.x, yarnTarget->y - offset.y};
    const double dx = targetPosition.x - position.x, dy = targetPosition.y - position.y;
    const double distance = std::hypot(dx, dy);
    const double step = std::min(distance, clampRange(distance * 12, 90, 1150) * dt);
    if (step == distance) position = targetPosition;
    else {
        position.x += dx * step / distance;
        position.y += dy * step / distance;
    }
    targetYaw = distance > 24 ? std::atan2(dx, -dy) : 0;
    yaw = wrapAngle(yaw + shortestAngleDelta(yaw, targetYaw) * (1 - std::exp(-16 * dt)));
    const CatClip next = distance > step ? CatClip::run : (yarnHeld ? CatClip::idle : CatClip::sit);
    if (next != currentClip) switchClip(next, next == CatClip::sit ? .25 : .10);
    clipTime += dt * (next == CatClip::run ? 1.55 : 1.0);
    const double progress = std::fmod(clipTime / duration(next), 1.0);
    CatPose pose = CatAnimations::evaluate(next, progress, yaw, clock);
    const double travel = next == CatClip::sit ? CatAnimations::applyYarnPlay(pose, clipTime) : 0;
    return {position, yaw, next, progress, blendPose(pose, dt), {}, travel * CatProjection::rigScale(pixelsPerUnit)};
}

// MARK: - Per-Frame Tick

CatFrameSnapshot CatStateMachine::tick(double rawDt) {
    const double dt = std::min(std::max(rawDt, 1.0 / 240.0), 0.05);
    // Timers advance in every active mode, including yarn play.
    clock += dt;
    shakeCooldown = std::max(0.0, shakeCooldown - dt);
    volumeMeowCooldown = std::max(0.0, volumeMeowCooldown - dt);
    scrollSoundCooldown = std::max(0.0, scrollSoundCooldown - dt);
    runMomentumHold = std::max(0.0, runMomentumHold - dt);
    standUpAnticTimer = std::max(0.0, standUpAnticTimer - dt);
    if (yarnTarget) return tickYarn(dt);

    // 1. Measure RAW pointer displacement & velocity
    const double rawDx = pointerPosition.x - previousPointerPosition.x;
    const double rawDy = pointerPosition.y - previousPointerPosition.y;
    const double rawStepDist = std::hypot(rawDx, rawDy);
    const double rawPointerSpeed = rawStepDist / dt;
    previousPointerPosition = pointerPosition;

    // Measure drift from the last chase target, not the previous frame. Tiny
    // reversals can have high speeds; slow, deliberate travel still adds up.
    const bool isRestingAsleep = currentClip == CatClip::sleep || oneShotIs(CatClip::lieDown);
    const auto restDrift = [&] { return std::hypot(pointerPosition.x - restAnchorPointer.x, pointerPosition.y - restAnchorPointer.y); };
    const bool suppressedBySleepDeadzone = isRestingAsleep && restDrift() < 8.5;

    const bool isRestingSitting = (currentClip == CatClip::sit) && !activeOneShot && !isDragging && rollStage == RollStage::inactive;
    const double perchDrift = std::hypot(pointerPosition.x - perchAnchorPointer.x, pointerPosition.y - perchAnchorPointer.y);
    const bool nearPerch = perchDrift <= gazeRadius;
    const bool suppressedBySitDeadzone = isRestingSitting && nearPerch;
    const bool freeToWatch = !isRestingAsleep && !activeOneShot && !pendingClick && !isDragging &&
        !isFascinatedTracking && !isPouncing && rollStage == RollStage::inactive;
    const bool gazeOnly = freeToWatch && nearPerch && !perchIs(PerchKind::none);
    const auto jitterCenter = freeToWatch && perchIs(PerchKind::none) ? recentJitterCenter() : std::nullopt;
    const bool quiet = suppressedBySleepDeadzone || suppressedBySitDeadzone || gazeOnly || jitterCenter.has_value();
    const double effectivePointerSpeed = quiet ? 0.0 : rawPointerSpeed;

    const double velRate = effectivePointerSpeed > smoothedPointerSpeed ? 22.0 : 8.5;
    smoothedPointerSpeed += (effectivePointerSpeed - smoothedPointerSpeed) * (1.0 - std::exp(-velRate * dt));
    if (smoothedPointerSpeed < 2.0) smoothedPointerSpeed = 0;

    // 2. Oscillation / teasing / shake detection on raw pointer history
    if (!isDragging && !pendingClick && !blocksInteraction() && !oneShotIs(CatClip::purrAndTurn) &&
        !suppressedBySleepDeadzone && rollStage == RollStage::inactive) {
        recordMotionSample(pointerPosition, rawPointerSpeed);
        analyzeOscillationAndShake(dt, rawPointerSpeed);
    } else {
        motionSamples.clear();
        if (suppressedBySleepDeadzone) {
            isFascinatedTracking = false;
        }
    }

    // 3. Handle Sleep wake-up (gentle nudge-and-stop 8.5..26pt -> full open-eyes + deep stretch; >26pt -> immediate chase!)
    if (isRestingAsleep && !suppressedBySleepDeadzone) {
        idleDuration = 0;
        isDrowsySitting = false;
        perchState = PerchState{PerchKind::none, 0.0};
        if (restDrift() > 26.0) {
            // Cursor moved far away: skip lazy stretch and jump directly into pursuit!
            activeOneShot.reset();
            isRunningMode = smoothedPointerSpeed > 320.0 || restDrift() > 65.0;
            runMomentumHold = isRunningMode ? 0.22 : 0.0;
            switchClip(isRunningMode ? CatClip::run : CatClip::walk, 0.06);
        } else {
            // Gentle small nudge-and-stop: wake in place -> blissful play-bow stretch!
            triggerOneShot(CatClip::wakeUp, true, 0.08);
            pendingCues.push_back(cue(CatSoundCue::wakeStretch));
        }
    }

    // Rubs stay planted through their full one-shot; stretches break away when the cursor leaves.
    const bool stretching = oneShotIs(CatClip::wakeUp) || oneShotIs(CatClip::stretch);
    if (stretching && restDrift() > 32.0) {
        activeOneShot.reset();
        perchState = PerchState{PerchKind::none, 0.0};
        isRunningMode = smoothedPointerSpeed > 320.0 || restDrift() > 68.0;
        runMomentumHold = isRunningMode ? 0.20 : 0.0;
        switchClip(isRunningMode ? CatClip::run : CatClip::walk, 0.07);
    }

    // 4. Stand up when the pointer leaves the seated cat's reach.
    if (isRestingSitting && !nearPerch) {
        idleDuration = 0;
        isDrowsySitting = false;
        perchState = PerchState{PerchKind::none, 0.0};
        standUpAnticTimer = 0.16;
        if (rawPointerSpeed > 340.0) {
            isRunningMode = true;
            runMomentumHold = 0.20;
            switchClip(CatClip::run, 0.06);
        } else if (perchDrift >= 12.0 || rawPointerSpeed > 40.0) {
            switchClip(CatClip::walk, 0.07);
        } else {
            // A gentle nudge: stand alertly before deciding whether to walk.
            switchClip(CatClip::idle, 0.06);
        }
    }

    // 5. Advance the scroll roll and landing.
    const bool isRollActive = (rollStage != RollStage::inactive);
    if (isRollActive) {
        advanceScrollRoll(dt);
    }
    const bool isRollingNow = (rollStage != RollStage::inactive);

    // 6. Determine movement intent & perch state
    const bool isPointerActivelyMoving = !quiet && (rawPointerSpeed > 22.0 || smoothedPointerSpeed > 24.0 || rawStepDist > 1.5 ||
        (freeToWatch && !nearPerch));
    if (isPointerActivelyMoving && !oneShotIs(CatClip::wakeUp) && !isFascinatedTracking) {
        perchState = PerchState{PerchKind::none, 0.0};
        idleDuration = 0;
        isDrowsySitting = false;
    }
    if (!gazeOnly) perchAnchorPointer = jitterCenter.value_or(pointerPosition);
    // Keep watching a moving target without repeatedly sitting and standing.
    if (gazeOnly && currentClip == CatClip::idle && perchDrift > 2.5 && rawStepDist > 0) idleDuration = 0;

    // Keep foot world-coordinates coherent if render scale changed
    if (std::abs(pixelsPerUnit - lastFootScalePPU) > 0.1) {
        resetFootTrackers();
        lastFootScalePPU = pixelsPerUnit;
    }

    // 7. Compute desired yaw & body position across modes:
    //    (a) Fascinated Head-Tracking (planted in place, head swivels tracking dot!)
    //    (b) Pending Far-Click Lunge (high-speed dash to dot, firing slap on arrival!)
    //    (c) Ground-Plane 3D Orbit to Canonical Perch (`Z` + `G()` from `controller.js`)
    //    (d) Normal velocity-clamped elastic chase / action-pinned click & drag
    const double prevYaw = yaw;
    const GroundCoord prevGround = prevGroundPos ? *prevGroundPos : screenPosToGroundRig(position);
    const double scaleFactor = pixelsPerUnit / 34.0;
    const bool activeClickPin = isDragging || (activeOneShot && isPawStrike(*activeOneShot));
    bool useCriticallyDampedYaw = false;

    if ((activeOneShot && isPlantedAction(*activeOneShot)) || suppressedBySitDeadzone) {
        // Keep the desktop anchor fixed; the clip supplies its own motion.
        targetPosition = position;
        targetYaw = yaw;
        currentChaseSpeed = 0;
    } else if (pendingClick) {
        // Sprint straight toward the dot to execute the click right on top of it (`e3_farclick`)!
        const PendingClick pending = *pendingClick;
        const Point clickAnchorCenter = computeAlignedBodyCenter(pointerPosition, pending.clip, yaw, pixelsPerUnit);
        const double dx = clickAnchorCenter.x - position.x;
        const double dy = clickAnchorCenter.y - position.y;
        const double dist = std::hypot(dx, dy);
        if (dist > 2.0) {
            targetYaw = std::atan2(dx, -dy);
        }
        const double lungeSpeed = std::max(920.0, std::min(1650.0, dist * 16.0));
        const double step = std::min(dist, lungeSpeed * dt);
        if (dist > 0.1) {
            position = Point{position.x + (dx / dist) * step, position.y + (dy / dist) * step};
        }
        targetPosition = clickAnchorCenter;
        const double remaining=std::hypot(clickAnchorCenter.x-position.x,clickAnchorCenter.y-position.y);
        if(remaining<=22.0){
            pendingClick.reset();
            position=clickAnchorCenter;
            triggerOneShot(pending.clip,true,0.03);
            pendingCues.push_back(cue(CatSoundCue::pawTap,double(pending.tapIntensity)));
        }else{
            pendingClick=PendingClick{pending.clip,pending.tapIntensity};
            isRunningMode=true;
            if(currentClip!=CatClip::run)switchClip(CatClip::run,0.05);
        }
    } else if (isFascinatedTracking) {
        // Planted in place! Brake body velocity smoothly to 0 and swivel HEAD to track cursor!
        currentChaseSpeed *= std::exp(-22.0 * dt);
        targetPosition = position;
        const double toCursorX = pointerPosition.x - position.x;
        const double toCursorY = pointerPosition.y - position.y;
        const double toCursorDist = std::hypot(toCursorX, toCursorY);
        if (toCursorDist > 6.0) {
            const double cursorBearing = std::atan2(toCursorX, -toCursorY);
            const double relYaw = shortestAngleDelta(yaw, cursorBearing);
            const double clampedHead = clampRange(relYaw, -0.95, 0.95);
            fascinatedHeadYaw += (clampedHead - fascinatedHeadYaw) * (1.0 - std::exp(-24.0 * dt));
            const double desiredRoll = clampRange(-relYaw * 0.14, -0.14, 0.14);
            fascinatedHeadRoll += (desiredRoll - fascinatedHeadRoll) * (1.0 - std::exp(-18.0 * dt));
            // Gentle body yaw assist only if cursor swings behind our neck limits
            if (std::abs(relYaw) > 1.12) {
                targetYaw = wrapAngle(yaw + (relYaw > 0 ? 0.35 : -0.35));
            } else {
                targetYaw = yaw;
            }
        }
    } else if (perchIs(PerchKind::walkingToPerch) && !activeClickPin && !isRollingNow && !activeOneShot) {
        // Exact `controller.js` `Z` + `G()` ground-plane orbit around cursor dot.
        fascinatedHeadYaw *= std::exp(-14.0 * dt);
        fascinatedHeadRoll *= std::exp(-14.0 * dt);
        currentChaseSpeed = 0;
        useCriticallyDampedYaw = true;

        const double orbitAngularSpeed = 132.0 / CatRigSpec::pawReachRigUnits;
        const double rem = shortestAngleDelta(orbitDesiredYaw, canonicalRestYaw);
        const double maxStep = orbitAngularSpeed * dt;
        if (std::abs(rem) <= maxStep) {
            orbitDesiredYaw = canonicalRestYaw;
        } else {
            orbitDesiredYaw = wrapAngle(orbitDesiredYaw + (rem >= 0 ? maxStep : -maxStep));
        }
        targetYaw = orbitDesiredYaw;

        // Advance yaw using the exact critically damped spring (`turn = 21, turnMax = 17`)
        advanceYawCriticallyDamped(targetYaw, dt);

        const GroundCoord ptrG = pointerToGroundRig(perchAnchorPointer);
        const GroundCoord curG = screenPosToGroundRig(position);
        const double goalX = ptrG.x - CatRigSpec::pawReachRigUnits * std::sin(yaw);
        const double goalZ = ptrG.z - CatRigSpec::pawReachRigUnits * std::cos(yaw);
        const double dx = goalX - curG.x;
        const double dz = goalZ - curG.z;
        const double dist = std::hypot(dx, dz);
        const double moveFrac = dist > 1e-6 ? std::min(1.0, (700.0 * dt) / dist) : 1.0;
        const double nextX = curG.x + dx * moveFrac;
        const double nextZ = curG.z + dz * moveFrac;
        position = groundRigToScreenPos(nextX, nextZ);

        const Point perchPos = canonicalPerchCenter(perchAnchorPointer);
        targetPosition = perchPos;
        const double yawErr = std::abs(shortestAngleDelta(yaw, canonicalRestYaw));
        const double perchDist = std::hypot(perchPos.x - position.x, perchPos.y - position.y);
        if (yawErr < 0.035 && perchDist < 2.2) {
            perchState = PerchState{PerchKind::settled, 0.0};
            targetYaw = canonicalRestYaw;
            orbitDesiredYaw = canonicalRestYaw;
        }
    } else {
        // Decay any leftover head-track offsets smoothly back to 0
        fascinatedHeadYaw *= std::exp(-14.0 * dt);
        fascinatedHeadRoll *= std::exp(-14.0 * dt);

        // Face the target on the ground plane. A one-frame mouse reversal
        // must not flip the paw offset to the other side of the pointer.
        if (!suppressedBySleepDeadzone && !suppressedBySitDeadzone && !oneShotIs(CatClip::wakeUp)) {
            if (perchIs(PerchKind::settled)) {
                targetYaw = canonicalRestYaw;
            } else {
                const GroundCoord ptrG = pointerToGroundRig(perchAnchorPointer);
                const GroundCoord curG = screenPosToGroundRig(position);
                const double toPtrX = ptrG.x - curG.x;
                const double toPtrZ = ptrG.z - curG.z;
                if (std::hypot(toPtrX, toPtrZ) > CatRigSpec::pawReachRigUnits * 0.45 && !isRollingNow) {
                    targetYaw = std::atan2(toPtrX, toPtrZ);
                }
            }
            if (!activeClickPin && !isRollingNow && !activeOneShot) {
                advanceYawCriticallyDamped(targetYaw, dt);
                useCriticallyDampedYaw = true;
            }
        }

        // Always align anchor to CURRENT `yaw` (never jump directly to `canonicalRestYaw`)
        targetPosition = computeAlignedBodyCenter(perchAnchorPointer, currentClip, yaw, pixelsPerUnit);

        // Freeze body position during sleep deadzone or in-place wake-up stretch
        if (!suppressedBySleepDeadzone && !oneShotIs(CatClip::wakeUp)) {
            const double bodyDx = targetPosition.x - position.x;
            const double bodyDy = targetPosition.y - position.y;
            const double bodyDist = std::hypot(bodyDx, bodyDy);

            if (isDragging || (activeClickPin && bodyDist <= 42.0)) {
                // Pin a nearby strike or a held object, not a cursor that left mid-swat.
                const double alpha = 1.0 - std::exp(-42.0 * dt);
                if (bodyDist < 0.2) {
                    position = targetPosition;
                } else {
                    position = Point{position.x + bodyDx * alpha, position.y + bodyDy * alpha};
                }
                currentChaseSpeed = 0;
            } else if (bodyDist < 0.35) {
                position = targetPosition;
                currentChaseSpeed = 0;
                if (isPouncing) isPouncing = false;
            } else {
                // Velocity-clamped elastic chase physics (genuinely runs across screen to catch up!)
                double maxSpeed;
                if (isPouncing) {
                    maxSpeed = 1080.0 * scaleFactor;
                } else if (isRunningMode) {
                    maxSpeed = std::max(950.0, std::min(1400.0, 700.0 + bodyDist * 2.6)) * scaleFactor;
                } else {
                    maxSpeed = std::max(230.0, std::min(370.0, 150.0 + bodyDist * 4.5)) * scaleFactor;
                }
                const double arrivalGain = (isRunningMode || isPouncing) ? 11.5 : 10.5;
                const double desiredSpeed = std::min(maxSpeed, bodyDist * arrivalGain);
                const double accelRate = desiredSpeed > currentChaseSpeed ? ((isRunningMode || isPouncing) ? 24.0 : 18.0) : 22.0;
                currentChaseSpeed += (desiredSpeed - currentChaseSpeed) * (1.0 - std::exp(-accelRate * dt));
                const double step = std::min(bodyDist, currentChaseSpeed * dt);
                position = Point{position.x + (bodyDx / bodyDist) * step, position.y + (bodyDy / bodyDist) * step};
                if (isPouncing && (bodyDist - step) < 12.0) {
                    isPouncing = false;
                }
            }
        }
    }

    // Smooth 360-degree yaw tracking (skip when critically damped orbit already integrated yaw)
    if (!useCriticallyDampedYaw) {
        const double yawDelta = shortestAngleDelta(yaw, targetYaw);
        const double yawRateGain = isDragging ? 13.0 : (isFascinatedTracking ? 4.5 : 15.0);
        yaw = wrapAngle(yaw + yawDelta * (1.0 - std::exp(-yawRateGain * dt)));
        yawVelocity = shortestAngleDelta(prevYaw, yaw) / dt;
    }
    const double instantYawRate = shortestAngleDelta(prevYaw, yaw) / dt;

    // Measure 3D ground-plane velocity for foot-pinning & body-inertia follow-through
    const GroundCoord curGround = screenPosToGroundRig(position);
    const double gxVel = (curGround.x - prevGround.x) / dt;
    const double gzVel = (curGround.z - prevGround.z) / dt;
    // Guard against discontinuous teleport jumps
    if (std::hypot(curGround.x - prevGround.x, curGround.z - prevGround.z) > 180.0) {
        resetFootTrackers();
        groundVelocity = GroundCoord{0.0, 0.0};
    } else {
        groundVelocity = GroundCoord{gxVel, gzVel};
    }
    prevGroundPos = curGround;
    const double cYaw = std::cos(yaw), sYaw = std::sin(yaw);
    const double fwdVel = groundVelocity.x * sYaw + groundVelocity.z * cYaw;
    const double latVel = groundVelocity.x * cYaw - groundVelocity.z * sYaw;
    const double instSpeed = std::hypot(fwdVel, 0.45 * latVel);
    smoothedGroundSpeed += (instSpeed - smoothedGroundSpeed) * (1.0 - std::exp(-dt / 0.045));

    // 8. Recompute body distance & locomotion / perch / idle state arbitration
    const double bodyDistAfterStep = std::hypot(targetPosition.x - position.x, targetPosition.y - position.y);
    const bool isChasing = !suppressedBySleepDeadzone && !suppressedBySitDeadzone && !isFascinatedTracking && !perchIs(PerchKind::walkingToPerch) && (
        isPointerActivelyMoving || bodyDistAfterStep > 4.2 || isPouncing
    );

    if (isDragging) {
        dragSpeed += (rawPointerSpeed - dragSpeed) * (1.0 - std::exp(-14.0 * dt));
    }

    // Walk vs Run hysteresis
    if (isChasing && !isDragging && !isRollingNow && !perchIs(PerchKind::walkingToPerch)) {
        if (isPouncing) {
            isRunningMode = true;
        } else if (!isRunningMode && (smoothedPointerSpeed >= 340.0 || bodyDistAfterStep >= 48.0)) {
            isRunningMode = true;
            runMomentumHold = 0.22;
        } else if (isRunningMode && smoothedPointerSpeed < 185.0 && bodyDistAfterStep < 18.0 && runMomentumHold <= 0) {
            isRunningMode = false;
        }
    } else if (!isChasing && !isPouncing) {
        if (runMomentumHold <= 0) {
            isRunningMode = false;
        }
    }

    // Motion-to-Still Perch state machine (`dwell` -> `walkingToPerch` -> `settled`)
    // Count quiet time during the turn too, but only sit once the paws are settled.
    if (!isChasing && !isDragging && !isRollingNow && !isFascinatedTracking && !pendingClick && !activeOneShot && !isRestingAsleep) {
        idleDuration += dt;
        switch (perchState.kind) {
        case PerchKind::none: {
            const Point perchPos = canonicalPerchCenter(perchAnchorPointer);
            const double distToPerch = std::hypot(perchPos.x - position.x, perchPos.y - position.y);
            const double yawErr = std::abs(shortestAngleDelta(yaw, canonicalRestYaw));
            if (distToPerch < 4.5 && yawErr < 0.16) {
                // Already facing the canonical upper-right perch: settle directly without unnecessary walk-around
                perchState = PerchState{PerchKind::settled, 0.0};
                targetYaw = canonicalRestYaw;
                orbitDesiredYaw = canonicalRestYaw;
            } else {
                perchState = PerchState{PerchKind::dwell, 0.0};
            }
            break;
        }
        case PerchKind::dwell: {
            const double next = perchState.elapsed + dt;
            if (next >= 0.22) {
                perchState = PerchState{PerchKind::walkingToPerch, 0.0};
                orbitDesiredYaw = yaw;
                yawVelocity = 0;
            } else {
                perchState = PerchState{PerchKind::dwell, next};
            }
            break;
        }
        case PerchKind::walkingToPerch:
        case PerchKind::settled:
            break;
        }
    } else if (isRestingAsleep && perchIs(PerchKind::settled)) {
        idleDuration += dt;
    }

    // Playback speed scaling
    double playbackRate;
    switch (currentClip) {
    case CatClip::walk:
        if (perchIs(PerchKind::walkingToPerch)) {
            playbackRate = 1.0;
        } else {
            playbackRate = clampRange(std::max(smoothedPointerSpeed, currentChaseSpeed) / 210.0, 0.75, 1.55);
        }
        break;
    case CatClip::run:
        playbackRate = clampRange(std::max(smoothedPointerSpeed, currentChaseSpeed) / 520.0, 1.10, 2.15);
        break;
    case CatClip::drag:
        playbackRate = rawStepDist > 0.35 ? clampRange(dragSpeed / 260.0, 0.75, 2.0) : 0.18;
        break;
    default:
        playbackRate = isPawStrike(currentClip) ? duration(currentClip) / strikeDuration(currentClip) : 1.0;
        break;
    }

    clipTime += dt * playbackRate;

    // Priority arbitration: Drag > PendingClick > One-Shot > Scroll Roll > Fascinated Watch > Perch Walk > Busy > Locomotion/Idle
    if (isDragging) {
        if (currentClip != CatClip::drag) switchClip(CatClip::drag);
    } else if (pendingClick) {
        if (currentClip != CatClip::run) switchClip(CatClip::run, 0.05);
    } else if (activeOneShot) {
        const CatClip oneShot = *activeOneShot;
        if (clipTime >= duration(oneShot)) {
            activeOneShot.reset();
            if (afterStrikeScroll && config.reactToScroll) {
                handleScroll(0, afterStrikeScroll);
            } else if (oneShot == CatClip::lieDown) {
                restAnchorPointer = pointerPosition;
                switchClip(CatClip::sleep);
            } else if (oneShot == CatClip::wakeUp) {
                perchState = PerchState{PerchKind::none, 0.0};
                selectLocomotionOrIdleClip(isChasing);
            } else {
                selectLocomotionOrIdleClip(isChasing);
            }
        }
    } else if (isRollingNow) {
        if (currentClip != CatClip::roll) switchClip(CatClip::roll);
    } else if (isFascinatedTracking) {
        if (currentClip != CatClip::idle) switchClip(CatClip::idle, 0.07);
    } else if (perchIs(PerchKind::walkingToPerch)) {
        if (currentClip != CatClip::walk) switchClip(CatClip::walk, 0.14);
    } else if (isSystemBusy && !isChasing) {
        if (currentClip != CatClip::loading) switchClip(CatClip::loading, 0.30);
    } else {
        selectLocomotionOrIdleClip(isChasing);
    }

    // 9. Evaluate 3D pose & layer expressive micro-behaviors
    double progress;
    CatPose rawPose;
    if (currentClip == CatClip::roll && rollStage != RollStage::inactive) {
        const double tauVal = pi * 2.0;
        const double norm = std::fmod(rollAngle / tauVal, 1.0);
        progress = norm < 0 ? norm + 1.0 : norm;
        rawPose = CatAnimations::evaluateRoll(rollAngle, rollCurl, rollLandingBounce);
    } else if (perchIs(PerchKind::walkingToPerch) && currentClip == CatClip::walk) {
        // Exact `controller.js` `Z` behavior: calm upright idle body + procedural paw-by-paw stepping (`X()`)!
        progress = clipTime / std::max(0.01, duration(CatClip::idle));
        rawPose = CatAnimations::evaluate(CatClip::idle, progress, yaw, clock);
    } else {
        progress = clipTime / std::max(0.01, duration(currentClip));
        rawPose = CatAnimations::evaluate(currentClip, progress, yaw, clock);
    }

    // Layer 1: Smooth drowsy half-lidded Sit expression and seamless eyelid carry-over into Lie down
    if (currentClip == CatClip::sit && drowsySitFactor > 0.001) {
        const double maxOpen = 1.0 - 0.58 * drowsySitFactor;
        rawPose.eyes.open = std::min(rawPose.eyes.open, maxOpen);
        rawPose.head.pitch += 4.0 * deg * drowsySitFactor;
    } else if (currentClip == CatClip::lieDown && lieDownEyeCap) {
        rawPose.eyes.open = std::min(rawPose.eyes.open, *lieDownEyeCap);
    }

    // Layer 2: Sit -> Stand-up spring anticipation
    if (standUpAnticTimer > 0 && (currentClip == CatClip::idle || currentClip == CatClip::walk) && !perchIs(PerchKind::walkingToPerch)) {
        const double w = std::sin((standUpAnticTimer / 0.16) * pi);
        const CatPose antic = CatAnimations::evaluateSitStandUpAnticipation(w);
        rawPose = CatAnimations::blend(rawPose, antic, w * 0.78);
    }

    // Layer 3: Fascinated laser head-tracking (planted alert stance + lively swiveling head & gaze)
    if (std::abs(fascinatedHeadYaw) > 0.01 || isFascinatedTracking) {
        const double trackBlend = isFascinatedTracking ? 1.0 : std::min(1.0, std::abs(fascinatedHeadYaw) * 2.5);
        rawPose.head.yaw += fascinatedHeadYaw;
        rawPose.head.roll += fascinatedHeadRoll;
        rawPose.eyes.lookX = clampRange(rawPose.eyes.lookX + fascinatedHeadYaw * 1.1, -1.0, 1.0);
        if (isFascinatedTracking) {
            rawPose.chest.y -= 2.2 * trackBlend;
            rawPose.head.y -= 1.8 * trackBlend;
            rawPose.head.pitch += 3.5 * deg * trackBlend;
            rawPose.eyes.open = 1.0;
            rawPose.tail.side += 18.0 * deg * std::sin(clock * 6.5) * trackBlend;
            rawPose.tail.curlSide += 28.0 * deg * std::sin(clock * 6.5 - 0.8) * trackBlend;
        }
    }

    // Layer 4: Subtle banking lean into turns when sprinting
    const double targetBank = (currentClip == CatClip::run) ? clampRange(-instantYawRate * 0.028, -0.20, 0.20) : 0.0;
    runBankRoll += (targetBank - runBankRoll) * (1.0 - std::exp(-12.0 * dt));
    if (std::abs(runBankRoll) > 0.002) {
        rawPose.root.roll += runBankRoll;
    }

    CatPose finalPose = blendPose(rawPose, dt);

    // Layer 5: Subtle cursor gaze + tail turn follow-through (`MA()` in `controller.js`)
    applyGazeAndInertia(finalPose, dt, curGround, instantYawRate);

    // Layer 6: World-space IK foot-pinning & procedural step-by-step walking (`X()` in `controller.js`)
    applyFootPinning(finalPose, dt, curGround, groundVelocity, instantYawRate, isChasing);

    std::vector<CatSoundCue> emitted = std::move(pendingCues);
    pendingCues.clear();

    CatFrameSnapshot snapshot;
    snapshot.position = position;
    snapshot.yaw = yaw;
    snapshot.clip = currentClip;
    snapshot.progress = loops(currentClip)
        ? std::fmod(std::fmod(progress, 1.0) + 1.0, 1.0)
        : clampRange(progress, 0.0, 1.0);
    snapshot.pose = finalPose;
    snapshot.soundCues = std::move(emitted);
    return snapshot;
}

// MARK: - Helpers

CatPose CatStateMachine::blendPose(const CatPose& pose, double dt) {
    blendProgress = std::min(1.0, blendProgress + dt / std::max(0.02, activeBlendDuration));
    lastEvaluatedPose = CatAnimations::blend(previousPose, pose, smoothQuintic(blendProgress));
    return lastEvaluatedPose;
}

Point CatStateMachine::computeAlignedBodyCenter(Point pointer, CatClip clip, double yaw, double pixelsPerUnit) {
    const Vec3 anchor3D = CatProjection::pawContactAnchor(clip);
    const Point pawOffset = CatProjection::screenOffsetFromCenter(anchor3D, yaw, pixelsPerUnit);
    return Point{pointer.x - pawOffset.x, pointer.y - pawOffset.y};
}

Point CatStateMachine::canonicalPerchCenter(Point pointer) const {
    return computeAlignedBodyCenter(pointer, CatClip::idle, canonicalRestYaw, pixelsPerUnit);
}

void CatStateMachine::triggerClickAction(CatClip clip, float intensity) {
    if (blocksMouseButtons()) return;
    idleDuration = 0;
    isDrowsySitting = false;
    isFascinatedTracking = false;
    isPouncing = false;
    perchState = PerchState{PerchKind::none, 0.0};
    stopRollImmediately();

    const Point clickCenter = computeAlignedBodyCenter(pointerPosition, clip, yaw, pixelsPerUnit);
    const double dist = std::hypot(clickCenter.x - position.x, clickCenter.y - position.y);
    if (dist > 42.0) {
        // Far-away click (`e3_farclick`): dash straight to the dot and strike on arrival!
        activeOneShot.reset();
        pendingClick = PendingClick{clip, intensity};
        isRunningMode = true;
        switchClip(CatClip::run, 0.04);
    } else {
        // Immediate snappy slap (even from deep sleep — 20ms startle snap `d1_lc_sleep`!)
        pendingClick.reset();
        triggerOneShot(clip, true, 0.03);
        pendingCues.push_back(cue(CatSoundCue::pawTap, double(intensity)));
    }
}

void CatStateMachine::startRoll(int direction) {
    if (rollStage != RollStage::rolling) {
        // At rest or during landing we already know the exact completed turn.
        rollTargetTurn += direction;
        rollAngularVelocity = direction * 6.8;
    } else {
        const double remaining = direction * (rollTargetTurn * tau - rollAngle);
        if (remaining <= 0) {
            // Reversing: skip any queued landing and aim just beyond the current angle.
            do { rollTargetTurn += direction; }
            while (direction * (rollTargetTurn * tau - rollAngle) <= 0);
        } else if (remaining < 5.0) {
            // Under one turn: coalesce bursts but bridge a 200 ms gap at 24 rad/s.
            rollTargetTurn += direction;
        }
    }
    rollStage = RollStage::rolling;
    rollLandingBounce = 0.0;
    activeOneShot.reset();
    if (currentClip != CatClip::roll) switchClip(CatClip::roll, 0.08);
}

void CatStateMachine::advanceScrollRoll(double dt) {
    if (rollStage == RollStage::uncurling) {
        rollCurl = std::max(0.0, rollCurl - dt / 0.12);
        rollLandingBounce = 1.0 - rollCurl;
        if (rollCurl <= 0.001) stopRollImmediately();
        return;
    }

    rollCurl = std::min(1.0, rollCurl + dt / 0.10);
    // Limit speed by the remaining braking distance. Integrate in small steps so
    // a low frame rate or a direction change cannot overshoot the landing.
    constexpr double acceleration = 260.0, maxSpeed = 24.0;
    const double targetAngle = rollTargetTurn * tau;
    while (dt > 0.0) {
        const double step = std::min(dt, 1.0 / 240.0);
        dt -= step;
        const double remaining = targetAngle - rollAngle;
        const double speed = std::min(maxSpeed, std::sqrt(2 * acceleration * std::abs(remaining)));
        const double change = std::copysign(speed, remaining) - rollAngularVelocity;
        rollAngularVelocity += clampRange(change, -acceleration * step, acceleration * step);
        const double rotation = rollAngularVelocity * step;
        if (std::abs(remaining) < 1e-6 || (remaining * rotation > 0 && std::abs(rotation) >= std::abs(remaining))) {
            rollAngle = targetAngle;
            rollAngularVelocity = 0;
            rollStage = RollStage::uncurling;
            break;
        }
        rollAngle += rotation;
    }
}

void CatStateMachine::selectLocomotionOrIdleClip(bool isMoving) {
    if (isMoving) {
        isDrowsySitting = false;
        const CatClip desired = isRunningMode ? CatClip::run : CatClip::walk;
        if (currentClip != desired) {
            switchClip(desired);
        }
        return;
    }

    if (config.idleSleepEnabled && perchIs(PerchKind::settled)) {
        if (currentClip == CatClip::sleep) {
            isDrowsySitting = false;
            drowsySitFactor = 0.0;
            return;
        }
        if (idleDuration >= 2.15) {
            const bool wasSitting = (currentClip == CatClip::sit);
            const double priorDrowsyFactor = wasSitting ? drowsySitFactor : 0.0;
            isDrowsySitting = false;
            drowsySitFactor = 0.0;
            enterLieDown(wasSitting, priorDrowsyFactor);
            return;
        }
        if (idleDuration >= 1.20) {
            isDrowsySitting = idleDuration >= 1.80;
            drowsySitFactor = smoothstep(1.70, 2.05, idleDuration);
            if (currentClip != CatClip::sit) {
                switchClip(CatClip::sit, 0.34);
            }
            return;
        }
    }

    isDrowsySitting = false;
    drowsySitFactor = 0.0;
    if (currentClip != CatClip::idle) {
        switchClip(CatClip::idle);
    }
}

void CatStateMachine::enterLieDown(bool fromSitting, double drowsyFactor) {
    restAnchorPointer = pointerPosition;
    const double startProgress = fromSitting ? CatAnimations::lieDownSeatedProgress : 0.0;
    const std::optional<double> eyeCap = (fromSitting && drowsyFactor > 0.01)
        ? std::optional<double>(1.0 - 0.58 * drowsyFactor)
        : std::optional<double>();
    triggerOneShot(CatClip::lieDown, true, fromSitting ? 0.18 : 0.10, startProgress * duration(CatClip::lieDown));
    lieDownEyeCap = eyeCap;
}

void CatStateMachine::stopRollImmediately() {
    rollStage = RollStage::inactive;
    rollCurl = 0;
    rollAngle = 0;
    rollAngularVelocity = 0;
    rollLandingBounce = 0;
    rollTargetTurn = 0;
}

void CatStateMachine::triggerOneShot(CatClip clip, bool interruptible, double blendDuration, double initialClipTime) {
    if (!interruptible && activeOneShot) return;
    if (clip == CatClip::purrAndTurn || clip == CatClip::stretch) restAnchorPointer = pointerPosition;
    if (isPlantedAction(clip)) {
        isPouncing = false;
        motionSamples.clear();
        perchState = PerchState{PerchKind::none, 0.0};
    }
    activeOneShot = clip;
    switchClip(clip, blendDuration, initialClipTime);
}

void CatStateMachine::switchClip(CatClip newClip, double blendDuration, double initialClipTime) {
    afterStrikeScroll = 0;
    previousPose = lastEvaluatedPose;
    blendProgress = 0.0;
    activeBlendDuration = blendDuration;
    if (newClip != CatClip::sit) {
        drowsySitFactor = 0.0;
    }
    if (newClip != CatClip::lieDown) {
        lieDownEyeCap.reset();
    }
    currentClip = newClip;
    clipTime = initialClipTime;
}

// At the end of a chase, distinguish local reversals from slow travel.
// A straight path has the same length as its displacement, even at 1 px/frame.
std::optional<Point> CatStateMachine::recentJitterCenter() const {
    Point lo = pointerPosition, hi = pointerPosition, prev = pointerPosition;
    double path = 0;
    for (auto it = motionSamples.rbegin(); it != motionSamples.rend(); ++it) {
        const Point p = it->position;
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
        if (std::hypot(hi.x - lo.x, hi.y - lo.y) > 2.0 * gazeRadius) break;
        path += std::hypot(p.x - prev.x, p.y - prev.y);
        prev = p;
        if (clock - it->time >= 0.10) {
            const double net = std::hypot(pointerPosition.x - p.x, pointerPosition.y - p.y);
            if (path > 1.5 * net + 1.0) return Point{(lo.x + hi.x) * 0.5, (lo.y + hi.y) * 0.5};
            break;
        }
    }
    return std::nullopt;
}

void CatStateMachine::recordMotionSample(Point position, double speed) {
    // `position` is the caller-supplied sample point (mirrors Swift's shadowing parameter).
    motionSamples.push_back(MotionSample{clock, position, speed});
    const double cutoff = clock - 0.62;
    while (!motionSamples.empty() && motionSamples.front().time < cutoff) {
        motionSamples.erase(motionSamples.begin());
    }
}

// 3-tier back-and-forth oscillation analyzer:
// 1. Frantic high-speed shake -> `Spin and fall` (dizzy stars)
// 2. Tight gentle rub over cat -> `Purr and turn` (hearts & purring)
// 3. Wide medium-fast left-right teasing -> `Fascinated Head-Tracking` (pounces on stop!)
void CatStateMachine::analyzeOscillationAndShake(double dt, double rawPointerSpeed) {
    // Check exit condition first if already in fascinated head-tracking mode!
    if (isFascinatedTracking) {
        if (rawPointerSpeed < 48.0) {
            fascinatedStillTimer += dt;
        } else {
            fascinatedStillTimer = 0;
        }

        const double distToCursor = std::hypot(pointerPosition.x - position.x, pointerPosition.y - position.y);
        // Exit immediately into explosive pounce once cursor stops waving (or leaves far without reversing)!
        if (fascinatedStillTimer >= 0.085 || (distToCursor > 360.0 && fascinatedNoReverseTimer > 0.30)) {
            isFascinatedTracking = false;
            fascinatedStillTimer = 0;
            fascinatedNoReverseTimer = 0;
            motionSamples.clear();
            perchState = PerchState{PerchKind::none, 0.0};
            if (distToCursor >= 24.0) {
                isPouncing = true;
                isRunningMode = true;
                runMomentumHold = 0.28;
                switchClip(CatClip::run, 0.05);
            }
            return;
        }
    }

    if (motionSamples.size() < 6) return;

    int reversals = 0;
    double firstReversal = 0.0, lastReversal = 0.0;
    bool hasLastDir = false;
    double lastDirX = 0.0, lastDirY = 0.0;
    double totalPath = 0.0;
    Point lastStrokeStart = motionSamples[0].position;
    double minX = motionSamples[0].position.x;
    double maxX = minX;
    double minY = motionSamples[0].position.y;
    double maxY = minY;

    for (std::size_t i = 1; i < motionSamples.size(); ++i) {
        const MotionSample& prev = motionSamples[i - 1];
        const MotionSample& curr = motionSamples[i];
        const double cx = curr.position.x;
        const double cy = curr.position.y;
        minX = std::min(minX, cx);
        maxX = std::max(maxX, cx);
        minY = std::min(minY, cy);
        maxY = std::max(maxY, cy);

        const double segX = cx - prev.position.x;
        const double segY = cy - prev.position.y;
        totalPath += std::hypot(segX, segY);

        const double strokeX = cx - lastStrokeStart.x;
        const double strokeY = cy - lastStrokeStart.y;
        const double strokeLen = std::hypot(strokeX, strokeY);
        if (strokeLen >= 16.0) {
            const double dirX = strokeX / strokeLen;
            const double dirY = strokeY / strokeLen;
            if (hasLastDir) {
                const double dot = lastDirX * dirX + lastDirY * dirY;
                if (dot < -0.45) {
                    reversals += 1;
                    if (reversals == 1) {
                        firstReversal = curr.time;
                        // Measure the back-and-forth strokes, not the one-way
                        // approach to the spot where the user started rubbing.
                        minX = std::min(lastStrokeStart.x, cx);
                        maxX = std::max(lastStrokeStart.x, cx);
                        minY = std::min(lastStrokeStart.y, cy);
                        maxY = std::max(lastStrokeStart.y, cy);
                        totalPath = strokeLen;
                    }
                    lastReversal = curr.time;
                }
            }
            hasLastDir = true;
            lastDirX = dirX;
            lastDirY = dirY;
            lastStrokeStart = curr.position;
        }
    }

    if (isFascinatedTracking) {
        if (reversals >= 1) {
            fascinatedNoReverseTimer = 0;
        } else {
            fascinatedNoReverseTimer += dt;
        }
    }

    const double span = std::max(0.15, motionSamples.back().time - motionSamples.front().time);
    const double avgSpeed = totalPath / span;
    const double oscSpan = std::hypot(maxX - minX, maxY - minY);

    // Measure the pace between turns, excluding the quiet lead-in. A short,
    // fast shake must get a chance to become dizzy before a rub claims it.
    const double halfPeriod = reversals > 1 ? (lastReversal - firstReversal) / (reversals - 1) : span;
    constexpr double rubSpan = 163.0;
    const bool fastShake = oscSpan >= 95.0 && halfPeriod <= 0.115;
    const bool wideShake = oscSpan > rubSpan && halfPeriod <= 0.18;
    if (config.reactToShake && shakeCooldown <= 0 && reversals >= 4 && totalPath >= 320.0 &&
        (fastShake || wideShake)) {
        shakeCooldown = 2.2;
        isFascinatedTracking = false;
        isPouncing = false;
        stopRollImmediately();
        triggerOneShot(CatClip::spinAndFall, true);
        pendingCues.push_back(cue(CatSoundCue::spinDizzy));
        return;
    }

    // Slower rubs may have only three reversals in the 620 ms history.
    const bool rubbed = reversals >= 4 || (reversals == 3 && halfPeriod > 0.17);
    if (config.reactToShake && shakeCooldown <= 0 && !isFascinatedTracking &&
        rubbed && oscSpan <= rubSpan && totalPath >= 120.0 && avgSpeed >= 190.0) {
        shakeCooldown = 2.0;
        stopRollImmediately();
        triggerOneShot(CatClip::purrAndTurn, true);
        pendingCues.push_back(cue(CatSoundCue::purr));
        return;
    }

    // Tier 2: Wider medium-fast left-right teasing -> Planted Fascinated Head-Tracking (`sheet_G` row 1!)
    if (config.reactToShake && !isFascinatedTracking && shakeCooldown <= 0 && !activeOneShot &&
        reversals >= 2 && oscSpan > rubSpan && avgSpeed >= 360.0 && avgSpeed < 1450.0) {
        isFascinatedTracking = true;
        isPouncing = false;
        isRunningMode = false;
        perchState = PerchState{PerchKind::none, 0.0};
        idleDuration = 0;
        isDrowsySitting = false;
        fascinatedStillTimer = 0;
        fascinatedNoReverseTimer = 0;
        // Bias planted stance toward viewer-front 3/4 so both golden eyes clearly track left & right!
        if (std::abs(shortestAngleDelta(yaw, 0.0)) > 1.35) {
            targetYaw = yaw >= 0 ? 0.35 : -0.35;
        }
        switchClip(CatClip::idle, 0.08);
    }
}

// MARK: - Ground-Plane Kinematics, Foot-Pinning (`X()`) & Gaze (`MA()`)

CatStateMachine::GroundCoord CatStateMachine::screenPosToGroundRig(Point screenCenter) const {
    const double rigS = CatProjection::rigScale(pixelsPerUnit);
    const double sinE = CatRigSpec::sinElev;
    const double anchorY = screenCenter.y - pixelsPerUnit * CatProjection::renderAnchorYFactor;
    return GroundCoord{screenCenter.x / rigS, -anchorY / (rigS * sinE)};
}

Point CatStateMachine::groundRigToScreenPos(double gx, double gz) const {
    const double rigS = CatProjection::rigScale(pixelsPerUnit);
    const double sinE = CatRigSpec::sinElev;
    const double anchorX = gx * rigS;
    const double anchorY = -gz * rigS * sinE;
    return Point{anchorX, anchorY + pixelsPerUnit * CatProjection::renderAnchorYFactor};
}

CatStateMachine::GroundCoord CatStateMachine::pointerToGroundRig(Point pointer) const {
    const double rigS = CatProjection::rigScale(pixelsPerUnit);
    const double sinE = CatRigSpec::sinElev;
    return GroundCoord{pointer.x / rigS, -pointer.y / (rigS * sinE)};
}

void CatStateMachine::resetFootTrackers() {
    feet = {std::nullopt, std::nullopt, std::nullopt, std::nullopt};
}

// Critically damped yaw spring ported from `controller.js` (`G()`, `pA.turn = 21, turnMax = 17`).
void CatStateMachine::advanceYawCriticallyDamped(double goal, double dt) {
    double delta = shortestAngleDelta(yaw, goal);
    if (std::abs(delta) > 2.6 && yawTurnSign == 0) {
        yawTurnSign = std::sin(yaw) > 0 ? -1.0 : 1.0;
    }
    if (std::abs(delta) > 2.4 && yawTurnSign != 0 && (delta >= 0 ? 1.0 : -1.0) != yawTurnSign) {
        delta += (pi * 2.0) * yawTurnSign;
    } else {
        yawTurnSign = std::abs(delta) > 0.6 ? (delta >= 0 ? 1.0 : -1.0) : 0.0;
    }
    const double turnGain = 21.0;
    // Short integration steps keep the spring stable even on slow frames.
    const int steps = static_cast<int>(std::ceil(dt / 0.006));
    const double h = dt / steps;
    for (int i = 0; i < steps; ++i) {
        const double accel = turnGain * turnGain * delta - 2.0 * turnGain * yawVelocity;
        yawVelocity = clampRange(yawVelocity + accel * h, -17.0, 17.0);
        yaw = wrapAngle(yaw + yawVelocity * h);
        delta -= yawVelocity * h;
    }
}

// Subtle cursor gaze tracking and tail turn follow-through (`MA()` in `controller.js`).
void CatStateMachine::applyGazeAndInertia(CatPose& pose, double dt, GroundCoord groundPos, double yawVel) {
    const bool isIdleLike = (currentClip == CatClip::idle || (currentClip == CatClip::walk && perchIs(PerchKind::walkingToPerch)))
        && !activeOneShot && !isDragging && rollStage == RollStage::inactive;
    const double targetW = isIdleLike ? 1.0 : ((currentClip == CatClip::sit || currentClip == CatClip::loading) ? 0.25 : 0.0);
    gazeWeight += (targetW - gazeWeight) * (1.0 - std::exp(-dt / 0.09));

    // Tail angular inertia spring (4 substeps matching `controller.js`)
    const double subDt = dt / 4.0;
    const double clampedTurn = clampRange(yawVel, -9.0, 9.0) * 0.075;
    for (int i = 0; i < 4; ++i) {
        tailTurnLagV += ((clampedTurn - tailTurnLagX) * 210.0 - tailTurnLagV * 13.0) * subDt;
        tailTurnLagX += tailTurnLagV * subDt;
    }
    const double tailLag = 0.75 * std::tanh(tailTurnLagX / 0.75) * gazeWeight;
    pose.tail.side -= tailLag * 0.6;
    pose.tail.curlSide -= tailLag * 1.5;

    // Gentle cursor gaze when not overridden by fascinated tracking
    if (!isFascinatedTracking && gazeWeight > 0.01) {
        const GroundCoord ptrG = pointerToGroundRig(pointerPosition);
        const double dx = ptrG.x - groundPos.x;
        const double dz = ptrG.z - groundPos.z;
        const double dist = std::hypot(dx, dz);
        double wantYaw = 0.0;
        double wantEx = 0.0;
        double wantEy = 0.0;
        if ((isIdleLike || currentClip == CatClip::sit) && dist > 0.5 * CatRigSpec::pawReachRigUnits) {
            const double rel = shortestAngleDelta(yaw, std::atan2(dx, dz));
            wantYaw = clampRange(rel, -0.85, 0.85) * (std::abs(rel) > 2.6 ? 0.3 : 1.0);
            wantEx = clampRange(rel * 1.4, -1.0, 1.0);
            wantEy = -std::min(0.6, std::max(0.0, (CatRigSpec::pawReachRigUnits - dist) / CatRigSpec::pawReachRigUnits));
        }
        // Eyes acquire the target first; the heavier head follows more slowly.
        const double eyeAlpha = 1.0 - std::exp(-dt / 0.045);
        gazeEyeX += (wantEx - gazeEyeX) * eyeAlpha;
        gazeEyeY += (wantEy - gazeEyeY) * eyeAlpha;
        if (perchIs(PerchKind::settled)) {
            const double drift = std::hypot(pointerPosition.x - perchAnchorPointer.x, pointerPosition.y - perchAnchorPointer.y);
            wantYaw = (gazeEyeX / 1.4) * smoothstep(1.0, 4.0, drift);
        }
        gazeHeadYaw += (wantYaw * 0.8 - gazeHeadYaw) * (1.0 - std::exp(-dt / 0.10));

        pose.head.yaw += gazeHeadYaw * gazeWeight;
        pose.head.roll -= gazeHeadYaw * 0.12 * gazeWeight;
        pose.eyes.lookX = clampRange(pose.eyes.lookX + gazeEyeX * gazeWeight, -1.0, 1.0);
        pose.eyes.lookY = clampRange(pose.eyes.lookY + gazeEyeY * gazeWeight, -1.0, 1.0);
    }
}

// World-space IK foot-pinning & procedural alternating paw-stepping (`X()` in `controller.js`).
void CatStateMachine::applyFootPinning(CatPose& pose, double dt, GroundCoord groundPos, GroundCoord groundVel, double yawVel, bool isChasing) {
    const double jq = std::pow(CatRigSpec::sinElev, 0.62);
    const double uYaw = yaw + pose.root.yaw;
    const double c = std::cos(uYaw);
    const double s = std::sin(uYaw);
    const double kx = groundPos.x + pose.root.x;
    const double kz = groundPos.z + pose.root.z;

    const bool eligibleClip = (
        currentClip == CatClip::idle ||
        currentClip == CatClip::walk ||
        currentClip == CatClip::run ||
        currentClip == CatClip::sit ||
        currentClip == CatClip::loading
    ) && !activeOneShot && !isDragging && rollStage == RollStage::inactive;
    const bool airborne = pose.root.y > 1.2 || !eligibleClip;

    const bool isSettling = smoothedGroundSpeed < 14.0 && std::abs(yawVel) < 0.6 && !isChasing && !perchIs(PerchKind::walkingToPerch);
    const double bodyMotionMag = std::hypot(groundVel.x, groundVel.z * jq) + std::abs(yawVel) * 20.0;
    const double baseStepDur = clampRange(0.17 - bodyMotionMag * 2e-4, 0.09, 0.17);

    int inAirCount = 0;
    for (const auto& f : feet) {
        if (f && f->step) inAirCount += 1;
    }

    struct Candidate { double err; int id; };
    std::vector<Candidate> candidates;
    candidates.reserve(4);

    for (int id = 0; id < 4; ++id) {
        const CatPose::LegTarget leg = legOf(pose, id);
        const double bx = kx + leg.x * c + leg.z * s;
        const double bz = kz - leg.x * s + leg.z * c;

        FootTrack track;
        if (feet[std::size_t(id)]) {
            track = *feet[std::size_t(id)];
        } else {
            track.x = bx;
            track.z = bz;
            track.y = leg.y;
        }
        track.bx = bx;
        track.bz = bz;
        track.curl = leg.curl;

        if (airborne || leg.y > 0.9) {
            track.step.reset();
            track.down = false;
            const double decay = std::exp(-dt / (airborne ? 0.05 : 0.04));
            track.rx *= decay;
            track.rz *= decay;
            track.h *= decay;
        } else if (track.step) {
            FootStep step = *track.step;
            step.u = std::min(1.0, step.u + dt / step.dur);
            const double sq = smoothstep(0.0, 1.0, step.u);
            const double retargetW = !step.targetX ? 1.0 : (1.0 - smoothstep(0.35, 0.70, step.u));
            const double leadX = bx + clampRange(groundVel.x * step.dur * 0.6, -14.0, 14.0);
            const double leadZ = bz + clampRange(groundVel.z * step.dur * 0.6, -14.0, 14.0);
            if (retargetW >= 1.0) {
                step.targetX = leadX;
                step.targetZ = leadZ;
            } else {
                step.targetX = *step.targetX + (leadX - *step.targetX) * retargetW;
                step.targetZ = *step.targetZ + (leadZ - *step.targetZ) * retargetW;
            }
            const double curX = step.startX + (*step.targetX - step.startX) * sq;
            const double curZ = step.startZ + (*step.targetZ - step.startZ) * sq;
            track.rx = curX - bx;
            track.rz = curZ - bz;
            const double arc = std::sin(pi * step.u);
            track.h = step.liftHeight * arc;
            track.curl = std::max(track.curl, 0.5 * arc);
            if (step.u >= 1.0) {
                track.step.reset();
                track.down = true;
                track.h = 0;
            } else {
                track.step = step;
            }
        } else {
            if (track.down) {
                track.rx = track.x - bx;
                track.rz = track.z - bz;
            } else {
                track.down = true;
            }
            track.h *= std::exp(-dt / 0.03);
            const double err = std::hypot(track.rx, track.rz * jq);
            candidates.push_back(Candidate{err, id});
        }
        feet[std::size_t(id)] = track;
    }

    // Largest-error feet step first, alternating pairs (`FL/FR` & `BL/BR`) with at most 2 paws lifted
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.err > b.err; });
    const double stepThresh = isSettling ? 2.2 : 9.0;
    const double stepMax = 17.0 * (currentClip == CatClip::run ? 1.4 : 1.0);
    for (const Candidate& cand : candidates) {
        if (!feet[std::size_t(cand.id)]) continue;
        FootTrack track = *feet[std::size_t(cand.id)];
        const auto& pairTrack = feet[std::size_t(footPairIndex(cand.id))];
        const bool pairStepping = pairTrack.has_value() && pairTrack->step.has_value();
        if (cand.err > stepMax || (cand.err > stepThresh && inAirCount < 2 && !pairStepping)) {
            FootStep step;
            step.u = 0;
            step.dur = cand.err > stepMax ? baseStepDur * 0.75 : baseStepDur;
            step.startX = track.x;
            step.startZ = track.z;
            step.targetX.reset();
            step.targetZ.reset();
            step.liftHeight = clampRange(3.0 + cand.err * 0.35, 3.0, 9.0);
            track.step = step;
            feet[std::size_t(cand.id)] = track;
            inAirCount += 1;
        }
    }

    // Write pinned/stepping world-space paw positions back into cat-local leg targets
    for (int id = 0; id < 4; ++id) {
        if (!feet[std::size_t(id)]) continue;
        FootTrack track = *feet[std::size_t(id)];
        CatPose::LegTarget leg = legOf(pose, id);
        const double wx = track.bx + track.rx;
        const double wz = track.bz + track.rz;
        track.x = wx;
        track.z = wz;
        track.y = leg.y + track.h;
        feet[std::size_t(id)] = track;

        const double vx = wx - kx;
        const double vz = wz - kz;
        leg.x = vx * c - vz * s;
        leg.z = vx * s + vz * c;
        leg.y = track.y;
        leg.curl = track.curl;
        legRef(pose, id) = leg;
    }
}

// MARK: - Angle Utilities

double CatStateMachine::wrapAngle(double angle) {
    double a = std::fmod(angle, pi * 2.0);
    if (a > pi) a -= pi * 2.0;
    if (a < -pi) a += pi * 2.0;
    return a;
}

double CatStateMachine::shortestAngleDelta(double from, double to) {
    return wrapAngle(to - from);
}

} // namespace cat
