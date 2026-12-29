// Native port of CatCursorCore/Core/CatSkeleton.swift. All rotations are radians.
#include "CatSkeleton.h"
#include <algorithm>
#include <utility>

namespace cat {
using namespace CatRigSpec;
using std::clamp;
using std::max;
using std::min;

CatRootFrame::CatRootFrame(const CatPose::Root& r)
    : rootX(r.x),rootY(r.y),rootZ(r.z),pivotY(r.pivotY),kx(1/std::sqrt(clamp(r.squash,.4,2.0))),
      sq(clamp(r.squash,.4,2.0)),cy(cos(r.yaw)),sy(sin(r.yaw)),cp(cos(r.pitch)),sp(sin(r.pitch)),cr(cos(r.roll)),sr(sin(r.roll)) {}

Vec3 CatRootFrame::dir(Vec3 v) const {
    const double a=v.x*cr-v.y*sr,b=v.x*sr+v.y*cr,c=b*sp+v.z*cp;
    return {a*cy+c*sy,b*cp-v.z*sp,-a*sy+c*cy};
}
Vec3 CatRootFrame::vec(Vec3 v) const {return dir({v.x*kx,v.y*sq,v.z*kx});}
Vec3 CatRootFrame::pt(Vec3 v) const {
    auto w=dir({v.x*kx,v.y*sq-pivotY,v.z*kx});
    return {w.x+rootX,w.y+pivotY+rootY+lift,w.z+rootZ};
}
Vec3 SolvedCatRig::headPoint(double x,double y,double z) const {
    return head+headAxisX*x+headAxisY*y+headAxisZ*z;
}
double SolvedCatRig::tailRadius(double index) const {
    const double u=index/tailN;
    const auto shortRadius=[u]{return tailR0+(tailR1-tailR0)*pow(u,.9);};
    if(furLength==FurLength::shortCoat) return shortRadius();
    const double plume=tailR0+1.3*u+4.25*pow(std::sin(pi*u),.82);
    return furLength==FurLength::medium ? (shortRadius()+plume)*.5 : plume;
}

Point CatProjection::screenOffsetFromCenter(Vec3 v,double yaw,double ppu,double roll,double pitch,Vec3 offset) {
    if(std::abs(roll)>1e-5) v=v.rotatedZ(roll);
    if(std::abs(pitch)>1e-5) v=v.rotatedX(pitch);
    const auto p=CatRigSolver::projectRigYDown((v+offset).rotatedY(yaw));
    return {p.x*rigScale(ppu),-ppu*renderAnchorYFactor-p.y*rigScale(ppu)};
}

namespace CatRigSolver {
Projected projectRigYDown(Vec3 v) {return {v.x,v.z*sinElev-v.y*cosElev,v.z*cosElev+v.y*sinElev};}
static double smooth(double a,double b,double x) {
    double t=clamp((x-a)/(b-a),0.,1.);
    return t*t*(3-2*t);
}
EarSlice earSlice(double side,CatPose::Ear ear,double depth) {
    const auto curve=[depth](double r,double p){return 1+r*pow(1-pow(1-min(depth/34,1.),p),.86);};
    const double outer=curve(10.4,1.9),inner=curve(12.5,1.6),th=curve(9.5,1.5);
    const double k=smooth(-34,-10,-depth),pitch=-ear.pitch*k,splay=-ear.splay*k;
    const Vec3 local{earTipX+(outer-inner)*.5-15,earTipY-depth-13,earTipZ+.06*depth+2};
    const Vec3 v=local.rotatedX(pitch).rotatedZ(splay);
    return {side*(15+v.x),13+v.y,-2+v.z,(outer+inner)*.5,th,pitch,side*splay};
}

// Extend both bones together up to the source rig's reach limit, then solve in the pole plane.
static std::pair<Vec3,Vec3> solveTwoBoneIK(Vec3 hip,Vec3 target,double a,double b,Vec3 bend) {
    Vec3 diff=target-hip;
    double dist=diff.length();
    const double reach=(a+b)*.985;
    if(dist>reach){
        double stretch=min(dist/reach,1.7);
        a*=stretch; b*=stretch;
        if(dist>reach*1.7){target=hip+diff*(reach*1.7/dist);diff=target-hip;dist=reach*1.7;}
    }
    const Vec3 dir=diff.normalized({0,-1,0});
    const double d=max(dist,std::abs(a-b)+.5);
    Vec3 pole=bend-dir*bend.dot(dir);
    if(pole.length()<.05) pole=Vec3{0,1,0}-dir*dir.y;
    pole=pole.normalized({0,1,0});
    const double along=clamp((a*a-b*b+d*d)/(2*d),-a,a);
    return {hip+dir*along+pole*sqrt(max(0.,a*a-along*along)),target};
}

static void solveTail(SolvedCatRig& rig,CatPose::TailParams t,Vec3 base,Vec3 fwd) {
    if(rig.furLength==FurLength::longCoat){
        // Bend raised tails into a plume, fading back to the authored motion
        // for low, extended or near-vertical poses (running, sleeping, jumping).
        const double plume=smooth(30*deg,44*deg,t.lift)*(1-smooth(60*deg,85*deg,t.lift))
                          *smooth(15*deg,45*deg,t.curlUp);
        t.lift-=28*deg*plume;
        t.curlUp+=66*deg*plume;
        t.side+=33*deg*plume;
        t.curlSide*=1-.85*plume;
    }
    const auto& frame=rig.frame;
    constexpr double step=tailLen/tailN;
    const double c=cos(t.lift),s=sin(t.lift),ground=clamp(t.ground,0.,1.);
    auto orient=[&](Vec3 v){return frame.dir(v.rotated({0,1,0},-t.side));};
    Vec3 tangent=orient({-fwd.x*c,s,-fwd.z*c}),up=orient({fwd.x*s,c,fwd.z*s});
    const auto initial=orient({-fwd.x,0,-fwd.z});
    const double len=hypot(initial.x,initial.z);
    Vec3 horizontal=len>.05?Vec3{initial.x/len,0,initial.z/len}:Vec3{0,0,1};
    auto& start=rig.tail[0]; start=frame.pt(base);
    start.y=max(start.y,start.y+(frame.rootY+rig.tailRadius(0)-start.y)*ground);
    double lastWave=0;
    for(int i=1;i<=tailN;++i){
        const double u=double(i)/tailN,wave=t.wave*sin(t.phase-3.6*u)*(.15+.85*u);
        const double side=t.curlSide/tailN+(wave-lastWave),bend=t.curlUp/tailN;
        lastWave=wave;
        const Vec3 lateral=(tangent+up.cross(tangent)*(-tan(clamp(side,-1.2,1.2)))).normalized();
        tangent=(lateral*cos(bend)+up*sin(bend)).normalized();
        up=(up-lateral*(sin(bend)/max(.2,cos(bend)))).normalized();
        up=(up-tangent*up.dot(tangent)).normalized();
        const Vec3 prev=rig.tail[i-1];
        Vec3 next=prev+tangent*step;
        const double floorY=frame.rootY+rig.tailRadius(i);
        if(ground>0 && next.y<floorY){
            const Vec3 raw=next,rawUp=up;
            const double pen=min(1.,(floorY-next.y)/step);
            const double y=next.y+(floorY-next.y)*ground,dy=clamp(y-prev.y,-step,step);
            const double reach=sqrt(max(.05,step*step-dy*dy));
            const double push=max(0.,.45-tangent.dot(horizontal));
            Vec3 dir={tangent.x+horizontal.x*push,0,tangent.z+horizontal.z*push};
            dir=dir.normalized(horizontal);
            next={prev.x+dir.x*reach,y,prev.z+dir.z*reach};
            tangent=(next-prev).normalized();
            up.y+=3*pen*ground;
            up=(up-tangent*up.dot(tangent)).normalized({0,1,0});
            if(ground<1){
                next=raw.lerped(next,ground);
                tangent=(next-prev).normalized();
                up=rawUp.lerped(up,ground);
                up=(up-tangent*up.dot(tangent)).normalized(rawUp);
            }
        }
        const auto blend=horizontal*(1-hypot(tangent.x,tangent.z))+Vec3{tangent.x,0,tangent.z};
        horizontal=blend.normalized(horizontal);
        rig.tail[i]=next;
    }
}

SolvedCatRig solve(const CatPose& p, CatCoat coat) {
    SolvedCatRig r;
    if(coat==CatCoat::ragdoll) r.furLength=FurLength::longCoat;
    else if(coat==CatCoat::goldenShaded || coat==CatCoat::silverShaded) r.furLength=FurLength::medium;
    auto& frame=r.frame;
    frame=CatRootFrame(p.root);
    const Vec3 pelvis{p.pelvis.x,p.pelvis.y,p.pelvis.z},chest{p.chest.x,p.chest.y,p.chest.z};
    const Vec3 spine=chest-pelvis,axis=spine.normalized();
    const double up=smooth(.05,.85,axis.y);
    const Vec3 fwd=Vec3{spine.x,0,max(spine.z,-6.)+9+6*up}.normalized(),sideAxis{fwd.z,0,-fwd.x};
    Vec3 back{-fwd.x*up,1-up,-fwd.z*up};
    back=(back-axis*back.dot(axis)).normalized({0,1,0});
    const Vec3 mid=pelvis.lerped(chest,.5)+back*clamp(1.5+(28-spine.length())*.35,-2.,7.);
    frame.lift=max(0.,8-min(frame.pt(pelvis).y-p.root.y,frame.pt(chest).y-p.root.y));
    r.root={p.root.x,p.root.y,p.root.z};
    r.pelvis=frame.pt(pelvis); r.chest=frame.pt(chest);
    r.spine=frame.pt(pelvis.lerped(chest,.5).lerped(mid,.5));
    r.mid=frame.pt(mid); r.back=frame.dir(back); r.up=up; r.spineLen=spine.length();

    const auto& h=p.head;
    auto headAxis=[&](Vec3 v){return frame.vec(v.rotatedZ(h.roll).rotatedX(h.pitch).rotatedY(h.yaw));};
    r.headAxisX=headAxis({headScale,0,0}); r.headAxisY=headAxis({0,headScale,0}); r.headAxisZ=headAxis({0,0,headScale});
    r.head=frame.pt(chest.lerped({h.x,h.y,h.z},headPull));
    const double skullHeight=hypot(hypot(r.headAxisX.y*skull.x,r.headAxisY.y*skull.y),r.headAxisZ.y*skull.z);
    r.head.y+=max(0.,skullHeight-(r.head.y-p.root.y));
    r.neckCtl=frame.pt(chest+axis*6); r.neck=r.neckCtl.lerped(r.head,.45);
    auto solveEar=[&](double side,CatPose::Ear ear){
        auto point=[&](double d){auto s=earSlice(side,ear,d);return r.headPoint(s.x,s.y,s.z);};
        return SolvedEar{point(earH),point(0)};
    };
    r.earL=solveEar(1,p.earL);r.earR=solveEar(-1,p.earR);

    auto solveLeg=[&](double side,bool front,CatPose::LegTarget target){
        auto offset=[&](Vec3 origin,double width,double drop,double advance,double roll){
            Vec3 d=Vec3{side*width,-drop,0}.rotatedZ(roll);
            return Vec3{origin.x,origin.y+d.y,origin.z}+sideAxis*d.x+fwd*advance;
        };
        const Vec3 hip=front?offset(chest,8.6,5+up,1+9.5*up,p.chest.roll)
                            :offset(pelvis,9.2+2*up,5-4*up,2.5*up,p.pelvis.roll);
        const Vec3 baseDir=(Vec3{.1*side,0,1}+fwd*.6).normalized();
        const Vec3 end{target.x,target.y+4.6,target.z},limb=(end-hip).normalized({0,-1,0});
        const double sign=front?-1:1,dot=limb.dot(sideAxis);
        const auto hint=limb.cross(sideAxis)*sign+(front?Vec3{0,1,0}:fwd)*(.7*sign*(dot*dot))+sideAxis*(.28*side);
        const auto [knee,paw]=solveTwoBoneIK(hip,end,front?upper:thigh,front?fore:shin,hint);
        const auto shinDir=((paw-knee).normalized({0,-1,0})+fwd*(front?.9:0)).normalized();
        auto dir=baseDir.lerped(shinDir,smooth(4,16,target.y)*.85).normalized(baseDir);
        dir=dir.lerped({0,-1,-.25},clamp(target.curl,0.,1.)*.8).normalized(baseDir);
        auto foot=paw+dir*1.8; foot.y-=.2;
        return SolvedLeg{frame.pt(hip),frame.pt(knee),frame.pt(paw),frame.pt(foot),frame.pt(foot+dir*6.5),dir,side,front,frame.pt(target.vec3())};
    };
    r.legFL=solveLeg(1,true,p.legFL); r.legFR=solveLeg(-1,true,p.legFR);
    r.legBL=solveLeg(1,false,p.legBL); r.legBR=solveLeg(-1,false,p.legBR);
    solveTail(r,p.tail,pelvis+axis*(-9-up)+fwd*(-3-7*up)+back*(3*(1-up)),fwd);
    return r;
}
}
}
