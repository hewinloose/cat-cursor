#pragma once
#include "CatTypes.h"
namespace cat {
namespace CatRigSpec {
inline constexpr double elevationDeg=22,elevationRad=22*deg;
inline const double sinElev=std::sin(elevationRad),cosElev=std::cos(elevationRad);
inline constexpr double headScale=.8,headPull=.85,thigh=11.5,shin=11,upper=10.5,fore=10.5;
inline constexpr int tailN=12;
inline constexpr double tailLen=52,tailR0=4.5,tailR1=1.7,outline=3.1,eyeAz=.485,eyeEl=.12,eyeR=5.6,eyeW=1.5,spinEl=.99,spinR=7.4,spokeL=5.4,spokeW=3.5;
inline constexpr Vec3 skull{26,20,21.5},bodyFoot{4.5,7,5.2};
inline constexpr Point bodyPelvis{14.8,19},bodyMid{14.4,19},bodyChest{14.6,16.4},bodyNeck{10.6,12.6},bodyFront{7.4,6.4},bodyBack0{8.6,12},bodyBack1{7.2,9.5};
inline constexpr double bodyPaw=5.1,earMelt=2,earTipX=15.5,earTipY=41,earTipZ=-2.5,earH=25,rigUnitsPerUnit=60,pawReachRigUnits=41.8;
}
struct CatRootFrame {
    double rootX,rootY,rootZ,pivotY,kx,sq,lift=0,cy,sy,cp,sp,cr,sr;
    explicit CatRootFrame(const CatPose::Root& root={});
    Vec3 dir(Vec3)const;
    Vec3 vec(Vec3)const;
    Vec3 pt(Vec3)const;
};
struct SolvedLeg {Vec3 hip,knee,paw,foot,toe,dir;double side;bool isFront;Vec3 floor;};
struct EarSlice {double x,y,z,hw,th,a,b;};
struct SolvedEar {Vec3 base,tip;};
enum class FurLength { shortCoat, medium, longCoat };
struct SolvedCatRig {
    Vec3 root,pelvis,spine,chest,neck,head;
    SolvedEar earL,earR;
    SolvedLeg legFL,legFR,legBL,legBR;
    std::array<Vec3,13> tail;
    Vec3 headAxisX,headAxisY,headAxisZ;
    CatRootFrame frame;
    Vec3 mid,neckCtl,back;
    double up,spineLen;
    Vec3 headPoint(double x,double y,double z)const;
    FurLength furLength = FurLength::shortCoat;
    double furScale() const {
        if (furLength == FurLength::shortCoat) return 0;
        return furLength == FurLength::medium ? 0.5 : 1.0;
    }
    double tailRadius(double index) const;
};
struct Projected {double x,y,depth;};
namespace CatRigSolver {
EarSlice earSlice(double side,CatPose::Ear ear,double depth);
Projected projectRigYDown(Vec3 v);
inline Vec3 unprojectRigYDown(Projected p) {
    return {p.x,p.depth*CatRigSpec::sinElev-p.y*CatRigSpec::cosElev,
            p.depth*CatRigSpec::cosElev+p.y*CatRigSpec::sinElev};
}
SolvedCatRig solve(const CatPose& pose, CatCoat coat = CatCoat::black);
}
namespace CatProjection {
inline constexpr double renderAnchorYFactor=.56;
inline double rigScale(double ppu){return ppu/CatRigSpec::rigUnitsPerUnit;}
inline Vec3 pawContactAnchor(CatClip){return {0,0,CatRigSpec::pawReachRigUnits};}
Point screenOffsetFromCenter(Vec3 localPoint,double yaw,double pixelsPerUnit,double bodyRoll=0,double bodyPitch=0,Vec3 rootOffset={});
}
}
