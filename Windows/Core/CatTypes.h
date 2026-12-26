#pragma once
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

namespace cat {
inline constexpr double pi=std::numbers::pi, deg=pi/180.0, tau=2*pi;
enum class CatClip { idle, walk, run, sit, loading, lieDown, sleep, wakeUp, leftPaw, rightPaw, bothPaws, drag, spinAndFall, purrAndTurn, stretch, meow, roll };
// Stored as integers in settings.ini. Append new coats without renumbering old ones.
enum class CatCoat {
    black, orange, tuxedo, white, gray, ragdoll, calico, goldenShaded, silverShaded,
    siamese, abyssinian, blackTabby
};
inline constexpr int coatCount = int(CatCoat::blackTabby) + 1;
enum class CursorFollowMode { onPointer, companion };
inline constexpr double duration(CatClip c) {
    constexpr double seconds[]={4,.72,.44,4,3.2,2.1,3.6,2.8,.42,.42,.52,.72,3.6,2.6,2.8,1.1,.64};
    return seconds[int(c)];
}
inline constexpr int frameCount(CatClip c) {
    constexpr int counts[]={32,16,12,32,32,32,32,42,16,16,20,16,48,40,24,28,24};
    return counts[int(c)];
}
inline constexpr bool loops(CatClip c) {
    return c<=CatClip::loading || c==CatClip::sleep || c==CatClip::stretch || c==CatClip::roll || c==CatClip::drag;
}
struct Point { double x=0,y=0; bool operator==(const Point&) const = default; };
struct Vec3 {
    double x=0,y=0,z=0;
    Vec3 operator+(Vec3 b)const{return {x+b.x,y+b.y,z+b.z};}
    Vec3 operator-(Vec3 b)const{return {x-b.x,y-b.y,z-b.z};}
    Vec3 operator*(double s)const{return {x*s,y*s,z*s};}
    friend Vec3 operator*(double s,Vec3 a){return a*s;}
    double length()const{return std::sqrt(x*x+y*y+z*z);}
    Vec3 normalized(Vec3 fallback={0,0,1})const{auto l=length();return l>1e-6?Vec3{x/l,y/l,z/l}:fallback;}
    double dot(Vec3 b)const{return x*b.x+y*b.y+z*b.z;}
    Vec3 cross(Vec3 b)const{return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x};}
    Vec3 lerped(Vec3 b,double t)const{return *this+(b-*this)*t;}
    static Vec3 bezier(Vec3 a,Vec3 b,Vec3 c,double t){auto k=1-t;return a*(k*k)+b*(2*k*t)+c*(t*t);}
    Vec3 rotated(Vec3 axis,double r)const{return *this*std::cos(r)+axis.cross(*this)*std::sin(r)+axis*(dot(axis)*(1-std::cos(r)));}
    Vec3 rotatedY(double r)const{auto c=std::cos(r),s=std::sin(r);return {x*c+z*s,y,-x*s+z*c};}
    Vec3 rotatedX(double r)const{auto c=std::cos(r),s=std::sin(r);return {x,y*c-z*s,y*s+z*c};}
    Vec3 rotatedZ(double r)const{auto c=std::cos(r),s=std::sin(r);return {x*c-y*s,x*s+y*c,z};}
};
struct CatSoundCue {
    enum Kind { meow,purr,pawTap,spinDizzy,rollWhoosh,wakeStretch } kind;
    double value=1;
};
struct CatFXState { double zzz=0,hearts=0,stars=0,impactL=0,impactR=0,purr=0,meow=0,loud=1,boil=0,phase=0; };
struct CatPose {
    struct Root {double x=0,y=0,z=0,yaw=0,pitch=0,roll=0,pivotY=0,squash=1;};
    struct TorsoJoint {double x=0,y=0,z=0,roll=0;};
    struct Head {double x=0,y=50,z=22,yaw=0,pitch=0,roll=0;};
    struct Ear {double pitch=0,splay=0;};
    struct LegTarget {double x=0,y=0,z=0,curl=0; Vec3 vec3()const{return {x,y,z};}};
    struct TailParams {double lift=35*deg,side=0,curlUp=40*deg,curlSide=0,wave=0,phase=0,ground=1;};
    struct Eyes {double open=1,lookX=0,lookY=0,happy=0,dizzy=0,phase=0;};
    struct Mouth {double open=0;};
    struct Spinner {double alpha=0,phase=0;};
    struct Shadow {double alpha=1,scale=1;};
    Root root;
    TorsoJoint pelvis{0,25,-15,0},chest{0,27,13,0};
    Head head;
    Ear earL,earR;
    LegTarget legFL{10,0,17},legFR{-10,0,17},legBL{10,0,-17},legBR{-10,0,-17};
    TailParams tail;
    Eyes eyes;
    Mouth mouth;
    Spinner spinner;
    Shadow shadow;
    CatFXState fx;
    static CatPose rest(){return {};}
    static CatPose neutralStanding();
    static double wrap(double a){return std::atan2(std::sin(a),std::cos(a));}
    static CatPose lerp(const CatPose&,const CatPose&,double);
    CatPose mirroredX()const;
};
}
