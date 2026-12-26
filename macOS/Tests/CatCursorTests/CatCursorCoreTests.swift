import XCTest
import CoreGraphics
@testable import CatCursorCore

final class CatCursorCoreTests: XCTestCase {

    func testAll17ClipsEvaluateCleanlyAcrossFullPhase() {
        XCTAssertEqual(CatClip.allCases.count, 17)
        for clip in CatClip.allCases {
            for frame in 0..<clip.frameCount {
                let t = Double(frame) / Double(max(1, clip.frameCount - 1))
                let pose = CatAnimations.evaluate(clip: clip, progress: t)
                let solved = CatRigSolver.solve(pose)
                XCTAssertEqual(solved.tail.count, CatRigSpec.tailN + 1, "Tail should have 13 joints for \(clip)")
                XCTAssertFalse(solved.head.x.isNaN || solved.head.y.isNaN || solved.head.z.isNaN)
                XCTAssertFalse(solved.pelvis.y.isNaN)
                XCTAssertFalse(pose.root.yaw.isNaN)
            }
        }
    }

    func testProjectionProducesFiniteCoordinatesAcross360Degrees() {
        let pose = CatAnimations.evaluate(clip: .walk, progress: 0.25)
        let solved = CatRigSolver.solve(pose)
        for deg in stride(from: -180, through: 180, by: 45) {
            let yaw = Double(deg) * .pi / 180.0
            let proj = CatProjection(center: CGPoint(x: 100, y: 100), pixelsPerUnit: 50, yaw: yaw)
            let pHead = proj.project(solved.head)
            XCTAssertFalse(pHead.point.x.isNaN)
            XCTAssertFalse(pHead.point.y.isNaN)
            XCTAssertGreaterThan(pHead.scale, 0.2)
        }
    }

    func testShortestAngleDeltaWrapsCorrectly() {
        let delta = CatStateMachine.shortestAngleDelta(from: .pi - 0.1, to: -.pi + 0.1)
        XCTAssertEqual(delta, 0.2, accuracy: 1e-6)
        let deltaBack = CatStateMachine.shortestAngleDelta(from: -.pi + 0.1, to: .pi - 0.1)
        XCTAssertEqual(deltaBack, -0.2, accuracy: 1e-6)
    }

    func testWalkAndRunTransitionsWithHysteresis() {
        let sm = CatStateMachine(initialPosition: CGPoint(x: 100, y: 100))
        // Slow slide (~150 pt/s) -> stays Walk
        var lastClip = CatClip.idle
        for i in 1...18 {
            sm.updatePointerTarget(CGPoint(x: 100 + CGFloat(i) * 2.5, y: 100))
            lastClip = sm.tick(dt: 1.0 / 60.0).clip
        }
        XCTAssertEqual(lastClip, .walk)

        // Fast swipe (~720 pt/s) -> promptly switches to Run
        for i in 1...14 {
            sm.updatePointerTarget(CGPoint(x: 145 + CGFloat(i) * 12.0, y: 100))
            lastClip = sm.tick(dt: 1.0 / 60.0).clip
        }
        XCTAssertEqual(lastClip, .run)
    }

    func testLeftDragActivatesDragClipAndReleasesCleanly() {
        let sm = CatStateMachine(initialPosition: CGPoint(x: 200, y: 200))
        sm.handleLeftClick(at: CGPoint(x: 200, y: 200))
        XCTAssertEqual(sm.tick(dt: 1.0 / 60.0).clip, .leftPaw)

        // Move > 6pt while holding left button -> transitions into Drag
        sm.handleLeftDrag(to: CGPoint(x: 180, y: 200))
        let dragSnap = sm.tick(dt: 1.0 / 60.0)
        XCTAssertEqual(dragSnap.clip, .drag)
        XCTAssertTrue(sm.isDragging)

        // Release left button -> cleanly exits Drag
        sm.handleLeftUp()
        let afterUp = sm.tick(dt: 1.0 / 60.0)
        XCTAssertFalse(sm.isDragging)
        XCTAssertNotEqual(afterUp.clip, .drag)
    }

    func testPawHotspotAlignsExactlyWithPointerAcrossAllDirections() {
        let pointer = CGPoint(x: 500, y: 400)
        let ppu = 34.0
        for deg in stride(from: -180, through: 135, by: 45) {
            let yaw = Double(deg) * .pi / 180.0
            for clip in [CatClip.leftPaw, .rightPaw, .bothPaws, .drag] {
                let bodyCenter = CatStateMachine.computeAlignedBodyCenter(
                    pointer: pointer,
                    clip: clip,
                    yaw: yaw,
                    followMode: .onPointer,
                    pixelsPerUnit: ppu
                )
                let projectedPawOffset = CatProjection.screenOffsetFromCenter(
                    localPoint: CatProjection.pawContactAnchor(for: clip),
                    yaw: yaw,
                    pixelsPerUnit: ppu
                )
                let landedPoint = CGPoint(
                    x: bodyCenter.x + projectedPawOffset.x,
                    y: bodyCenter.y + projectedPawOffset.y
                )
                XCTAssertEqual(landedPoint.x, pointer.x, accuracy: 0.01)
                XCTAssertEqual(landedPoint.y, pointer.y, accuracy: 0.01)
            }
        }
    }

    func testClicksEmitSwatsAndSoundCues() {
        let sm = CatStateMachine()
        sm.handleLeftClick()
        let left = sm.tick(dt: 1.0 / 60.0)
        XCTAssertEqual(left.clip, .leftPaw)
        XCTAssertTrue(left.soundCues.contains(where: { if case .pawTap = $0 { return true }; return false }))

        sm.handleRightClick()
        XCTAssertEqual(sm.tick(dt: 1.0 / 60.0).clip, .rightPaw)

        sm.handleMiddleClick()
        XCTAssertEqual(sm.tick(dt: 1.0 / 60.0).clip, .bothPaws)
    }

    func testVolumeChangeTriggersMeowWithPitchScaling() {
        let sm = CatStateMachine()
        sm.handleVolumeChange(volume: 0.9, muted: false)
        let snap = sm.tick(dt: 1.0 / 60.0)
        XCTAssertEqual(snap.clip, .meow)
        guard case .meow(let pitch) = snap.soundCues.first else {
            return XCTFail("Expected meow sound cue")
        }
        XCTAssertGreaterThan(pitch, 1.15)
    }

    func testBidirectionalScrollDrives3DRollAndSettlesUpright() {
        // Mouse wheel stepped notch (non-precise)
        let sm = CatStateMachine()
        sm.handleScroll(deltaX: 0, deltaY: 4.0, isPrecise: false, isMomentum: false)
        let upSnap = sm.tick(dt: 1.0 / 60.0)
        XCTAssertEqual(upSnap.clip, .roll)
        XCTAssertGreaterThan(sm.rollAngularVelocity, 0)
        XCTAssertTrue(upSnap.soundCues.contains(.rollWhoosh))

        // Trackpad precise scrolling couples angle linearly to pixel deltas
        let smTrackpad = CatStateMachine()
        let beforeAnchor = CatProjection.pawContactAnchor(for: .idle)
        let rollAnchor = CatProjection.pawContactAnchor(for: .roll)
        XCTAssertEqual(beforeAnchor, rollAnchor, "Entering Roll must keep anchor stable with zero jump")

        smTrackpad.handleScroll(deltaX: 0, deltaY: 20.0, isPrecise: true, isMomentum: false)
        let angleAfterUp = smTrackpad.rollAngle
        XCTAssertGreaterThan(angleAfterUp, 0.8)

        smTrackpad.handleScroll(deltaX: 0, deltaY: -40.0, isPrecise: true, isMomentum: false)
        XCTAssertLessThan(smTrackpad.rollAngle, 0.0)

        // After scrolling stops, settles upright and uncurls cleanly back out of roll
        for _ in 0..<180 {
            _ = sm.tick(dt: 1.0 / 60.0)
        }
        XCTAssertNotEqual(sm.currentClip, .roll)
    }

    func testForwardGaitLegsNeverMoonwalkAcrossWalkRunAndDrag() {
        // Mathematical kinematics invariant (+Z is forward):
        // - During swing phase (lifted in air), dz/dt MUST be > 0 (swinging forward!)
        // - During stance phase (planted on ground), dz/dt MUST be < 0 (pushing backward!)
        let eps = 0.01

        // 1. Walk (`clips.js`: duty = 0.62; phases BL=0, FL=0.25, BR=0.5, FR=0.75)
        let walkPaws: [(String, Double, (CatPose) -> CatPose.LegTarget)] = [
            ("BL", 0.00, { $0.legBL }),
            ("FL", 0.25, { $0.legFL }),
            ("BR", 0.50, { $0.legBR }),
            ("FR", 0.75, { $0.legFR })
        ]
        for (name, offset, getter) in walkPaws {
            let swingT = (offset + 0.81).truncatingRemainder(dividingBy: 1.0)
            let pA = getter(CatAnimations.evaluate(clip: .walk, progress: swingT - eps))
            let pB = getter(CatAnimations.evaluate(clip: .walk, progress: swingT + eps))
            XCTAssertGreaterThan(pB.z, pA.z, "Walk \(name) must swing FORWARD (+Z) while lifted")
            XCTAssertGreaterThan(pA.y, 4.0, "Walk \(name) must be lifted during swing phase")

            let stanceT = (offset + 0.31).truncatingRemainder(dividingBy: 1.0)
            let sA = getter(CatAnimations.evaluate(clip: .walk, progress: stanceT - eps))
            let sB = getter(CatAnimations.evaluate(clip: .walk, progress: stanceT + eps))
            XCTAssertLessThan(sB.z, sA.z, "Walk \(name) must push BACKWARD (-Z) while planted on ground")
            XCTAssertEqual(sA.y, 0.0, accuracy: 0.01, "Walk \(name) must stay planted during stance")
        }

        // 2. Run (`clips.js`: duty = 0.27; FL offset = 0.51)
        let runFLSwingT = (0.51 + 0.635).truncatingRemainder(dividingBy: 1.0)
        let runFLSwingA = CatAnimations.evaluate(clip: .run, progress: runFLSwingT - eps).legFL
        let runFLSwingB = CatAnimations.evaluate(clip: .run, progress: runFLSwingT + eps).legFL
        XCTAssertGreaterThan(runFLSwingB.z, runFLSwingA.z, "Run FL must swing FORWARD while lifted")

        let runFLStanceT = (0.51 + 0.135).truncatingRemainder(dividingBy: 1.0)
        let runFLStanceA = CatAnimations.evaluate(clip: .run, progress: runFLStanceT - eps).legFL
        let runFLStanceB = CatAnimations.evaluate(clip: .run, progress: runFLStanceT + eps).legFL
        XCTAssertLessThan(runFLStanceB.z, runFLStanceA.z, "Run FL must pull BACKWARD during stance")

        // 3. Drag: hind leg BL (offset = 0.0) propels backward when planted
        let dragBLSwingA = CatAnimations.evaluate(clip: .drag, progress: 0.81 - eps).legBL
        let dragBLSwingB = CatAnimations.evaluate(clip: .drag, progress: 0.81 + eps).legBL
        XCTAssertGreaterThan(dragBLSwingB.z, dragBLSwingA.z, "Drag BL must swing FORWARD while lifted")

        let dragBLStanceA = CatAnimations.evaluate(clip: .drag, progress: 0.31 - eps).legBL
        let dragBLStanceB = CatAnimations.evaluate(clip: .drag, progress: 0.31 + eps).legBL
        XCTAssertLessThan(dragBLStanceB.z, dragBLStanceA.z, "Drag BL must push BACKWARD while planted")
    }

    func testGentleShakeTriggersPurrAndHardShakeTriggersSpinAndFall() {
        // Gentle shake
        let gentle = CatStateMachine(initialPosition: CGPoint(x: 300, y: 300))
        var triggeredPurr = false
        for step in 0..<24 {
            let offset: CGFloat = (step / 4) % 2 == 0 ? 32 : -32
            gentle.updatePointerTarget(CGPoint(x: 300 + offset, y: 300))
            let snap = gentle.tick(dt: 1.0 / 60.0)
            if snap.clip == .purrAndTurn {
                triggeredPurr = true
                break
            }
        }
        XCTAssertTrue(triggeredPurr, "Gentle back-and-forth shake should trigger Purr and turn")

        // Hard shake
        let hard = CatStateMachine(initialPosition: CGPoint(x: 300, y: 300))
        var triggeredSpin = false
        for step in 0..<24 {
            let offset: CGFloat = (step / 2) % 2 == 0 ? 140 : -140
            hard.updatePointerTarget(CGPoint(x: 300 + offset, y: 300))
            let snap = hard.tick(dt: 1.0 / 60.0)
            if snap.clip == .spinAndFall {
                triggeredSpin = true
                break
            }
        }
        XCTAssertTrue(triggeredSpin, "Vigorous rapid shake should trigger Spin and fall")
    }

    func testIdleProgressionThroughSitDrowsyLieDownSleepDeadzoneAndGentleWakeStretch() {
        let sm = CatStateMachine(initialPosition: CGPoint(x: 200, y: 200))
        var seen: Set<CatClip> = []
        var sawDrowsySit = false

        // Simulate 7 seconds of stillness at canonical perch (lieDown is 2.1s)
        for _ in 0..<(7 * 30) {
            let snap = sm.tick(dt: 1.0 / 30.0)
            seen.insert(snap.clip)
            if snap.clip == .sit && snap.pose.expression == .sleepy {
                sawDrowsySit = true
            }
        }
        XCTAssertTrue(seen.contains(.sit))
        XCTAssertTrue(sawDrowsySit, "Should enter flat-lidded drowsy sit right before lying down")
        XCTAssertTrue(seen.contains(.lieDown))
        XCTAssertTrue(seen.contains(.sleep))
        XCTAssertEqual(sm.currentClip, .sleep)

        // Tiny 5pt desk bump must NOT wake a sleeping cat!
        sm.updatePointerTarget(CGPoint(x: 205, y: 200))
        for _ in 0..<15 {
            _ = sm.tick(dt: 1.0 / 60.0)
        }
        XCTAssertEqual(sm.currentClip, .sleep, "Sleeping cat should ignore tiny <=8pt pointer micro-jitter")

        // Gentle 16pt nudge-and-stop should wake in place into the full open-eyes + deep stretch wakeUp!
        sm.updatePointerTarget(CGPoint(x: 216, y: 200))
        let wakeSnap = sm.tick(dt: 1.0 / 60.0)
        XCTAssertEqual(wakeSnap.clip, .wakeUp)
        XCTAssertTrue(wakeSnap.soundCues.contains(.wakeStretch))

        // Mid-stretch should keep eyes closed blissfully while staying in wakeUp
        for _ in 0..<50 {
            _ = sm.tick(dt: 1.0 / 60.0)
        }
        XCTAssertEqual(sm.currentClip, .wakeUp)

        // Pulling cursor far away mid-stretch must immediately cancel lazy stretch into chase!
        sm.updatePointerTarget(CGPoint(x: 340, y: 200))
        let chaseSnap = sm.tick(dt: 1.0 / 60.0)
        XCTAssertTrue(chaseSnap.clip == .walk || chaseSnap.clip == .run)
    }

    func testSitToLieDownToSleepNeverStandsUpOrTwitches() {
        let sm = CatStateMachine(initialPosition: CGPoint(x: 200, y: 200), pixelsPerUnit: 46.0)
        let dt = 1.0 / 60.0

        var prevPose: CatPose?
        var prevClip: CatClip?
        var enteredSettledSit = false
        var sawLieDown = false
        var firstLieDownProgress: Double?
        var sawSleep = false

        var maxPelvisY = -Double.greatestFiniteMagnitude
        var minBackLegZ = Double.greatestFiniteMagnitude
        var maxTailLift = -Double.greatestFiniteMagnitude
        var maxPelvisStep = 0.0
        var maxChestStep = 0.0
        var maxHeadPitchStep = 0.0
        var prevLieDownEyeOpen: Double?
        var maxLieDownEyeOpen = 0.0

        // Simulate 6.5 seconds of complete stillness at canonical perch at 60Hz
        for _ in 0..<(6 * 60 + 30) {
            let snap = sm.tick(dt: dt)
            let p = snap.pose

            if snap.clip == .sit && sm.idleDuration >= 2.0 {
                enteredSettledSit = true
            }

            if enteredSettledSit {
                if snap.clip == .lieDown {
                    if !sawLieDown {
                        sawLieDown = true
                        firstLieDownProgress = snap.progress
                    }
                    maxLieDownEyeOpen = max(maxLieDownEyeOpen, p.eyes.open)
                    if let prevEye = prevLieDownEyeOpen {
                        XCTAssertLessThanOrEqual(
                            p.eyes.open,
                            prevEye + 1e-4,
                            "Eyelids must close monotonically during drowsy sit -> lieDown (prev=\(prevEye), cur=\(p.eyes.open))"
                        )
                    }
                    prevLieDownEyeOpen = p.eyes.open
                }
                if snap.clip == .sleep {
                    sawSleep = true
                }

                maxPelvisY = max(maxPelvisY, p.pelvis.y)
                minBackLegZ = min(minBackLegZ, min(p.legBL.z, p.legBR.z))
                maxTailLift = max(maxTailLift, p.tail.lift)

                if let prev = prevPose, prevClip != nil {
                    let pelvisDelta = hypot(p.pelvis.y - prev.pelvis.y, p.pelvis.z - prev.pelvis.z)
                    let chestDelta = hypot(p.chest.y - prev.chest.y, p.chest.z - prev.chest.z)
                    let headPitchDelta = abs(p.head.pitch - prev.head.pitch)
                    maxPelvisStep = max(maxPelvisStep, pelvisDelta)
                    maxChestStep = max(maxChestStep, chestDelta)
                    maxHeadPitchStep = max(maxHeadPitchStep, headPitchDelta)
                }
            }

            prevPose = p
            prevClip = snap.clip
        }

        XCTAssertTrue(sawLieDown, "Stationary sitting cat should transition through lieDown")
        XCTAssertTrue(sawSleep, "Stationary sitting cat should finish lieDown and enter sleep")
        XCTAssertEqual(
            firstLieDownProgress ?? -1.0,
            CatAnimations.lieDownSeatedProgress,
            accuracy: 0.02,
            "Entering lieDown from sit should start from seated handoff phase rather than standing 0.0"
        )
        // Standing idleZero has pelvis.y=28, legBL/BR.z=-17, tail.lift=50° (~0.87 rad)
        XCTAssertLessThan(maxPelvisY, 16.0, "Cat must not stand back up during sit -> lieDown -> sleep (maxPelvisY=\(maxPelvisY))")
        XCTAssertGreaterThan(minBackLegZ, -12.0, "Hind legs must not snap back to standing stance (minBackLegZ=\(minBackLegZ))")
        XCTAssertLessThan(maxTailLift, 0.09, "Tail must not whip upward toward standing lift (maxTailLift=\(maxTailLift))")
        XCTAssertLessThanOrEqual(maxLieDownEyeOpen, 0.43, "Drowsy eyes must not pop back wide open when starting lieDown")
        XCTAssertLessThan(maxPelvisStep, 1.5, "Pelvis trajectory must stay smooth without abrupt twitch (maxPelvisStep=\(maxPelvisStep))")
        XCTAssertLessThan(maxChestStep, 2.2, "Chest trajectory must stay smooth without abrupt twitch (maxChestStep=\(maxChestStep))")
        XCTAssertLessThan(maxHeadPitchStep, 1.5 * CatPose.deg, "Drowsy head pitch must ramp smoothly without 1-frame snap")
    }

    func testManualLieDownPreservesFullSequenceFromStandingAndSkipsStandUpFromSitting() {
        let dt = 1.0 / 60.0

        // From standing (.idle): plays full clip starting near progress 0.0
        let fromStand = CatStateMachine(initialPosition: CGPoint(x: 200, y: 200))
        _ = fromStand.tick(dt: dt)
        XCTAssertEqual(fromStand.currentClip, .idle)
        fromStand.triggerManualClip(.lieDown)
        let standSnap = fromStand.tick(dt: dt)
        XCTAssertEqual(standSnap.clip, .lieDown)
        XCTAssertLessThan(standSnap.progress, 0.05)

        // From sitting (.sit): skips standing prefix and stays seated while lowering
        let fromSit = CatStateMachine(initialPosition: CGPoint(x: 200, y: 200))
        for _ in 0..<120 { // 2.0s -> settled in .sit
            _ = fromSit.tick(dt: dt)
        }
        XCTAssertEqual(fromSit.currentClip, .sit)
        fromSit.triggerManualClip(.lieDown)
        let firstSitLieSnap = fromSit.tick(dt: dt)
        XCTAssertEqual(firstSitLieSnap.clip, .lieDown)
        XCTAssertEqual(firstSitLieSnap.progress, CatAnimations.lieDownSeatedProgress, accuracy: 0.02)

        var maxPelvisY = firstSitLieSnap.pose.pelvis.y
        for _ in 0..<100 {
            let snap = fromSit.tick(dt: dt)
            maxPelvisY = max(maxPelvisY, snap.pose.pelvis.y)
        }
        XCTAssertLessThan(maxPelvisY, 16.0, "Manual lieDown from sit must not stand up first")
        XCTAssertEqual(fromSit.currentClip, .sleep)
    }

    func testAllFourApproachDirectionsSettleToIdenticalCanonicalPerch() {
        let stopPoint = CGPoint(x: 500, y: 400)
        let starts = [
            CGPoint(x: 320, y: 400), // from left
            CGPoint(x: 680, y: 400), // from right
            CGPoint(x: 500, y: 580), // from top
            CGPoint(x: 500, y: 220)  // from bottom
        ]

        var settledPositions: [CGPoint] = []
        var settledYaws: [Double] = []

        for start in starts {
            let sm = CatStateMachine(initialPosition: start)
            // Move steadily to stopPoint
            for i in 1...18 {
                let t = CGFloat(i) / 18.0
                let pt = CGPoint(x: start.x + (stopPoint.x - start.x) * t, y: start.y + (stopPoint.y - start.y) * t)
                sm.updatePointerTarget(pt)
                _ = sm.tick(dt: 1.0 / 60.0)
            }
            // Wait 2.0 seconds after stopping so dwell + outer-arc walk-around finishes
            for _ in 0..<120 {
                _ = sm.tick(dt: 1.0 / 60.0)
            }
            XCTAssertTrue(sm.isSettledAtCanonicalPerch, "Approach from \(start) should settle at canonical perch")
            settledPositions.append(sm.position)
            settledYaws.append(sm.yaw)
        }

        let expectedPerch = CatStateMachine(initialPosition: stopPoint).canonicalPerchCenter(for: stopPoint)
        for idx in 0..<starts.count {
            XCTAssertEqual(settledPositions[idx].x, expectedPerch.x, accuracy: 2.5)
            XCTAssertEqual(settledPositions[idx].y, expectedPerch.y, accuracy: 2.5)
            XCTAssertEqual(
                CatStateMachine.shortestAngleDelta(from: settledYaws[idx], to: CatStateMachine.canonicalRestYaw),
                0.0,
                accuracy: 0.12
            )
        }
    }

    func testMotionToStillWalksStepByStepAroundDotWithoutTeleporting() {
        let stopPoint = CGPoint(x: 500, y: 400)
        let startPoint = CGPoint(x: 320, y: 400) // Moving left -> right, so cat stops to the LEFT of the dot!
        let sm = CatStateMachine(initialPosition: startPoint, pixelsPerUnit: 46.0)
        let dt = 1.0 / 60.0

        // Move steadily to stopPoint
        for i in 1...18 {
            let t = CGFloat(i) / 18.0
            sm.updatePointer(
                CGPoint(x: startPoint.x + (stopPoint.x - startPoint.x) * t, y: stopPoint.y),
                followMode: .onPointer,
                pixelsPerUnit: 46.0
            )
            _ = sm.tick(dt: dt)
        }

        // Wait for elastic chase to finish arriving near the dot
        for _ in 0..<20 {
            _ = sm.tick(dt: dt)
        }

        // Now observe 2.6 seconds of motion-to-still transition (dwell -> step-by-step orbit -> settle -> sit)
        var prevPos = sm.position
        var maxFrameJump = 0.0
        var pawLiftFrames = 0
        var sawOrbitWalk = false
        var sawSitAfterSettle = false
        var stepTransitions = 0
        var prevAnyPawLifted = false

        for _ in 0..<156 {
            let snap = sm.tick(dt: dt)
            let frameJump = hypot(Double(snap.position.x - prevPos.x), Double(snap.position.y - prevPos.y))
            maxFrameJump = max(maxFrameJump, frameJump)
            prevPos = snap.position

            let anyPawLifted = snap.pose.legFL.y > 1.5 || snap.pose.legFR.y > 1.5
                || snap.pose.legBL.y > 1.5 || snap.pose.legBR.y > 1.5
            if snap.clip == .walk && !sm.isSettledAtCanonicalPerch {
                sawOrbitWalk = true
                if anyPawLifted { pawLiftFrames += 1 }
                if anyPawLifted && !prevAnyPawLifted { stepTransitions += 1 }
            }
            prevAnyPawLifted = anyPawLifted

            if sm.isSettledAtCanonicalPerch && snap.clip == .sit {
                sawSitAfterSettle = true
            }
        }

        XCTAssertTrue(sawOrbitWalk, "Cat should enter step-by-step walk-around when stopped off-perch")
        XCTAssertLessThan(maxFrameJump, 4.0, "Cat must glide step-by-step around the dot with zero teleporting (maxFrameJump=\(maxFrameJump))")
        XCTAssertGreaterThanOrEqual(pawLiftFrames, 15, "Paws must visibly lift and step during walk-around")
        XCTAssertGreaterThanOrEqual(stepTransitions, 2, "Multiple distinct paw steps should occur during orbit")
        XCTAssertTrue(sm.isSettledAtCanonicalPerch, "Cat should settle at canonical upper-right perch")
        XCTAssertTrue(sawSitAfterSettle, "Cat should smoothly sit down after arriving at upper-right perch")
    }

    func testLeftRightTeasingLocksPlantedHeadTrackingAndPouncesOnStop() {
        let sm = CatStateMachine(initialPosition: CGPoint(x: 400, y: 300))
        var enteredTracking = false
        var plantedPos: CGPoint?
        var minHeadYaw = Double.greatestFiniteMagnitude
        var maxHeadYaw = -Double.greatestFiniteMagnitude

        // Medium-fast left-right waving (±110pt at ~2.2 Hz -> ~960 pt/s, well inside teasing tier!)
        let dt = 1.0 / 60.0
        for i in 1...90 {
            let t = Double(i) * dt
            let x = 400.0 + sin(t * .pi * 2.0 * 2.2) * 110.0
            sm.updatePointerTarget(CGPoint(x: x, y: 300))
            let snap = sm.tick(dt: dt)
            if sm.isFascinatedTracking {
                if !enteredTracking {
                    enteredTracking = true
                    plantedPos = sm.position
                } else if let anchor = plantedPos {
                    // Cat must stay planted in place rather than chasing back and forth!
                    let drift = hypot(Double(sm.position.x - anchor.x), Double(sm.position.y - anchor.y))
                    XCTAssertLessThan(drift, 6.0, "Planted fascinated cat must not chase cursor back-and-forth")
                }
                minHeadYaw = min(minHeadYaw, snap.pose.head.yaw)
                maxHeadYaw = max(maxHeadYaw, snap.pose.head.yaw)
            }
        }
        XCTAssertTrue(enteredTracking, "Rhythmic medium-fast left-right waving should trigger fascinated head-tracking")
        XCTAssertGreaterThan(maxHeadYaw - minHeadYaw, 0.7, "Head must visibly swivel left and right tracking cursor")

        // Now STOP the cursor on the far right (+110pt) -> cat must exit tracking and POUNCE rapidly!
        sm.updatePointerTarget(CGPoint(x: 510, y: 300))
        var triggeredPounce = false
        for _ in 0..<20 {
            let snap = sm.tick(dt: dt)
            if sm.isPouncing || snap.clip == .run {
                triggeredPounce = true
                break
            }
        }
        XCTAssertTrue(triggeredPounce, "Stopping after teasing should immediately launch a rapid Run pounce toward the cursor")
    }

    func testFarAwayClickDashesToDotBeforeSlapping() {
        let sm = CatStateMachine(initialPosition: CGPoint(x: 200, y: 200))
        // Jump pointer 220pt away and click immediately
        sm.handleLeftClick(at: CGPoint(x: 420, y: 200))
        let dashSnap = sm.tick(dt: 1.0 / 60.0)
        XCTAssertEqual(dashSnap.clip, .run, "Far-away click should dash toward dot first instead of slapping empty air")

        var slappedNearDot = false
        for _ in 0..<30 {
            let snap = sm.tick(dt: 1.0 / 60.0)
            if snap.clip == .leftPaw {
                let distToDot = hypot(Double(sm.position.x - 420.0), Double(sm.position.y - 200.0))
                XCTAssertLessThan(distToDot, 45.0, "Paw slap should fire once cat has reached the dot")
                slappedNearDot = true
                break
            }
        }
        XCTAssertTrue(slappedNearDot, "Far-away click should complete dash and fire leftPaw at the dot")
    }

    func testOffscreenCoreGraphicsRenderSucceedsForAllCoatsAndBones() {
        let size = 180
        let colorSpace = CGColorSpaceCreateDeviceRGB()
        guard let ctx = CGContext(
            data: nil,
            width: size,
            height: size,
            bitsPerComponent: 8,
            bytesPerRow: size * 4,
            space: colorSpace,
            bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue
        ) else {
            return XCTFail("Failed to allocate bitmap context")
        }

        for coat in CatCoat.allCases {
            for clip in [CatClip.walk, .meow, .purrAndTurn, .spinAndFall, .loading, .sleep, .roll] {
                let pose = CatAnimations.evaluate(clip: clip, progress: 0.45)
                ctx.clear(CGRect(x: 0, y: 0, width: size, height: size))
                CatRenderer.draw(
                    in: ctx,
                    rect: CGRect(x: 0, y: 0, width: size, height: size),
                    pose: pose,
                    yaw: 0.45,
                    pixelsPerUnit: 52,
                    options: CatRenderer.RenderOptions(coat: coat, showBones: clip == .purrAndTurn)
                )
            }
        }
        XCTAssertNotNil(ctx.makeImage())
    }
}
