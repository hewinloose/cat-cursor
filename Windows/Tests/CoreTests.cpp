#include "../Core/CatStateMachine.h"
#include "../Graphics/RigWorkspace.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <memory>
using namespace cat;
using C=CatClip;
constexpr double dt=1./60;
static bool near(double a,double b){return std::abs(a-b)<1e-6;}
static bool has(const CatFrameSnapshot& snap,CatSoundCue::Kind cue){
    return std::any_of(snap.soundCues.begin(),snap.soundCues.end(),[cue](auto c){return c.kind==cue;});
}
int main(){
    auto ws=std::make_unique<RigWorkspace>();int frames=0;
    for(int i=0;i<17;i++){
        C clip=C(i);
        for(int j=0;j<frameCount(clip);j++){
            auto pose=CatAnimations::evaluate(clip,double(j)/(frameCount(clip)-1));
            auto r=CatRigSolver::solve(pose);frames++;
            assert(r.tail.size()==13 && std::isfinite(r.head.length()+r.pelvis.y+pose.root.yaw));
            for(auto pt:r.tail)assert(std::isfinite(pt.length()));
            if(j%6==0){
                bool hi=j%12==0;int step=hi?1:2;
                ws->buildEllipsoids(r,pose,hi);ws->projectSupports(step);ws->evaluateSDF(hi?3.5:46./60,step,r,pose);
                // Each ear adds an extra welding span, not a new part.
                int mask=0;for(auto sp:ws->spans)mask|=1<<sp.part;
                assert(mask==0x1ff&&ws->spans.size()==11&&ws->count<=160);
                auto loops=ws->marchingSquares(ws->mergedSDF,0,1);assert(!loops.empty());
                for(auto& loop:loops)for(double v:loop)assert(std::isfinite(v));
            }
        }
    }
    auto r=CatRigSolver::solve(CatPose::rest());
    assert(near(r.head.y,46.55)&&near(r.head.z,20.65));
    assert(near(r.earL.tip.x,12.4)&&near(r.earR.tip.x,-12.4)&&near(r.earL.tip.y,79.35)&&near(r.earL.tip.z,18.65));
    for(int a=-180;a<=180;a+=15){
        CatPose p;p.root.yaw=a*deg;auto rig=CatRigSolver::solve(p);
        for(int side:{1,-1}){
            auto tip=CatRigSolver::projectRigYDown(side>0?rig.earL.tip:rig.earR.tip);
            double x=side*12.4*cos(a*deg)+18.65*sin(a*deg),z=18.65*cos(a*deg)-side*12.4*sin(a*deg);
            assert(near(tip.x,x)&&near(tip.y,z*sin(22*deg)-79.35*cos(22*deg)));
        }
        for(C clip:{C::leftPaw,C::rightPaw,C::bothPaws,C::drag}){
            auto center=CatStateMachine::computeAlignedBodyCenter({500,400},clip,a*deg,CursorFollowMode::onPointer,46);
            auto offset=CatProjection::screenOffsetFromCenter(CatProjection::pawContactAnchor(clip),a*deg,46);
            assert(near(center.x+offset.x,500)&&near(center.y+offset.y,400));
        }
    }
    assert(near(CatStateMachine::shortestAngleDelta(pi-.1,-pi+.1),.2));
    CatStateMachine move({100,100});
    for(int i=1;i<=18;i++){move.updatePointerTarget({100+i*2.5,100});move.tick(dt);}assert(move.currentClip==C::walk);
    for(int i=1;i<=14;i++){move.updatePointerTarget({145+i*12.,100});move.tick(dt);}assert(move.currentClip==C::run);
    CatStateMachine click;click.handleLeftClick();auto left=click.tick(dt);
    assert(left.clip==C::leftPaw&&has(left,CatSoundCue::pawTap));
    click.handleRightClick();assert(click.tick(dt).clip==C::rightPaw);
    click.handleMiddleClick();assert(click.tick(dt).clip==C::bothPaws);
    CatStateMachine drag({200,200});drag.handleLeftClick();drag.tick(dt);drag.handleLeftDrag({180,200});
    assert(drag.tick(dt).clip==C::drag&&drag.isDragging);drag.handleLeftUp();assert(drag.tick(dt).clip!=C::drag&&!drag.isDragging);
    CatStateMachine volume;volume.handleVolumeChange(.9f,false);auto v=volume.tick(dt);
    assert(v.clip==C::meow&&has(v,CatSoundCue::meow)&&v.soundCues.front().value>1.15);
    CatStateMachine scroll;scroll.handleScroll(0,4);auto up=scroll.tick(dt);
    assert(up.clip==C::roll&&scroll.rollAngularVelocity>0&&has(up,CatSoundCue::rollWhoosh));
    for(int i=0;i<180;i++)scroll.tick(dt);
    assert(scroll.currentClip!=C::roll);
    CatStateMachine pad;pad.handleScroll(0,20,true);assert(pad.rollAngle>.8);pad.handleScroll(0,-40,true);assert(pad.rollAngle<0);
    CatStateMachine rest({200,200});bool sleepy=false,lie=false;
    for(int i=0;i<210;i++){auto s=rest.tick(1./30);sleepy|=rest.isDrowsySitting;lie|=s.clip==C::lieDown;}
    assert(sleepy&&lie&&rest.currentClip==C::sleep);
    rest.updatePointerTarget({205,200});for(int i=0;i<15;i++)rest.tick(dt);
    assert(rest.currentClip==C::sleep);rest.updatePointerTarget({216,200});auto wake=rest.tick(dt);
    assert(wake.clip==C::wakeUp&&has(wake,CatSoundCue::wakeStretch));
    printf("OK: 17 clips / %d poses, SDF, 50 ear projections, 100 paw anchors, motion, clicks, drag, volume, roll, sleep and wake\n",frames);
}
