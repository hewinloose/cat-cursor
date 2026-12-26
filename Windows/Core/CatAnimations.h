#pragma once
#include "CatTypes.h"
namespace cat::CatAnimations {
CatPose evaluate(CatClip clip,double progress,double yaw=-pi/4,double ambientTime=0);
CatPose blend(const CatPose& a,const CatPose& b,double weight);
// Layer alternating paw strokes on a seated pose; returns ball travel in rig units.
double applyYarnPlay(CatPose& pose,double seconds);
CatPose evaluateSitStandUpAnticipation(double weight);
inline constexpr double lieDownSeatedProgress=.36;
CatPose evalStretchAt(double q,double height=0);
double meowEnvelope(double q);
void applyScream(CatPose& pose,double env,double loudness,double clockSec);
CatPose evaluateRoll(double angle,double curl,double landingBounce=0);
}
